// The whole GPU: control registers, memory, and every block around the shader core.
#pragma once

#include "shader.h"

constexpr int WIDTH = 320;
constexpr int HEIGHT = 240;

// Byte offsets of the control registers.
enum Reg {
  REG_ID = 0x000,
  REG_CTRL = 0x004,
  REG_STATUS = 0x008,
  REG_VTX_BASE = 0x010,
  REG_VTX_COUNT = 0x014,
  REG_TEX_BASE = 0x018,
  REG_DEPTH_BASE = 0x01C,
  REG_FB0_BASE = 0x020,
  REG_FB1_BASE = 0x024,
  REG_CLEAR_COLOR = 0x028,
  REG_VS_START = 0x02C,
  REG_PS_START = 0x030,
  REG_FRONT = 0x034,
  REG_BLOCKS_SHADED = 0x05C,
  REG_TRIANGLES_DRAWN = 0x060,
  REG_TRIANGLES_DROPPED = 0x064,
  REG_CONSTANTS = 0x080,
  REG_PROGRAM = 0x400,
};
enum Command { CLEAR = 1, DRAW = 2, PRESENT = 4 };

// What the vertex program sends to triangle setup, in Q16.16.
enum CornerValue { X, Y, Z, Q, V0, V1, V2, V3 };
using Corner = std::array<int32_t, 8>;

// A value that changes evenly across the screen, in Q20.28.
struct Plane {
  int64_t base;    // at the center of pixel (0, 0)
  int64_t dx, dy;  // change per pixel
  int64_t at(int x, int y) const;
};

// What triangle setup sends to the rasterizer and the plane store.
struct Triangle {
  int x0, x1, y0, y1;  // bounding box in pixels, both ends included
  int32_t a[3], b[3];  // edge slopes, 4 fraction bits: E changes by a per x and b per y
  int64_t e[3];        // edge values at the first block's top-left pixel center, 8 fraction bits
  Plane planes[6];     // z, q, v0, v1, v2, v3
};

// Returns false if the triangle is dropped.
bool setup_triangle(const Corner corners[3], Triangle& triangle);

// One 2x2 pixel block. x and y are pixels, so they are always even.
struct Block {
  int x, y, mask;
};
// The blocks that have at least one covered pixel, in scan order.
std::vector<Block> rasterize(const Triangle& triangle);

class Gpu {
 public:
  explicit Gpu(size_t memory_bytes = 2 << 20) : memory(memory_bytes) {}

  // The host's view. Each command finishes before write_reg returns.
  void write_reg(uint32_t offset, uint32_t data);
  uint32_t read_reg(uint32_t offset) const;

  // Outside memory, lowest byte first.
  uint16_t read16(uint32_t address) const;
  void write16(uint32_t address, uint16_t data);
  uint32_t read32(uint32_t address) const;
  void write32(uint32_t address, uint32_t data);

  // Runs one thread group with the current program, constants and texture.
  // Throws if the program breaks a rule.
  void run_shader(ThreadGroup& group, int start, Kind kind) const;

 private:
  void clear();
  void draw();
  void draw_triangle(const Triangle& triangle);
  uint32_t reg(int offset) const { return regs[offset / 4]; }
  uint32_t hidden_picture() const { return reg(front ? REG_FB0_BASE : REG_FB1_BASE); }

  std::vector<uint8_t> memory;
  uint32_t regs[32] = {};
  std::array<int32_t, 32> constants = {};
  std::vector<uint32_t> program = std::vector<uint32_t>(PROGRAM_SIZE);
  int front = 0;
};

// Byte addresses of one pixel or texel.
uint32_t picture_address(uint32_t base, int x, int y);
uint32_t depth_address(uint32_t base, int x, int y);
uint32_t texture_address(uint32_t base, int u, int v);
