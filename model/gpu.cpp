#include "gpu.h"

#include <algorithm>
#include <stdexcept>

uint32_t picture_address(uint32_t base, int x, int y) { return base + (y * WIDTH + x) * 2; }

// Depth and textures are stored in 4x4 squares, one per cache line.
static uint32_t square_address(uint32_t base, int x, int y, int squares_per_row) {
  return base + ((y >> 2) * squares_per_row + (x >> 2)) * 32 + ((y & 3) * 4 + (x & 3)) * 2;
}
uint32_t depth_address(uint32_t base, int x, int y) { return square_address(base, x, y, 80); }
uint32_t texture_address(uint32_t base, int u, int v) { return square_address(base, u, v, 32); }

// ---------------------------------------------------------------- Triangle setup

// Keeps the low 48 bits, as a 48-bit register does. An overflow part of the
// way through a sum cancels out if the final value fits.
static int64_t wrap48(__int128 value) { return int64_t(uint64_t(value) << 16) >> 16; }

int64_t Plane::at(int x, int y) const { return wrap48(__int128(base) + __int128(dx) * x + __int128(dy) * y); }

bool setup_triangle(const Corner corners[3], Triangle& t) {
  int64_t x[3], y[3];
  for (int i = 0; i < 3; i++) {
    if (corners[i][Q] <= 0 || corners[i][Q] > ONE) return false;  // near-plane rule
    x[i] = int64_t(round_shift(corners[i][X], 12));               // Q16.16 to Q12.4
    y[i] = int64_t(round_shift(corners[i][Y], 12));
    if (x[i] != saturate(x[i], 16) || y[i] != saturate(y[i], 16)) return false;
  }

  // Twice the area, 8 fraction bits.
  int64_t area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
  if (area <= 0) return false;

  // The pixels whose centers can be inside, limited to the screen.
  t.x0 = std::max<int>(0, (std::min({x[0], x[1], x[2]}) + 7) >> 4);
  t.y0 = std::max<int>(0, (std::min({y[0], y[1], y[2]}) + 7) >> 4);
  t.x1 = std::min<int>(WIDTH - 1, (std::max({x[0], x[1], x[2]}) - 8) >> 4);
  t.y1 = std::min<int>(HEIGHT - 1, (std::max({y[0], y[1], y[2]}) - 8) >> 4);
  if (t.x0 > t.x1 || t.y0 > t.y1) return false;

  // Edges go from corner 0 to 1, 1 to 2 and 2 to 0.
  int64_t start_x = (t.x0 & ~1) * 16 + 8, start_y = (t.y0 & ~1) * 16 + 8;
  for (int i = 0; i < 3; i++) {
    int j = (i + 1) % 3;
    t.a[i] = int32_t(y[i] - y[j]);
    t.b[i] = int32_t(x[j] - x[i]);
    t.e[i] = t.a[i] * (start_x - x[i]) + t.b[i] * (start_y - y[i]);
  }

  // 1 / area. Shifting the area up first keeps about 31 useful bits for any size.
  int top_bit = 63 - __builtin_clzll(uint64_t(area));
  int64_t reciprocal = (int64_t(1) << 62) / (area << (31 - top_bit));

  for (int i = 0; i < 6; i++) {
    int64_t v0 = corners[0][Z + i];
    int64_t d1 = corners[1][Z + i] - v0, d2 = corners[2][Z + i] - v0;
    __int128 dx = __int128(d1) * (y[2] - y[0]) - __int128(d2) * (y[1] - y[0]);
    __int128 dy = __int128(d2) * (x[1] - x[0]) - __int128(d1) * (x[2] - x[0]);
    Plane& plane = t.planes[i];
    plane.dx = saturate(round_shift(dx * reciprocal, 15 + top_bit), 48);
    plane.dy = saturate(round_shift(dy * reciprocal, 15 + top_bit), 48);
    // Step from corner 0 to the center of pixel (0, 0).
    __int128 step = __int128(plane.dx) * (8 - x[0]) + __int128(plane.dy) * (8 - y[0]);
    plane.base = wrap48((__int128(v0) << 12) + round_shift(step, 4));
  }
  return true;
}

// ---------------------------------------------------------------- Rasterizer

std::vector<Block> rasterize(const Triangle& t) {
  std::vector<Block> blocks;
  int first_x = t.x0 & ~1, first_y = t.y0 & ~1;
  for (int y = first_y; y <= t.y1; y += 2) {
    for (int x = first_x; x <= t.x1; x += 2) {
      int mask = 15;
      for (int lane = 0; lane < LANES; lane++) {
        int px = x - first_x + (lane & 1), py = y - first_y + (lane >> 1);
        for (int i = 0; i < 3; i++) {
          int64_t e = t.e[i] + (int64_t(t.a[i]) * px + int64_t(t.b[i]) * py) * 16;
          bool top_or_left = t.a[i] > 0 || (t.a[i] == 0 && t.b[i] > 0);
          if (e < 0 || (e == 0 && !top_or_left)) mask &= ~(1 << lane);
        }
      }
      if (mask) blocks.push_back({x, y, mask});
    }
  }
  return blocks;
}

// ---------------------------------------------------------------- Drawing

// Removes the pixels hidden behind something nearer, and stores the new depths.
static int depth_test(Gpu& gpu, uint32_t base, const Block& block, const Plane& z) {
  int visible = 0;
  for (int lane = 0; lane < LANES; lane++) {
    if (!(block.mask >> lane & 1)) continue;
    int x = block.x + (lane & 1), y = block.y + (lane >> 1);
    int depth = int(std::clamp<int64_t>(int64_t(round_shift(z.at(x, y), 12)), 0, 0xFFFF));
    uint32_t address = depth_address(base, x, y);
    if (depth >= gpu.read16(address)) continue;
    gpu.write16(address, uint16_t(depth));
    visible |= 1 << lane;
  }
  return visible;
}

static uint16_t to_rgb565(int32_t red, int32_t green, int32_t blue) {
  auto top_bits = [](int32_t value, int bits) { return std::clamp(value, 0, 0xFFFF) >> (16 - bits); };
  return uint16_t(top_bits(red, 5) << 11 | top_bits(green, 6) << 5 | top_bits(blue, 5));
}

void Gpu::draw_triangle(const Triangle& triangle) {
  for (const Block& block : rasterize(triangle)) {
    ThreadGroup group;
    group.mask = depth_test(*this, reg(REG_DEPTH_BASE), block, triangle.planes[0]);
    if (!group.mask) continue;
    regs[REG_BLOCKS_SHADED / 4]++;

    // Interpolator: r0 to r4 are q and v0 to v3 at each pixel.
    for (int i = 0; i < 5; i++)
      for (int lane = 0; lane < LANES; lane++) {
        int64_t value = triangle.planes[1 + i].at(block.x + (lane & 1), block.y + (lane >> 1));
        group.r[i][lane] = int32_t(saturate(round_shift(value, 12), 32));
      }
    group.texel = [this](int u, int v) { return read16(texture_address(reg(REG_TEX_BASE), u, v)); };
    group.run(program, int(reg(REG_PS_START)), constants);

    for (int lane = 0; lane < LANES; lane++) {
      if (!(group.mask >> lane & 1)) continue;
      const auto& color = group.out[0];
      write16(picture_address(hidden_picture(), block.x + (lane & 1), block.y + (lane >> 1)),
              to_rgb565(color[0][lane], color[1][lane], color[2][lane]));
    }
  }
}

static void require_valid(const std::vector<uint32_t>& program, int start, Kind kind) {
  int where = 0;
  std::string error = check_program(program, start, kind, &where);
  if (!error.empty())
    throw std::runtime_error(std::string(kind == Kind::Vertex ? "vertex" : "pixel") +
                             " program, instruction " + std::to_string(where) + ": " + error);
}

void Gpu::draw() {
  uint32_t count = reg(REG_VTX_COUNT);
  if (count % 3) throw std::runtime_error("VTX_COUNT must be a multiple of 3");
  require_valid(program, int(reg(REG_VS_START)), Kind::Vertex);
  require_valid(program, int(reg(REG_PS_START)), Kind::Pixel);

  std::vector<Corner> corners(count);
  for (uint32_t first = 0; first < count; first += LANES) {
    // Vertex fetch: 8 words per corner go into r0 to r7.
    int lanes = int(std::min<uint32_t>(LANES, count - first));
    ThreadGroup group;
    group.mask = (1 << lanes) - 1;
    for (int lane = 0; lane < lanes; lane++)
      for (int i = 0; i < 8; i++)
        group.r[i][lane] = int32_t(read32(reg(REG_VTX_BASE) + (first + lane) * 32 + i * 4));
    group.texel = [this](int u, int v) { return read16(texture_address(reg(REG_TEX_BASE), u, v)); };
    group.run(program, int(reg(REG_VS_START)), constants);

    for (int lane = 0; lane < lanes; lane++)
      for (int i = 0; i < 8; i++) corners[first + lane][i] = group.out[i / 3][i % 3][lane];
  }

  for (uint32_t i = 0; i < count; i += 3) {
    Triangle triangle;
    bool visible = setup_triangle(&corners[i], triangle);
    regs[(visible ? REG_TRIANGLES_DRAWN : REG_TRIANGLES_DROPPED) / 4]++;
    if (visible) draw_triangle(triangle);
  }
}

void Gpu::clear() {
  for (int y = 0; y < HEIGHT; y++)
    for (int x = 0; x < WIDTH; x++) {
      write16(picture_address(hidden_picture(), x, y), uint16_t(reg(REG_CLEAR_COLOR)));
      write16(depth_address(reg(REG_DEPTH_BASE), x, y), 0xFFFF);
    }
  for (int counter : {REG_BLOCKS_SHADED, REG_TRIANGLES_DRAWN, REG_TRIANGLES_DROPPED})
    regs[counter / 4] = 0;
}

void Gpu::run_shader(ThreadGroup& group, int start, Kind kind) const {
  require_valid(program, start, kind);
  group.texel = [this](int u, int v) { return read16(texture_address(reg(REG_TEX_BASE), u, v)); };
  group.run(program, start, constants);
}

// ---------------------------------------------------------------- Registers and memory

void Gpu::write_reg(uint32_t offset, uint32_t data) {
  if (offset % 4 == 0 && offset >= REG_PROGRAM && offset < REG_PROGRAM + 4 * PROGRAM_SIZE) {
    program[(offset - REG_PROGRAM) / 4] = data;
  } else if (offset % 4 == 0 && offset >= REG_CONSTANTS && offset < REG_CONSTANTS + 4 * 32) {
    constants[(offset - REG_CONSTANTS) / 4] = int32_t(data);
  } else if (offset % 4 == 0 && offset >= REG_VTX_BASE && offset <= REG_PS_START) {
    bool is_base = offset != REG_VTX_COUNT && offset <= REG_FB1_BASE;
    if (is_base && data % 128) throw std::runtime_error("base addresses must be 128-byte aligned");
    regs[offset / 4] = data;
  } else if (offset == REG_CTRL) {
    if (data == CLEAR) clear();
    else if (data == DRAW) draw();
    else if (data == PRESENT) front = !front;
    else throw std::runtime_error("CTRL takes exactly one command");
  } else {
    throw std::runtime_error("no writable register at offset " + std::to_string(offset));
  }
}

uint32_t Gpu::read_reg(uint32_t offset) const {
  if (offset == REG_ID) return 0x47505531;
  if (offset == REG_STATUS) return 0;  // commands finish at once, so never busy
  if (offset == REG_FRONT) return uint32_t(front);
  bool settings = offset >= REG_VTX_BASE && offset <= REG_PS_START;
  bool counters = offset >= REG_BLOCKS_SHADED && offset <= REG_TRIANGLES_DROPPED;
  if (offset % 4 == 0 && (settings || counters)) return reg(int(offset));
  throw std::runtime_error("the model has no readable register at offset " + std::to_string(offset));
}

uint16_t Gpu::read16(uint32_t address) const {
  return uint16_t(memory.at(address) | memory.at(size_t(address) + 1) << 8);
}
void Gpu::write16(uint32_t address, uint16_t data) {
  memory.at(size_t(address) + 1) = uint8_t(data >> 8);
  memory.at(address) = uint8_t(data);
}
uint32_t Gpu::read32(uint32_t address) const {
  return read16(address) | uint32_t(read16(address + 2)) << 16;
}
void Gpu::write32(uint32_t address, uint32_t data) {
  write16(address, uint16_t(data));
  write16(address + 2, uint16_t(data >> 16));
}
