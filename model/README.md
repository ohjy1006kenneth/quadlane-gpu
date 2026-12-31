# C++ model

This is the whole GPU written as an ordinary program. It has no clock and no wires. It only works out the right answers, so testbenches can compare the hardware with it bit by bit.

| File | Contents |
|---|---|
| `shader.h`, `shader.cpp` | The shader core: instruction format, program rules, and what each instruction does |
| `gpu.h`, `gpu.cpp` | Every other block: registers, vertex fetch, triangle setup, rasterizer, depth, interpolator, texture, picture |
| `assembler.cpp` | Turns shader text into instruction words |
| `main.cpp` | The command line tool behind `make asm` and `make demo` |
| `test.cpp` | Tests for the model and the assembler |
| `model_pkg.sv`, `dpi.cpp` | The functions a testbench can call |
| `dpi_test.sv` | Checks that those calls work |

## Where to start reading

You only need the shader core part for now. In this order, it's a little over 200 lines:

1. `Instruction` in `shader.h`: the fields packed into each 32-bit instruction.
2. The **Arithmetic** section of `shader.cpp`: how numbers are stored, rounded and limited. `multiply_add` matters most, because most instructions use it.
3. `alu` in `shader.cpp`: what each simple instruction does in one lane.
4. `ThreadGroup::run` in `shader.cpp`: how four lanes run a program together, including `IF` and `ELSE`.
5. `test_alu` in `test.cpp`: small examples with the answers worked out by hand.

## Commands

```sh
make demo        # draw a picture into build/demo.bmp
make asm         # turn shaders/*.asm into build/*.hex, for $readmemh
make test-model  # test the model and the assembler, without UVM
```

## Using it in a testbench

`make test` builds the model into every testbench. Import `model_pkg` and call it from the scoreboard:

```systemverilog
expected = model_alu(instruction, a, b, c);  // one lane, one instruction
```

`model_alu` is enough to test the arithmetic on its own. `model_run_shader` runs a whole program on four lanes, and its `trace` option prints the result of every instruction, which shows where the hardware first went wrong. The arguments are explained in [`model_pkg.sv`](model_pkg.sv).

## Writing shaders

Programs are in [`shaders/`](../shaders/). Each one starts with `.vertex` or `.pixel`, and `;` starts a comment.

```asm
.pixel
RCP r5, r0                ; r5 = 1 / r0
MAD.clamp r6, r1, r5, c2  ; r6 = r1 * r5 + c2, limited to 0..1
CMP.lt r7, r6, 0.5        ; 1 if r6 < 0.5, else 0
IF r7
  MOV r6, 0.5
ENDIF
OUT.0.end r6, r6, r6      ; red, green, blue
```

- Sources are registers `r0` to `r15`, constants `c0` to `c31`, or the numbers 0, 0.125, 0.25, 0.5, 1, 2, 4 and 8. A `-` in front negates any of them.
- `CMP` needs `.lt`, `.ge`, `.eq` or `.ne`.
- `OUT` needs its slot number, and the last one needs `.end`.
- `DP3 r8, r0, c0, c3` reads three in a row from the first two sources: r0 to r2 and c0 to c2.
- `TEX r6, r1, r2` writes three registers, r6 to r8.

The assembler rejects programs that break a rule in the spec, and says which line. One rule is easy to trip over: a register first written inside an `IF` can't be used after `ENDIF` unless the `ELSE` side wrote it too. Otherwise some lanes would read leftover data.

## What it doesn't model

Anything that depends on time: cycle counts, stalls, and cache hits and misses. `CNT` returns whatever number the testbench gives it. Reading one of the other counters is an error.
