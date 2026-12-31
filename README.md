# quadlane-gpu

A small programmable 3D GPU written in SystemVerilog. It reads triangles from memory, runs your own shader programs on them, and outputs a 320×240 picture as video.

The name comes from the four lanes inside the shader core: there is **one core that works on four corners or four pixels at a time**, not four separate cores.

**Status:** the architecture is settled and the repo is set up. The detailed spec is next, and no GPU blocks have been written yet.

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

| Folder | What goes in it |
|---|---|
| [`rtl/`](rtl/) | The GPU itself, in SystemVerilog |
| [`model/`](model/) | A C++ version of the GPU that gives the correct answers to compare the hardware against |
| [`asm/`](asm/) | The assembler, a Python program that turns shader text into the GPU's machine code, and example shaders |
| [`tests/`](tests/) | Simulation tests, written in Python |
| [`synth/`](synth/) | Scripts that turn the RTL into logic gates and measure its size and speed |
| [`docs/`](docs/) | The architecture and the spec |
| [`scripts/`](scripts/) | Helper scripts, such as lint |

## Getting started

You need Linux, macOS, or Windows with WSL, and a conda-style package manager such as [Miniforge](https://conda-forge.org/download/). This installs every tool at the version the automatic checks use:

```sh
conda env create -f environment.yml
conda activate quadlane-gpu
```

Then:

```sh
make lint    # check the SystemVerilog for mistakes without running it
make test    # simulate the design and run the tests
make clean   # delete build files
```

To record waveforms, run `make test WAVES=1`. Each test leaves a `dump.fst` file under `build/`, which you can open in [Surfer](https://surfer-project.org/) or GTKWave.

## Tools

| Tool | Job |
|---|---|
| [Verilator](https://verilator.org/) | Checks the SystemVerilog and simulates it |
| [cocotb](https://www.cocotb.org/) | Lets the tests drive the simulated hardware from Python |
| [pytest](https://pytest.org/) | Finds and runs the tests |
| [Yosys](https://yosyshq.net/yosys/) and [OpenSTA](https://github.com/The-OpenROAD-Project/OpenSTA) | Turn the RTL into gates and check its speed (planned) |

GitHub runs `make lint` and `make test` on every push.
