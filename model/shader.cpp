#include "shader.h"

#include <cstdio>

const OpInfo OPS[16] = {
    {"MOV", 1, true, true},     {"ADD", 2, true, true},    {"MUL", 2, true, true},
    {"MAD", 3, true, true},     {"DP3", 3, true, true},    {"RCP", 1, true, true},
    {"MIN", 2, true, true},     {"MAX", 2, true, true},    {"FRC", 1, true, true},
    {"CMP", 2, true, false},    {"IF", 1, false, false},   {"ELSE", 0, false, false},
    {"ENDIF", 0, false, false}, {"TEX", 2, true, false},   {"OUT", 3, false, false},
    {"CNT", 0, true, false},
};

// Source numbers: 0-15 are registers, 16-23 built-in values, 32-63 constants.
static bool is_register(int src) { return src < 16; }
static bool is_builtin(int src) { return src >= 16 && src < 32; }

static const int32_t BUILTINS[8] = {0,       ONE,     2 * ONE, ONE / 2,
                                    ONE / 4, 4 * ONE, ONE / 8, 8 * ONE};
static const char* BUILTIN_NAMES[8] = {"0", "1", "2", "0.5", "0.25", "4", "0.125", "8"};

// ---------------------------------------------------------------- Instruction format

Instruction Instruction::decode(uint32_t word) {
  Instruction in;
  in.op = Op(word >> 28);
  in.dst = (word >> 24) & 15;
  in.mod = (word >> 21) & 7;
  for (int i = 0; i < 3; i++) {
    in.neg[i] = (word >> (18 + i)) & 1;
    in.src[i] = (word >> (6 * i)) & 63;
  }
  return in;
}

uint32_t Instruction::encode() const {
  uint32_t word = uint32_t(op) << 28 | uint32_t(dst) << 24 | uint32_t(mod) << 21;
  for (int i = 0; i < 3; i++) word |= uint32_t(neg[i]) << (18 + i) | uint32_t(src[i]) << (6 * i);
  return word;
}

std::string Instruction::text() const {
  std::string s = OPS[op].name;
  if (OPS[op].can_clamp && (mod & 1)) s += ".clamp";
  if (op == CMP) s += std::string(".") + (const char*[]){"lt", "ge", "eq", "ne"}[mod & 3];
  if (op == OUT) s += "." + std::to_string(mod & 3) + (mod & 4 ? ".end" : "");

  const char* gap = " ";
  if (OPS[op].has_dst) {
    s += gap + ("r" + std::to_string(dst));
    gap = ", ";
  }
  for (int i = 0; i < OPS[op].sources; i++) {
    s += gap;
    gap = ", ";
    if (neg[i]) s += "-";
    if (is_register(src[i])) s += "r" + std::to_string(src[i]);
    else if (!is_builtin(src[i])) s += "c" + std::to_string(src[i] - 32);
    else s += src[i] < 24 ? BUILTIN_NAMES[src[i] - 16] : "reserved";
  }
  return s;
}

// ---------------------------------------------------------------- Arithmetic
//
// The GPU has no floating point. A Q16.16 value is a 32-bit integer that counts
// steps of 1/65536, so 1.5 is stored as 1.5 * 65536 = 98304.

// If a value doesn't fit, use the nearest one that does. Wrapping around instead
// would turn a color that is slightly too bright into a black or random one.
int64_t saturate(__int128 value, int bits) {
  __int128 largest = (__int128(1) << (bits - 1)) - 1;
  if (value > largest) return int64_t(largest);
  if (value < -largest - 1) return int64_t(-largest - 1);
  return int64_t(value);
}

// Drops `bits` fraction bits, rounding to the nearest value. A shift alone always
// rounds down, so adding half of the last kept bit first makes it round to nearest.
__int128 round_shift(__int128 value, int bits) {
  return (value + (__int128(1) << (bits - 1))) >> bits;
}

// The most negative number has no positive twin in 32 bits, so this can saturate too.
static int32_t negate(int32_t value) { return int32_t(saturate(-__int128(value), 32)); }

// A * B + C. Multiplying two values with 16 fraction bits gives 32 fraction bits,
// so C is shifted up by 16 to line up with the product before adding. The sum is
// then rounded back to 16 fraction bits. Rounding only once keeps it accurate.
static int32_t multiply_add(int32_t a, int32_t b, int32_t c) {
  __int128 exact = __int128(a) * b + (__int128(c) << 16);
  return int32_t(saturate(round_shift(exact, 16), 32));
}

// 1 / A. The stored integer is A * 2^16 and the answer must be (1 / A) * 2^16,
// which works out to 2^32 divided by the stored integer.
static int32_t reciprocal(int32_t a) {
  if (a == 0) return INT32_MAX;
  return int32_t(saturate((int64_t(1) << 32) / a, 32));  // C++ division rounds toward zero
}

static int32_t clamp_0_to_1(int32_t value) { return value < 0 ? 0 : value > ONE ? ONE : value; }

int32_t alu(const Instruction& in, int32_t a, int32_t b, int32_t c) {
  if (in.neg[0]) a = negate(a);
  if (in.neg[1]) b = negate(b);
  if (in.neg[2]) c = negate(c);

  int32_t result = 0;
  switch (in.op) {
    case MOV: result = a; break;
    case ADD: result = int32_t(saturate(__int128(a) + b, 32)); break;
    case MUL: result = multiply_add(a, b, 0); break;
    case MAD: result = multiply_add(a, b, c); break;
    case RCP: result = reciprocal(a); break;
    case MIN: result = a < b ? a : b; break;
    case MAX: result = a > b ? a : b; break;
    case FRC: result = a & 0xFFFF; break;  // the fraction bits are A minus its floor
    case CMP: {
      bool is_true[4] = {a < b, a >= b, a == b, a != b};
      return is_true[in.mod & 3] ? ONE : 0;
    }
    default: break;
  }
  return (in.mod & 1) ? clamp_0_to_1(result) : result;
}

// ---------------------------------------------------------------- Program rules

// `written` is the set of registers that hold a known value, one bit each.
static std::string check_instruction(const Instruction& in, int written) {
  const OpInfo& op = OPS[in.op];
  int largest_mod = op.can_clamp ? 1 : in.op == CMP ? 3 : in.op == OUT ? 7 : 0;
  if (in.mod > largest_mod) return "the mod field must be at most " + std::to_string(largest_mod);
  if (in.op == TEX && in.dst > 13) return "TEX writes 3 registers, so the first can be at most r13";

  for (int i = 0; i < op.sources; i++) {
    // DP3 reads three registers or constants in a row from A and from B.
    int width = in.op == DP3 && i < 2 ? 3 : 1;
    int first = in.src[i], last = first + width - 1;
    if (is_builtin(first)) {
      if (width == 3) return "DP3 needs registers or constants for its first two sources";
      if (first >= 24) return "a source uses a reserved built-in value";
      continue;
    }
    if (is_register(first) ? last > 15 : last > 63)
      return "DP3 reads 3 in a row, so the first can be at most r13 or c29";
    if (!is_register(first)) continue;
    for (int reg = first; reg <= last; reg++) {
      if (!(written >> reg & 1))
        return "r" + std::to_string(reg) + " is read, but may not have been written yet";
      if (reg > first && reg == in.dst)
        return "DP3 writes r" + std::to_string(reg) + " before it has finished reading it";
    }
  }
  return "";
}

std::string check_program(const std::vector<uint32_t>& program, int start, Kind kind, int* where) {
  struct Branch {
    int before;   // registers written before the IF
    int if_side;  // registers written by the end of the IF side
    bool has_else;
  };
  std::vector<Branch> branches;
  int written = kind == Kind::Vertex ? 0xFF : 0x1F;  // loaded at launch
  int last_slot = kind == Kind::Vertex ? 2 : 0;
  int slots = 0;

  int dummy;
  int& pc = where ? *where : dummy;
  for (pc = start; pc < int(program.size()) && pc < PROGRAM_SIZE; pc++) {
    Instruction in = Instruction::decode(program[pc]);
    std::string error = check_instruction(in, written);
    if (!error.empty()) return error;

    if (OPS[in.op].has_dst) written |= (in.op == TEX ? 7 : 1) << in.dst;
    switch (in.op) {
      case IF:
        if (branches.size() == 4) return "IF can only be nested 4 deep";
        branches.push_back({written, 0, false});
        break;
      case ELSE:
        if (branches.empty()) return "ELSE without an IF";
        if (branches.back().has_else) return "this IF already has an ELSE";
        branches.back().if_side = written;
        branches.back().has_else = true;
        written = branches.back().before;
        break;
      case ENDIF:
        if (branches.empty()) return "ENDIF without an IF";
        // After an IF, only registers written on both sides are known in every lane.
        written = branches.back().has_else ? written & branches.back().if_side
                                           : branches.back().before;
        branches.pop_back();
        break;
      case OUT: {
        int slot = in.mod & 3;
        bool end = in.mod & 4;
        if (!branches.empty()) return "OUT is not allowed inside an IF";
        if (slot > last_slot) return "this kind of program has no slot " + std::to_string(slot);
        if (slots >> slot & 1) return "slot " + std::to_string(slot) + " is written twice";
        slots |= 1 << slot;
        if (end != (slot == last_slot))
          return "the program must end on slot " + std::to_string(last_slot) + ", and only there";
        if (end) {
          if (slots != (2 << last_slot) - 1) return "the program ends before writing every slot";
          return "";
        }
        break;
      }
      default: break;
    }
  }
  return "the program has no OUT with .end";
}

// ---------------------------------------------------------------- Running a program

// Splits a 16-bit color into red (5 bits), green (6) and blue (5), and stretches
// each to 16 fraction bits. Repeating the bits makes full brightness 0xFFFF, just
// under 1.0. Filling with zeros would leave white slightly gray.
static std::array<int32_t, 3> expand_color(uint16_t color) {
  int r = color >> 11, g = (color >> 5) & 63, b = color & 31;
  return {r << 11 | r << 6 | r << 1 | r >> 4, g << 10 | g << 4 | g >> 2,
          b << 11 | b << 6 | b << 1 | b >> 4};
}

// All four lanes run the same instruction on their own registers. They can't jump
// to different places, so an IF doesn't skip code: the lanes that fail the
// condition are switched off and ignore instructions until ELSE or ENDIF.
void ThreadGroup::run(const std::vector<uint32_t>& program, int start,
                      const std::array<int32_t, 32>& c) {
  auto read = [&](int src, int lane) {
    if (is_register(src)) return r[src][lane];
    if (is_builtin(src)) return BUILTINS[src & 7];
    return c[src - 32];
  };
  int active = mask;       // the lanes that are switched on, one bit each
  std::vector<int> stack;  // the lanes that were on before each open IF

  for (int pc = start;; pc++) {
    Instruction in = Instruction::decode(program.at(pc));

    int condition = 0;
    for (int lane = 0; lane < LANES; lane++) {
      if (!(active >> lane & 1)) continue;
      int32_t a = read(in.src[0], lane);
      int32_t b = read(in.src[1], lane);
      int32_t c_value = read(in.src[2], lane);
      // alu() negates for itself. The instructions handled here use these.
      int32_t neg_a = in.neg[0] ? negate(a) : a;
      int32_t neg_b = in.neg[1] ? negate(b) : b;

      switch (in.op) {
        case DP3: {
          // A0*B0 + A1*B1 + A2*B2 + C. The hardware has one multiplier per lane, so
          // it takes three MAD steps, and each step rounds.
          int32_t sum = in.neg[2] ? negate(c_value) : c_value;
          for (int i = 0; i < 3; i++) {
            int32_t ai = read(in.src[0] + i, lane), bi = read(in.src[1] + i, lane);
            sum = multiply_add(in.neg[0] ? negate(ai) : ai, in.neg[1] ? negate(bi) : bi, sum);
          }
          r[in.dst][lane] = (in.mod & 1) ? clamp_0_to_1(sum) : sum;
          break;
        }
        case IF:
          condition |= (a != 0) << lane;
          break;
        case ELSE:
        case ENDIF:
          break;
        case TEX: {
          // The top 7 fraction bits pick one of 128 texels. Ignoring the whole-number
          // part is what makes the texture repeat.
          auto color = expand_color(texel((neg_a >> 9) & 127, (neg_b >> 9) & 127));
          for (int i = 0; i < 3; i++) r[in.dst + i][lane] = color[i];
          break;
        }
        case OUT:
          out[in.mod & 3][0][lane] = neg_a;
          out[in.mod & 3][1][lane] = neg_b;
          out[in.mod & 3][2][lane] = in.neg[2] ? negate(c_value) : c_value;
          break;
        case CNT:
          r[in.dst][lane] = (count > 32767 ? 32767 : count) << 16;
          break;
        default:
          r[in.dst][lane] = alu(in, a, b, c_value);
      }
    }

    // Switch lanes on and off. ELSE turns on the lanes that were on before the IF
    // and didn't run the IF side.
    if (in.op == IF) {
      stack.push_back(active);
      active &= condition;
    } else if (in.op == ELSE) {
      active = stack.back() & ~active;
    } else if (in.op == ENDIF) {
      active = stack.back();
      stack.pop_back();
    }

    if (trace) {
      printf("%3d  %-28s", pc, in.text().c_str());
      for (int i = 0; OPS[in.op].has_dst && i < (in.op == TEX ? 3 : 1); i++) {
        printf("  r%d =", in.dst + i);
        for (int32_t value : r[in.dst + i]) printf(" %08x", uint32_t(value));
      }
      printf("  lanes %d%d%d%d\n", active & 1, active >> 1 & 1, active >> 2 & 1, active >> 3 & 1);
    }
    if (in.op == OUT && (in.mod & 4)) return;
  }
}
