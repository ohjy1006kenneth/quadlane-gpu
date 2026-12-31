// The C++ model's functions, for use in testbenches. The other half is dpi.cpp.
package model_pkg;

  // Puts registers, programs, constants and memory back to 0.
  import "DPI-C" function void model_reset();

  // Control registers, at the byte offsets in the spec. Programs, constants
  // and the texture address are set here too. Writing CTRL runs the whole
  // command before it returns.
  import "DPI-C" function void model_write_reg(input int offset, input int data);
  import "DPI-C" function int model_read_reg(input int offset);

  // Outside memory, 32 bits at a time.
  import "DPI-C" function void model_write_mem(input int address, input int data);
  import "DPI-C" function int model_read_mem(input int address);

  // The right answer for one lane of one instruction: MOV, ADD, MUL, MAD, RCP,
  // MIN, MAX, FRC or CMP. a, b and c are the values before any negation.
  import "DPI-C" function int model_alu(
    input int instruction, input int a, input int b, input int c
  );

  // The right answer for a whole program running on one thread group.
  //   count   what CNT returns, because the model has no clock
  //   trace   1 prints every instruction and its result
  //   launch  launch[reg * 4 + lane] is loaded into r0 to r7
  //   result  result[(slot * 3 + value) * 4 + lane] is what OUT sent.
  //           Only compare the lanes that are in the mask.
  import "DPI-C" function void model_run_shader(
    input int start, input int is_pixel, input int mask, input int count, input int trace,
    input int launch[32], output int result[36]
  );

endpackage
