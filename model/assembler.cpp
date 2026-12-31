// Turns assembly text into instruction words. The syntax is in model/README.md.
#include <algorithm>
#include <sstream>
#include <stdexcept>

#include "shader.h"

// Reads "r5", "c12" or a built-in number such as "0.5". Returns the 6-bit source number.
static int parse_source(const std::string& text) {
  static const std::vector<std::pair<std::string, int>> builtins = {
      {"0", 16}, {"1", 17}, {"2", 18}, {"0.5", 19}, {"0.25", 20}, {"4", 21}, {"0.125", 22}, {"8", 23}};
  for (auto& [name, number] : builtins)
    if (text == name) return number;

  bool digits = text.size() >= 2 && text.size() <= 3 &&
                std::all_of(text.begin() + 1, text.end(), [](char ch) { return isdigit(ch); });
  if (digits && text[0] == 'r' && std::stoi(text.substr(1)) < 16) return std::stoi(text.substr(1));
  if (digits && text[0] == 'c' && std::stoi(text.substr(1)) < 32) return 32 + std::stoi(text.substr(1));
  throw std::runtime_error("'" + text + "' is not r0 to r15, c0 to c31, or one of the numbers " +
                           "0, 0.125, 0.25, 0.5, 1, 2, 4, 8. Put other numbers in a constant");
}

static Instruction parse_instruction(const std::string& line) {
  // The first word is the name with its options, such as "out.2.end".
  size_t space = line.find_first_of(" \t");
  std::stringstream name(line.substr(0, space));
  std::string word;
  std::getline(name, word, '.');

  Instruction in;
  int op = 0;
  std::string upper = word;
  std::transform(upper.begin(), upper.end(), upper.begin(), ::toupper);
  while (op < 16 && upper != OPS[op].name) op++;
  if (op == 16) throw std::runtime_error("there is no instruction called '" + word + "'");
  in.op = Op(op);
  const OpInfo& info = OPS[op];

  bool has_choice = false;  // CMP needs a comparison and OUT needs a slot
  while (std::getline(name, word, '.')) {
    static const std::vector<std::string> comparisons = {"lt", "ge", "eq", "ne"};
    auto comparison = std::find(comparisons.begin(), comparisons.end(), word);
    if (info.can_clamp && word == "clamp") {
      in.mod |= 1;
    } else if (op == CMP && !has_choice && comparison != comparisons.end()) {
      in.mod = int(comparison - comparisons.begin());
      has_choice = true;
    } else if (op == OUT && !has_choice && (word == "0" || word == "1" || word == "2")) {
      in.mod |= std::stoi(word);
      has_choice = true;
    } else if (op == OUT && word == "end") {
      in.mod |= 4;
    } else {
      throw std::runtime_error(upper + " has no option '." + word + "'");
    }
  }
  if (op == CMP && !has_choice) throw std::runtime_error("CMP needs .lt, .ge, .eq or .ne");
  if (op == OUT && !has_choice) throw std::runtime_error("OUT needs a slot: .0, .1 or .2");

  // The rest is the destination and the sources, separated by commas.
  std::vector<std::string> operands;
  if (space != std::string::npos) {
    std::string rest = line.substr(space);
    rest.erase(std::remove_if(rest.begin(), rest.end(), ::isspace), rest.end());
    std::stringstream list(rest);
    while (std::getline(list, word, ',')) operands.push_back(word);
    if (!rest.empty() && rest.back() == ',') operands.push_back("");
  }
  size_t expected = info.has_dst + info.sources;
  if (operands.size() != expected)
    throw std::runtime_error(upper + " takes " + std::to_string(expected) + " operands, not " +
                             std::to_string(operands.size()));

  if (info.has_dst) {
    in.dst = parse_source(operands[0]);
    if (in.dst > 15) throw std::runtime_error("the first operand must be a register, r0 to r15");
  }
  for (int i = 0; i < info.sources; i++) {
    std::string source = operands[info.has_dst + i];
    in.neg[i] = !source.empty() && source[0] == '-';
    in.src[i] = parse_source(source.substr(in.neg[i]));
  }
  return in;
}

Assembled assemble(const std::string& source) {
  Assembled result = {};
  bool has_kind = false;
  std::vector<int> line_numbers;  // the source line of each instruction

  std::stringstream lines(source);
  std::string line;
  int number = 0;
  auto fail = [](int at, const std::string& message) {
    throw std::runtime_error("line " + std::to_string(at) + ": " + message);
  };

  while (std::getline(lines, line)) {
    number++;
    line = line.substr(0, line.find(';'));
    size_t first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos) continue;
    line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
    std::transform(line.begin(), line.end(), line.begin(), ::tolower);

    if (line == ".vertex" || line == ".pixel") {
      if (has_kind) fail(number, "the kind of program was already given");
      result.kind = line == ".vertex" ? Kind::Vertex : Kind::Pixel;
      has_kind = true;
      continue;
    }
    if (!has_kind) fail(number, "the program must start with .vertex or .pixel");
    try {
      result.words.push_back(parse_instruction(line).encode());
    } catch (const std::runtime_error& error) {
      fail(number, error.what());
    }
    line_numbers.push_back(number);
  }

  if (result.words.empty()) throw std::runtime_error("there are no instructions");
  if (result.words.size() > PROGRAM_SIZE) throw std::runtime_error("more than 256 instructions");
  int where = 0;
  std::string error = check_program(result.words, 0, result.kind, &where);
  if (where >= int(line_numbers.size())) where = int(line_numbers.size()) - 1;
  if (!error.empty()) fail(line_numbers[where], error);
  if (where + 1 != int(line_numbers.size()))
    fail(line_numbers[where + 1], "this comes after the end of the program");
  return result;
}
