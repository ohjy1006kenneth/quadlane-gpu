// The shader core: instruction format, program rules, and what each instruction does.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

constexpr int LANES = 4;
constexpr int PROGRAM_SIZE = 256;
constexpr int32_t ONE = 1 << 16;  // 1.0 in Q16.16

enum Op { MOV, ADD, MUL, MAD, DP3, RCP, MIN, MAX, FRC, CMP, IF, ELSE, ENDIF, TEX, OUT, CNT };

struct OpInfo {
  const char* name;
  int sources;     // how many of A, B, C it reads
  bool has_dst;    // writes a register
  bool can_clamp;  // mod bit 0 limits the result to 0..1
};
extern const OpInfo OPS[16];

// One value for each lane.
using Lanes = std::array<int32_t, LANES>;

struct Instruction {
  Op op = MOV;
  int dst = 0;
  int mod = 0;
  bool neg[3] = {};  // negate A, B, C
  int src[3] = {};   // 6-bit source numbers of A, B, C

  static Instruction decode(uint32_t word);
  uint32_t encode() const;
  std::string text() const;  // as written in assembly
};

// Fixed-point helpers. The hardware must round and saturate in exactly this way.
int64_t saturate(__int128 value, int bits);
__int128 round_shift(__int128 value, int bits);

// The result of an instruction that needs only one lane's A, B and C:
// MOV, ADD, MUL, MAD, RCP, MIN, MAX, FRC and CMP. Includes negate and clamp.
int32_t alu(const Instruction& in, int32_t a, int32_t b, int32_t c);

enum class Kind { Vertex, Pixel };

// Checks the program that starts at `start` against the rules in the spec.
// Returns what is wrong, or an empty string. `where` is set to the bad address.
std::string check_program(const std::vector<uint32_t>& program, int start, Kind kind,
                          int* where = nullptr);

// Runs a program for one thread group (4 corners or 4 pixels).
struct ThreadGroup {
  // Set these before run().
  std::array<Lanes, 16> r = {};
  int mask = 15;                                   // bit n is lane n
  std::function<uint16_t(int u, int v)> texel;     // answers TEX, u and v are 0 to 127
  int count = 0;                                   // what CNT returns, in cycles
  bool trace = false;                              // print every instruction

  // Filled in by run(): out[slot][value][lane]. Ignore lanes that are not in the mask.
  Lanes out[3][3] = {};

  void run(const std::vector<uint32_t>& program, int start, const std::array<int32_t, 32>& c);
};

// Turns assembly text into instruction words. Throws std::runtime_error with
// the line number if something is wrong.
struct Assembled {
  Kind kind;
  std::vector<uint32_t> words;
};
Assembled assemble(const std::string& source);
