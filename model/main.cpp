// Command line tool: the assembler, and a demo that draws a picture with the model.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "gpu.h"

static std::string read_file(const std::string& path) {
  std::ifstream file(path);
  if (!file) throw std::runtime_error("cannot open " + path);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

static Assembled assemble_file(const std::string& path) {
  try {
    return assemble(read_file(path));
  } catch (const std::runtime_error& error) {
    throw std::runtime_error(path + ": " + error.what());
  }
}

// ---------------------------------------------------------------- Demo scene

static uint32_t fixed(double value) { return uint32_t(int32_t(std::lround(value * ONE))); }

struct Vec {
  double x, y, z;
};
static Vec turn(Vec p, double yaw, double pitch) {
  p = {p.x * cos(yaw) + p.z * sin(yaw), p.y, p.z * cos(yaw) - p.x * sin(yaw)};
  return {p.x, p.y * cos(pitch) - p.z * sin(pitch), p.y * sin(pitch) + p.z * cos(pitch)};
}

// Writes a box of 12 triangles and returns the number of corners.
static int add_box(Gpu& gpu, uint32_t address, Vec size) {
  int corners = 0;
  for (int face = 0; face < 6; face++) {
    int axis = face / 2;
    double side = face % 2 ? 1 : -1;
    // Two triangles, clockwise when seen from outside.
    const double square[6][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, 1}, {1, -1}, {-1, -1}};
    for (auto& [s, t] : square) {
      double p[3], n[3] = {0, 0, 0};
      p[axis] = n[axis] = side;
      p[(axis + 1) % 3] = s * side;
      p[(axis + 2) % 3] = t;
      double values[8] = {p[0] * size.x, p[1] * size.y, p[2] * size.z, n[0], n[1], n[2],
                          (s + 1) / 2,   (t + 1) / 2};
      for (int i = 0; i < 8; i++) gpu.write32(address + corners * 32 + i * 4, fixed(values[i]));
      corners++;
    }
  }
  return corners;
}

// Sets c0 to c23 for the example vertex program. The near distance is 1.
static void set_camera(Gpu& gpu, double yaw, Vec position) {
  const double far = 20, zoom = 1.8, pitch = 0.45;
  double rows[4][4] = {};
  Vec axes[3] = {turn({1, 0, 0}, yaw, pitch), turn({0, 1, 0}, yaw, pitch), turn({0, 0, 1}, yaw, pitch)};
  for (int i = 0; i < 3; i++) {
    double distance = -axes[i].z;  // the camera looks along -z
    rows[0][i] = zoom * HEIGHT / WIDTH * axes[i].x;
    rows[1][i] = zoom * axes[i].y;
    rows[2][i] = far / (far - 1) * distance;
    rows[3][i] = distance;
  }
  rows[0][3] = zoom * HEIGHT / WIDTH * position.x;
  rows[1][3] = zoom * position.y;
  rows[2][3] = far / (far - 1) * (-position.z - 1);
  rows[3][3] = -position.z;

  double c[24] = {};
  for (int i = 0; i < 16; i++) c[i] = rows[i / 4][i % 4];
  Vec light = {0.35, 0.8, 0.49};
  c[16] = light.x, c[17] = light.y, c[18] = light.z, c[19] = 0.2;
  c[20] = WIDTH / 2, c[21] = WIDTH / 2, c[22] = -HEIGHT / 2, c[23] = HEIGHT / 2;
  for (int i = 0; i < 24; i++) gpu.write_reg(REG_CONSTANTS + i * 4, fixed(c[i]));
}

static void write_bmp(const Gpu& gpu, uint32_t base, const std::string& path) {
  uint8_t header[54] = {'B', 'M'};
  auto put = [&](int at, uint32_t value) {
    for (int i = 0; i < 4; i++) header[at + i] = uint8_t(value >> (8 * i));
  };
  put(2, 54 + WIDTH * HEIGHT * 3);
  put(10, 54);                    // where the pixels start
  put(14, 40);                    // size of the rest of the header
  put(18, WIDTH);
  put(22, uint32_t(-HEIGHT));     // negative means top row first
  put(26, 1 | 24 << 16);          // 24 bits per pixel
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<char*>(header), sizeof header);
  for (int y = 0; y < HEIGHT; y++)
    for (int x = 0; x < WIDTH; x++) {
      int color = gpu.read16(picture_address(base, x, y));
      int r = color >> 11, g = color >> 5 & 63, b = color & 31;
      char bgr[3] = {char(b << 3 | b >> 2), char(g << 2 | g >> 4), char(r << 3 | r >> 2)};
      file.write(bgr, 3);
    }
  if (!file) throw std::runtime_error("cannot write " + path);
}

static void demo(const std::string& path) {
  // The default memory map from the spec.
  const uint32_t picture0 = 0x000000, picture1 = 0x040000, depth = 0x080000;
  const uint32_t textures = 0x0C0000, triangles = 0x100000;
  Gpu gpu;

  auto vertex = assemble_file("shaders/vertex.asm").words;
  auto pixel = assemble_file("shaders/pixel.asm").words;
  for (size_t i = 0; i < vertex.size(); i++) gpu.write_reg(REG_PROGRAM + uint32_t(i) * 4, vertex[i]);
  for (size_t i = 0; i < pixel.size(); i++)
    gpu.write_reg(REG_PROGRAM + uint32_t(vertex.size() + i) * 4, pixel[i]);
  gpu.write_reg(REG_PS_START, uint32_t(vertex.size()));

  // Two checkerboard textures: orange for the box, green for the floor.
  const uint16_t colors[2][2] = {{0xFD00, 0xFFDA}, {0x3D8A, 0x9F31}};
  for (int t = 0; t < 2; t++)
    for (int v = 0; v < 128; v++)
      for (int u = 0; u < 128; u++)
        gpu.write16(texture_address(textures + t * 0x8000, u, v), colors[t][(u / 16 + v / 16) & 1]);

  gpu.write_reg(REG_FB0_BASE, picture0);
  gpu.write_reg(REG_FB1_BASE, picture1);
  gpu.write_reg(REG_DEPTH_BASE, depth);
  gpu.write_reg(REG_CLEAR_COLOR, 0x19AC);
  gpu.write_reg(REG_CTRL, CLEAR);

  struct Object {
    Vec size, position;
    double yaw;
  };
  const Object objects[2] = {{{1, 1, 1}, {0, 0.6, -6.5}, 0.6}, {{2.4, 0.1, 2.4}, {0, -0.4, -7}, 0.2}};
  for (int i = 0; i < 2; i++) {
    uint32_t base = triangles + i * 0x1000;
    gpu.write_reg(REG_VTX_BASE, base);
    gpu.write_reg(REG_VTX_COUNT, uint32_t(add_box(gpu, base, objects[i].size)));
    gpu.write_reg(REG_TEX_BASE, textures + i * 0x8000);
    set_camera(gpu, objects[i].yaw, objects[i].position);
    gpu.write_reg(REG_CTRL, DRAW);
  }
  gpu.write_reg(REG_CTRL, PRESENT);

  write_bmp(gpu, gpu.read_reg(REG_FRONT) ? picture1 : picture0, path);
  printf("%s: %u triangles drawn, %u dropped, %u pixel blocks shaded\n", path.c_str(),
         gpu.read_reg(REG_TRIANGLES_DRAWN), gpu.read_reg(REG_TRIANGLES_DROPPED),
         gpu.read_reg(REG_BLOCKS_SHADED));
}

int main(int argc, char** argv) {
  try {
    if (argc == 4 && !strcmp(argv[1], "asm")) {
      // One word per line with the instruction beside it, for $readmemh.
      Assembled result = assemble_file(argv[2]);
      std::ofstream file(argv[3]);
      for (uint32_t word : result.words) {
        char line[80];
        snprintf(line, sizeof line, "%08X  // %s\n", word, Instruction::decode(word).text().c_str());
        file << line;
      }
      if (!file) throw std::runtime_error(std::string("cannot write ") + argv[3]);
      printf("%s: %zu instructions\n", argv[3], result.words.size());
    } else if (argc == 3 && !strcmp(argv[1], "demo")) {
      demo(argv[2]);
    } else {
      fprintf(stderr, "usage: gpu asm program.asm output.hex\n       gpu demo picture.bmp\n");
      return 2;
    }
  } catch (const std::exception& error) {
    fprintf(stderr, "%s\n", error.what());
    return 1;
  }
}
