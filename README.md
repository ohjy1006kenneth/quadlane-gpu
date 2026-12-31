# quadlane-gpu

A small programmable 3D GPU written in SystemVerilog. It reads triangles from memory, runs your own shader programs on them, and outputs a 320×240 picture as video.

The name comes from the four lanes inside the shader core: there is **one core that works on four corners or four pixels at a time**, not four separate cores.

**Status:** the architecture is settled and the repo is set up. The C++ model and the shader assembler work, and no GPU blocks have been written yet.

## How it works

```mermaid
flowchart TD
    MEM[(Outside memory)] <--> ARB[Memory arbiter]
    ARB --> VF[Vertex fetch]
    VF -->|triangle corners| CORE[Shader core<br/>4 lanes, 4 thread groups]
    CORE -->|moved corners| SETUP[Triangle setup]
    SETUP --> RAS[Rasterizer]
    RAS -->|2×2 pixel blocks| DEPTH[Depth test and cache]
    DEPTH -->|visible pixels| INTERP[Interpolator]
    INTERP --> CORE
    CORE <--> TEX[Texture cache]
    CORE -->|colors| OUT[Pixel output]
    OUT --> ARB
    DEPTH <--> ARB
    ARB --> TEX
    ARB --> DISP[Display output]
    REG[Control registers] --> VF
    REG --> CORE
```

The shader core is used twice per frame. First it moves the triangle corners into place, then it colors the pixels. The blocks around it are fixed hardware that feed it work or store its results.

For an interactive version with the size of each block, download [docs/architecture.html](docs/architecture.html) and open it in a browser.

## Folders

| Folder | What's in it |
|---|---|
| [`rtl/`](rtl/) | The GPU itself, in SystemVerilog (empty until the first block) |
| [`model/`](model/) | The GPU as a C++ program, which gives the right answers to test against |
| [`shaders/`](shaders/) | Programs for the shader core |
| [`tests/`](tests/) | One UVM testbench per block, plus the UVM library |
| [`docs/`](docs/) | The architecture map, and later the spec |
| [`scripts/`](scripts/) | What `make lint` and `make test` run |

The synthesis scripts will get a folder when work on them starts.

## Getting started

You need Linux, macOS, or Windows with WSL, and a conda-style package manager such as [Miniforge](https://conda-forge.org/download/). This installs every tool at the version the automatic checks use:

```sh
conda env create -f environment.yml
conda activate quadlane-gpu
```

Then:

```sh
make lint    # check the hardware for mistakes without running it
make test    # test the model, then build and run the UVM testbenches
make demo    # draw a picture with the C++ model into build/demo.bmp
make clean   # delete build files
```

The first `make test` downloads the UVM library. Building a testbench takes a minute or two, because the whole library is compiled with it. Running it takes a few seconds.

| Option | What it does |
|---|---|
| `make test BLOCK=counter` | Runs one testbench |
| `make test SEED=2` | Tries different random inputs. The same seed always gives the same inputs |
| `make test WAVES=1` | Records waveforms in `build/<block>-waves/run/dump.fst`, which [Surfer](https://surfer-project.org/) or GTKWave can open |

## Tools

| Tool | Job |
|---|---|
| [Verilator](https://verilator.org/) | The simulator. It checks the SystemVerilog and runs it |
| [UVM](https://github.com/chipsalliance/uvm-verilator) | The standard SystemVerilog library for building testbenches |
| [Z3](https://github.com/Z3Prover/z3) | Picks random inputs that follow the rules a test sets |

GitHub runs `make lint` and `make test` on every push.
