# RTL

The GPU's hardware description goes here. Nothing is written yet. These are the planned blocks:

| Folder | Block | Job |
|---|---|---|
| `control/` | Control registers | Holds settings, constants and the start bit |
| `vertex_fetch/` | Vertex fetch | Reads triangle corners from memory |
| `shader_core/` | Shader core | Runs shader programs on four corners or pixels at once |
| `setup/` | Triangle setup | Turns three corners into edges and slopes |
| `raster/` | Rasterizer | Finds which pixels a triangle covers |
| `depth/` | Depth test | Drops pixels hidden behind something closer |
| `interp/` | Interpolator | Works out texture position and light for each pixel |
| `texture/` | Texture lookup | Fetches texture colors for the shader core |
| `pixel_out/` | Pixel output | Writes finished colors in the right order |
| `display/` | Display output | Sends the finished picture out as video |
| `memory/` | Memory arbiter | Shares the one memory port between blocks |
| `common/` | Shared parts | The cache used by both depth and texture, queues, and shared types |

## Rules

- One module or package per file, and the file has the same name: module `rasterizer` lives in `rasterizer.sv`.
- Package names end in `_pkg`. A package may only use packages that come before it in alphabetical order.
- Each block has a testbench in [`tests/`](../tests/).
- `make lint` finds new files by itself. Warnings count as errors.
