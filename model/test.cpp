// Tests for the model and the assembler. Expected values are worked out by
// hand or taken from the spec, never copied from the model's own output.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <stdexcept>

#include "gpu.h"

static int checks = 0, failures = 0;

#define CHECK_EQ(actual, expected)                                                     \
  do {                                                                                 \
    long long got = (long long)(actual), want = (long long)(expected);                 \
    checks++;                                                                          \
    if (got != want) {                                                                 \
      failures++;                                                                      \
      printf("test.cpp:%d: %s is %lld (%llx), expected %lld (%llx)\n", __LINE__, #actual, \
             got, got, want, want);                                                    \
    }                                                                                  \
  } while (0)

static int32_t fixed(double value) { return int32_t(std::lround(value * ONE)); }
constexpr int32_t LARGEST = INT32_MAX, SMALLEST = INT32_MIN;

// Assembles one instruction by putting it in a small valid program.
static Instruction one(const std::string& line) {
  return Instruction::decode(assemble(".vertex\n" + line +
                                      "\nOUT.0 0, 0, 0\nOUT.1 0, 0, 0\nOUT.2.end 0, 0, 0").words[0]);
}

static void test_alu() {
  auto run = [](const char* line, int32_t a, int32_t b = 0, int32_t c = 0) {
    return alu(one(line), a, b, c);
  };
  CHECK_EQ(run("MOV r0, r1", 5), 5);
  CHECK_EQ(run("MOV r0, -r1", 5), -5);
  CHECK_EQ(run("MOV r0, -r1", SMALLEST), LARGEST);
  CHECK_EQ(run("ADD r0, r1, r2", fixed(1.5), fixed(-4)), fixed(-2.5));
  CHECK_EQ(run("ADD r0, r1, r2", LARGEST, 1), LARGEST);
  CHECK_EQ(run("ADD r0, r1, -r2", SMALLEST, 1), SMALLEST);

  // Rounding. The raw product is 1 x 0x8000, exactly half of the last kept bit.
  CHECK_EQ(run("MUL r0, r1, r2", 1, 0x8000), 1);
  CHECK_EQ(run("MUL r0, r1, r2", 1, 0x7FFF), 0);
  CHECK_EQ(run("MUL r0, r1, r2", -1, 0x8000), 0);  // half rounds up, toward plus
  CHECK_EQ(run("MUL r0, r1, r2", -1, 0x8001), -1);
  CHECK_EQ(run("MUL r0, r1, r2", -3, 0x8000), -1);
  CHECK_EQ(run("MUL r0, r1, r2", SMALLEST, SMALLEST), LARGEST);
  CHECK_EQ(run("MUL r0, r1, r2", SMALLEST, LARGEST), SMALLEST);

  // MAD adds before it saturates, so a product that is too large can come back.
  CHECK_EQ(run("MAD r0, r1, r2, r3", fixed(200), fixed(200), fixed(-10000)), fixed(30000));
  CHECK_EQ(run("MAD r0, r1, r2, r3", fixed(200), fixed(200), 0), LARGEST);
  CHECK_EQ(run("MAD r0, r1, r2, -r3", fixed(3), fixed(0.5), fixed(2)), fixed(-0.5));

  CHECK_EQ(run("RCP r0, r1", fixed(4)), fixed(0.25));
  CHECK_EQ(run("RCP r0, r1", fixed(3)), 21845);    // 2^32 / 196608 = 21845.33
  CHECK_EQ(run("RCP r0, r1", fixed(-3)), -21845);  // toward zero
  CHECK_EQ(run("RCP r0, r1", 0), LARGEST);
  CHECK_EQ(run("RCP r0, r1", 1), LARGEST);
  CHECK_EQ(run("RCP r0, r1", 2), LARGEST);
  CHECK_EQ(run("RCP r0, r1", -1), SMALLEST);
  CHECK_EQ(run("RCP r0, r1", -2), SMALLEST);

  CHECK_EQ(run("MIN r0, r1, r2", -5, 3), -5);
  CHECK_EQ(run("MAX r0, r1, r2", -5, 3), 3);
  CHECK_EQ(run("FRC r0, r1", fixed(2.25)), fixed(0.25));
  CHECK_EQ(run("FRC r0, r1", fixed(-2.25)), fixed(0.75));

  CHECK_EQ(run("ADD.clamp r0, r1, r2", ONE, ONE), ONE);
  CHECK_EQ(run("MOV.clamp r0, r1", -7), 0);
  CHECK_EQ(run("MOV.clamp r0, r1", 7), 7);

  CHECK_EQ(run("CMP.lt r0, r1, r2", -1, 0), ONE);
  CHECK_EQ(run("CMP.lt r0, r1, r2", 0, 0), 0);
  CHECK_EQ(run("CMP.ge r0, r1, r2", 0, 0), ONE);
  CHECK_EQ(run("CMP.eq r0, r1, -r2", 4, -4), ONE);
  CHECK_EQ(run("CMP.ne r0, r1, r2", 4, 4), 0);
}

static void test_programs() {
  auto run = [](const std::string& source, ThreadGroup& group) {
    Assembled program = assemble(".pixel\n" + source);
    std::array<int32_t, 32> constants = {};
    for (int i = 0; i < 32; i++) constants[i] = fixed(i);
    group.run(program.words, 0, constants);
  };

  // Each lane takes its own path: lanes hold 0, 1, 2, 3.
  ThreadGroup branches;
  branches.r[0] = {0, ONE, 2 * ONE, 3 * ONE};
  run(R"(
    MOV r5, 0
    CMP.lt r6, r0, 2
    IF r6
      IF r0
        MOV r5, c11        ; lane 1
      ELSE
        MOV r5, c10        ; lane 0
      ENDIF
      ADD r5, r5, c20      ; lanes 0 and 1
    ELSE
      MOV r5, c12          ; lanes 2 and 3
    ENDIF
    ADD r5, r5, 1
    OUT.0.end r5, -r0, r6)", branches);
  CHECK_EQ(branches.out[0][0][0], fixed(31));
  CHECK_EQ(branches.out[0][0][1], fixed(32));
  CHECK_EQ(branches.out[0][0][2], fixed(13));
  CHECK_EQ(branches.out[0][0][3], fixed(13));
  CHECK_EQ(branches.out[0][1][3], fixed(-3));

  // DP3: 1x2 + 2x3 + 3x4 + 5, and the result may replace its own first source.
  ThreadGroup dot;
  for (int i = 0; i < 3; i++) dot.r[i].fill(fixed(i + 1));
  run("DP3 r0, r0, c2, c5\n CNT r5\n OUT.0.end r0, r5, 0.125", dot);
  CHECK_EQ(dot.out[0][0][2], fixed(25));
  CHECK_EQ(dot.out[0][1][2], 0);
  CHECK_EQ(dot.out[0][2][2], fixed(0.125));

  // DP3 rounds after every step. Each product is a quarter of the last bit, so
  // all of them round away. Added up exactly, 3 quarters would round to 1.
  ThreadGroup rounding;
  for (int i = 0; i < 3; i++) rounding.r[i].fill(1);
  rounding.r[3].fill(fixed(0.25));
  run("MOV r5, r3\n MOV r6, r3\n MOV r7, r3\n DP3 r8, r0, r5, 0\n OUT.0.end r8, 0, 0", rounding);
  CHECK_EQ(rounding.out[0][0][0], 0);

  // DP3 also saturates after every step: the largest value twice stays at the
  // largest, and adding the smallest then gives -1.
  ThreadGroup limits;
  limits.r[0].fill(LARGEST), limits.r[1].fill(LARGEST), limits.r[2].fill(SMALLEST);
  run("MOV r5, 1\n MOV r6, 1\n MOV r7, 1\n DP3 r8, r0, r5, 0\n OUT.0.end r8, 0, 0", limits);
  CHECK_EQ(limits.out[0][0][0], -1);

  // TEX repeats every 1.0 and expands the color. 0xFD00 is red 31, green 40, blue 0.
  ThreadGroup texture;
  texture.r[0].fill(fixed(3.5));
  texture.r[1].fill(fixed(-0.25));
  int u_seen = -1, v_seen = -1;
  texture.texel = [&](int u, int v) {
    u_seen = u, v_seen = v;
    return uint16_t(0xFD00);
  };
  run("TEX r5, r0, r1\n OUT.0.end r5, r6, r7", texture);
  CHECK_EQ(u_seen, 64);
  CHECK_EQ(v_seen, 96);
  CHECK_EQ(texture.out[0][0][0], 0xFFFF);
  CHECK_EQ(texture.out[0][1][0], 0xA28A);  // 101000 101000 1010
  CHECK_EQ(texture.out[0][2][0], 0);

  ThreadGroup counter;
  counter.count = 40000;
  run("CNT r5\n OUT.0.end r5, 0, 0", counter);
  CHECK_EQ(counter.out[0][0][0], fixed(32767));
}

static void test_assembler() {
  // Words from the spec's two examples.
  CHECK_EQ(one("DP3 r8, r0, c0, c3").encode(), 0x48023800);
  CHECK_EQ(one("dp3 r12, r3, c16, 0 ; comment").encode(), 0x4C010C03);
  CHECK_EQ(one("RCP r5, r0").encode(), 0x55000000);
  CHECK_EQ(one("TEX r6, r1, r2").encode(), 0xD6000081);
  // Every option survives a round trip through text.
  for (const char* line : {"MAD.clamp r9, -r1, 0.25, -c31", "CMP.ne r0, r1, -8", "CNT r15"})
    CHECK_EQ(one(line).text() == line, true);
}

static void test_program_rules() {
  auto rejects = [](const std::string& source, const std::string& message) {
    std::string error = "accepted";
    try {
      assemble(source);
    } catch (const std::runtime_error& e) {
      error = e.what();
    }
    checks++;
    if (error.find(message) == std::string::npos) {
      failures++;
      printf("expected an error with '%s', got '%s' for:\n%s\n", message.c_str(), error.c_str(),
             source.c_str());
    }
  };
  const std::string end = "\nOUT.0.end 0, 0, 0";
  rejects("MOV r0, r1", "must start with");
  rejects(".pixel\nMOV r5, r9" + end, "line 2: r9 is read");
  rejects(".pixel\nMOV r5, 3" + end, "'3' is not");
  rejects(".pixel\nMOV r16, r0" + end, "'r16' is not");
  rejects(".pixel\nMOV c1, r0" + end, "must be a register");
  rejects(".pixel\nADD r5, r0" + end, "takes 3 operands, not 2");
  rejects(".pixel\nMOV.lt r5, r0" + end, "no option '.lt'");
  rejects(".pixel\nCMP r5, r0, r1" + end, "CMP needs");
  rejects(".pixel\nJMP r5" + end, "no instruction called");
  rejects(".pixel\nTEX r14, r0, r1" + end, "at most r13");
  rejects(".pixel\nDP3 r5, c30, r0, 0" + end, "3 in a row");
  rejects(".pixel\nDP3 r5, 1, r0, 0" + end, "needs registers or constants");
  rejects(".pixel\nDP3 r1, r0, c0, 0" + end, "before it has finished");
  rejects(".pixel\nIF r0\nOUT.0.end 0, 0, 0\nENDIF", "not allowed inside an IF");
  rejects(".pixel\nELSE" + end, "ELSE without");
  rejects(".pixel\nENDIF" + end, "ENDIF without");
  rejects(".pixel\nIF r0\nELSE\nELSE\nENDIF" + end, "already has an ELSE");
  rejects(".pixel\nIF r0\nIF r0\nIF r0\nIF r0\nIF r0" + end, "4 deep");
  // r5 is only written in some lanes, so the others would read old data.
  rejects(".pixel\nIF r0\nMOV r5, 1\nENDIF\nMOV r6, r5" + end, "r5 is read");
  rejects(".pixel\nIF r0\nMOV r5, 1\nELSE\nMOV r6, r5\nENDIF" + end, "line 5: r5 is read");
  rejects(".pixel\nMOV r5, 1", "no OUT with .end");
  rejects(".pixel\nOUT.0 0, 0, 0", "must end on slot 0");
  rejects(".pixel\nOUT.1.end 0, 0, 0", "no slot 1");
  rejects(".pixel" + end + "\nMOV r5, 1", "line 3: this comes after");
  rejects(".vertex\nOUT.0 0, 0, 0\nOUT.0 0, 0, 0", "written twice");
  rejects(".vertex\nOUT.0 0, 0, 0\nOUT.2.end 0, 0, 0", "before writing every slot");

  // Written on both sides, so every lane has a value.
  assemble(".pixel\nIF r0\nMOV r5, 1\nELSE\nMOV r5, 2\nENDIF\nOUT.0.end r5, 0, 0");
}

static Corner corner(double x, double y, double z = 0.5, double q = 1, double v0 = 0) {
  return {fixed(x), fixed(y), fixed(z), fixed(q), fixed(v0), 0, 0, 0};
}

static void test_setup() {
  Triangle t;
  // Clockwise on screen is the front. Area is 8 x 4 pixels.
  Corner front[3] = {corner(10, 20, 0, 1, 1), corner(18, 20, 0, 1, 3), corner(10, 24, 0, 1, 2)};
  CHECK_EQ(setup_triangle(front, t), true);
  CHECK_EQ(t.x0, 10);
  CHECK_EQ(t.x1, 17);
  CHECK_EQ(t.y0, 20);
  CHECK_EQ(t.y1, 23);
  CHECK_EQ(t.a[0], 0);
  CHECK_EQ(t.b[0], 8 * 16);
  CHECK_EQ(t.e[0], 8 * 128);  // 8 wide, half a pixel down, 8 fraction bits
  // v0 goes up by 2 over 8 pixels, and by 1 over 4 pixels, so 0.25 per pixel each way.
  CHECK_EQ(t.planes[2].dx, 1 << 26);
  CHECK_EQ(t.planes[2].dy, 1 << 26);
  CHECK_EQ(t.planes[2].at(10, 20), (1 << 28) + (1 << 26));  // half a pixel from the corner each way

  Corner back[3] = {front[0], front[2], front[1]};
  CHECK_EQ(setup_triangle(back, t), false);
  Corner too_near[3] = {front[0], front[1], corner(10, 24, 0, 1.0001)};
  CHECK_EQ(setup_triangle(too_near, t), false);
  Corner behind[3] = {front[0], front[1], corner(10, 24, 0, 0)};
  CHECK_EQ(setup_triangle(behind, t), false);
  Corner too_far_out[3] = {front[0], corner(2048, 20), front[2]};
  CHECK_EQ(setup_triangle(too_far_out, t), false);
  Corner off_screen[3] = {corner(-20, 5), corner(-10, 5), corner(-20, 9)};
  CHECK_EQ(setup_triangle(off_screen, t), false);
}

// Splits the screen into triangles at random points. With no gaps and no
// overlaps, every pixel is drawn exactly once.
static void test_shared_edges() {
  std::mt19937 random(1);
  for (int round = 0; round < 50; round++) {
    const int n = 6;
    double px[n + 1][n + 1], py[n + 1][n + 1];
    for (int j = 0; j <= n; j++)
      for (int i = 0; i <= n; i++) {
        // Odd rounds use only pixel centers, which makes ties on edges common.
        auto jitter = [&] { return round % 2 ? int(random() % 15) + 0.5 : (random() % 241) / 16.0; };
        px[j][i] = i * WIDTH / n + (i > 0 && i < n ? jitter() : i ? 8 : -8);
        py[j][i] = j * HEIGHT / n + (j > 0 && j < n ? jitter() : j ? 8 : -8);
      }
    std::vector<int> drawn(WIDTH * HEIGHT);
    auto draw = [&](Corner a, Corner b, Corner c) {
      Corner corners[3] = {a, b, c};
      Triangle t;
      if (!setup_triangle(corners, t)) return;
      for (const Block& block : rasterize(t))
        for (int lane = 0; lane < 4; lane++)
          if (block.mask >> lane & 1) drawn[(block.y + (lane >> 1)) * WIDTH + block.x + (lane & 1)]++;
    };
    for (int j = 0; j < n; j++)
      for (int i = 0; i < n; i++) {
        Corner a = corner(px[j][i], py[j][i]), b = corner(px[j][i + 1], py[j][i + 1]);
        Corner c = corner(px[j + 1][i + 1], py[j + 1][i + 1]), d = corner(px[j + 1][i], py[j + 1][i]);
        draw(a, b, c);
        draw(a, c, d);
      }
    int wrong = 0;
    for (int count : drawn) wrong += count != 1;
    CHECK_EQ(wrong, 0);
  }
}

// Draws whole pictures: one wall that is tilted away, then nearer and farther walls.
static void test_picture() {
  Gpu gpu;
  const uint32_t picture1 = 0x40000, depth = 0x80000, texture = 0xC0000, vertices = 0x100000;
  auto load = [&](int at, const std::string& source) {
    for (uint32_t word : assemble(source).words) gpu.write_reg(REG_PROGRAM + 4 * at++, word);
  };
  // Corners already hold screen x, y and z, then q, u and v.
  load(0, R"(.vertex
    MUL r6, r4, r3
    MUL r7, r5, r3
    OUT.0 r0, r1, r2
    OUT.1 r3, r6, r7
    OUT.2.end 0, 0, 0)");
  load(100, R"(.pixel
    RCP r5, r0
    MUL r1, r1, r5
    MUL r2, r2, r5
    TEX r6, r1, r2
    OUT.0.end r6, r7, r8)");
  for (int v = 0; v < 128; v++)
    for (int u = 0; u < 128; u++) gpu.write16(texture_address(texture, u, v), uint16_t(v << 7 | u));
  gpu.write_reg(REG_FB1_BASE, picture1);
  gpu.write_reg(REG_DEPTH_BASE, depth);
  gpu.write_reg(REG_TEX_BASE, texture);
  gpu.write_reg(REG_VTX_BASE, vertices);
  gpu.write_reg(REG_VTX_COUNT, 6);
  gpu.write_reg(REG_PS_START, 100);
  gpu.write_reg(REG_CLEAR_COLOR, 0xABCD);
  gpu.write_reg(REG_CTRL, CLEAR);

  // Left edge at q = 1, right edge at q = 0.25, so u is curved across the screen.
  auto wall = [&](double x0, double x1, double z, double q_right) {
    double c[4][6] = {{x0, 0, z, 1, 0, 0},
                      {x1, 0, z, q_right, 1, 0},
                      {x1, 240, z, q_right, 1, 1},
                      {x0, 240, z, 1, 0, 1}};
    int order[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++)
      for (int k = 0; k < 8; k++)
        gpu.write32(vertices + i * 32 + k * 4, k < 6 ? uint32_t(fixed(c[order[i]][k])) : 0);
    gpu.write_reg(REG_CTRL, DRAW);
  };
  wall(0, 320, 0.5, 0.25);
  CHECK_EQ(gpu.read_reg(REG_TRIANGLES_DRAWN), 2);

  int wrong = 0;
  for (int y = 0; y < HEIGHT; y++)
    for (int x = 0; x < WIDTH; x++) {
      double s = (x + 0.5) / 320, q = 1 + (0.25 - 1) * s;
      // u*q goes evenly from 0 to 0.25 across the screen. Divide by q to get u.
      double u = 0.25 * s / q * 128;
      int texel = gpu.read16(picture_address(picture1, x, y));
      // Within 0.02 of a texel border, either side is acceptable.
      if ((texel & 127) != int(u) && std::abs(u - std::round(u)) > 0.02) wrong++;
    }
  CHECK_EQ(wrong, 0);
  CHECK_EQ(gpu.read16(depth_address(depth, 5, 5)), 0x8000);

  // A farther wall changes nothing. The same depth doesn't pass either.
  uint32_t shaded = gpu.read_reg(REG_BLOCKS_SHADED);
  wall(0, 320, 0.75, 1);
  wall(0, 320, 0.5, 1);
  CHECK_EQ(gpu.read_reg(REG_BLOCKS_SHADED), shaded);
  // A nearer one covers exactly its own columns, 128 to 191.
  wall(128, 192, 0.25, 1);
  CHECK_EQ(gpu.read16(depth_address(depth, 127, 9)), 0x8000);
  CHECK_EQ(gpu.read16(depth_address(depth, 128, 9)), 0x4000);
  CHECK_EQ(gpu.read16(depth_address(depth, 191, 9)), 0x4000);
  CHECK_EQ(gpu.read16(depth_address(depth, 192, 9)), 0x8000);

  // After a swap, commands go to the other picture.
  gpu.write_reg(REG_CTRL, PRESENT);
  CHECK_EQ(gpu.read_reg(REG_FRONT), 1);
  gpu.write_reg(REG_CTRL, CLEAR);
  CHECK_EQ(gpu.read16(0), 0xABCD);
  CHECK_EQ(gpu.read16(picture_address(picture1, 319, 239)) != 0xABCD, true);
  CHECK_EQ(gpu.read_reg(REG_BLOCKS_SHADED), 0);
}

int main() {
  test_alu();
  test_programs();
  test_assembler();
  test_program_rules();
  test_setup();
  test_shared_edges();
  test_picture();
  printf("model: %s, %d of %d checks passed\n", failures ? "FAIL" : "PASS", checks - failures, checks);
  return failures != 0;
}
