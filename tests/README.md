# Tests

Each hardware block gets one folder here with a UVM testbench. `uvm/` is the UVM library itself, which you don't need to edit.

## How a UVM test works

UVM splits a test into small parts that each do one job. In [`counter/`](counter/), they are:

```mermaid
flowchart LR
    SEQ[Sequence] -->|items| DRV[Driver]
    DRV -->|sets inputs| DUT[Counter]
    DUT -->|signals| MON[Monitor]
    MON -->|what happened| SB[Scoreboard]
```

| Part | Job |
|---|---|
| Item | What happens in one clock cycle, such as "enable is on" |
| Sequence | Makes the list of items to send, mostly random |
| Sequencer | Passes items from the sequence to the driver. UVM provides it |
| Driver | Turns each item into signals on the block's inputs |
| Monitor | Watches the signals and reports what it saw. It never changes them |
| Scoreboard | Works out the right answer itself and compares. For GPU blocks, it asks the [C++ model](../model/) |
| Test | Creates the parts, connects them and starts the sequence |

The driver and scoreboard never talk to each other. The scoreboard only trusts what the monitor saw on the wires.

## Files in each folder

| File | Contents |
|---|---|
| `counter_if.sv` | The wires between the testbench and the block |
| `counter_pkg.sv` | The UVM parts above |
| `counter_tb.sv` | The top level: the clock, the block, and the start of the test |

The counter itself is in `counter/counter.sv` because it is only an example. Real blocks live in `rtl/`.

## Adding a testbench

1. Copy `counter/` to a folder named after the block, without `counter.sv`.
2. Rename the files and the names inside them. `make test` expects `<block>_pkg.sv`, `<block>_tb.sv` and a test class called `<block>_test`, and finds the folder by itself.
3. Keep the `+BREAK` option in the top level. `make test` runs every testbench a second time with it, which corrupts the block's output. If the scoreboard doesn't notice, `make test` fails.
