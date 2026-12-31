// Lets SystemVerilog testbenches call the model. The other half is model_pkg.sv.
#include <cstdio>
#include <cstdlib>
#include <exception>

#include "gpu.h"

static Gpu gpu;

// An error in the model stops the simulation, so a test can't pass by accident.
template <typename Function>
static auto stop_on_error(Function function) {
  try {
    return function();
  } catch (const std::exception& error) {
    fprintf(stderr, "GPU model: %s\n", error.what());
    exit(1);
  }
}

extern "C" {

void model_reset() { gpu = Gpu(); }
void model_write_reg(int offset, int data) {
  stop_on_error([&] { gpu.write_reg(uint32_t(offset), uint32_t(data)); });
}
int model_read_reg(int offset) {
  return stop_on_error([&] { return int(gpu.read_reg(uint32_t(offset))); });
}
void model_write_mem(int address, int data) {
  stop_on_error([&] { gpu.write32(uint32_t(address), uint32_t(data)); });
}
int model_read_mem(int address) {
  return stop_on_error([&] { return int(gpu.read32(uint32_t(address))); });
}

int model_alu(int instruction, int a, int b, int c) {
  return alu(Instruction::decode(uint32_t(instruction)), a, b, c);
}

void model_run_shader(int start, int is_pixel, int mask, int count, int trace, const int* launch,
                      int* result) {
  ThreadGroup group;
  group.mask = mask & 15;
  group.count = count;
  group.trace = trace;
  for (int i = 0; i < 32; i++) group.r[i / 4][i % 4] = launch[i];
  stop_on_error([&] { gpu.run_shader(group, start, is_pixel ? Kind::Pixel : Kind::Vertex); });
  for (int i = 0; i < 36; i++) result[i] = group.out[i / 12][i / 4 % 3][i % 4];
  if (trace) fflush(stdout);
}
}
