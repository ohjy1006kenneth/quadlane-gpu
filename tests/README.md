# Tests

Each block gets its own folder with two kinds of Python code in it:

- `test_*.py` tells pytest which module to build and simulate, using `simulate()` from [`sim.py`](sim.py).
- `cocotb_*.py` runs inside the simulation. It sets the inputs, waits for clock edges, and checks the outputs.

[`smoke/`](smoke/) is a complete small example. It simulates a counter, which is not part of the GPU, to prove that the tools work. Copy it when you add the first real block.
