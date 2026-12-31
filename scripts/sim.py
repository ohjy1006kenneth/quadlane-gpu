"""Builds and runs the UVM testbenches in tests/. Used by `make test`.

Each testbench runs twice: once normally, which must pass, and once with
+BREAK, which corrupts the design's output and must be caught.
"""

import argparse
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
UVM = ROOT / "tests/uvm/src"


def build(block, waves):
    """Compile a testbench and return the path of the simulator."""
    folder = ROOT / "tests" / block
    out = ROOT / "build" / (block + ("-waves" if waves else ""))
    out.mkdir(parents=True, exist_ok=True)

    command = ["verilator", "--binary", "-j", "0", "--Mdir", out, "-o", "sim"]
    command += ["--top-module", f"{block}_tb", "--timescale", "1ns/1ps"]
    command += ["--assert", "--coverage-user", "--vpi"]
    # Every `if (!item.randomize())` triggers this warning. Lint still checks it.
    command += ["-Wno-WIDTHTRUNC"]
    # The UVM library is large, so quick compiling beats quick running.
    command += ["-CFLAGS", "-O0"]
    if waves:
        command += ["--trace-fst", "--trace-structs"]

    # Verilator finds modules and interfaces in these folders by file name.
    for path in [folder, ROOT / "rtl", *sorted((ROOT / "rtl").rglob("*/"))]:
        command += ["-y", path]
    command += [f"+incdir+{UVM}", UVM / "uvm_pkg.sv", UVM / "dpi/uvm_dpi.cc"]
    # The C++ model, which testbenches call through model_pkg.
    command += [ROOT / "model" / name for name in ("model_pkg.sv", "shader.cpp", "gpu.cpp", "dpi.cpp")]
    command += sorted((ROOT / "rtl").rglob("*_pkg.sv"))
    command += [folder / f"{block}_pkg.sv", folder / f"{block}_tb.sv"]

    log = out / "build.log"
    with log.open("w") as file:
        result = subprocess.run(command, stdout=file, stderr=subprocess.STDOUT, cwd=ROOT)
    if result.returncode != 0:
        sys.exit(f"{log.read_text()}\n{block}: build failed")
    return out / "sim"


def run(sim, block, seed, broken=False, waves=False):
    """Run the simulator. Returns (finished normally, UVM error count, log)."""
    folder = sim.parent / ("broken" if broken else "run")
    folder.mkdir(exist_ok=True)
    command = [sim, f"+UVM_TESTNAME={block}_test", "+UVM_NO_RELNOTES", f"+verilator+seed+{seed}"]
    command += ["+BREAK"] if broken else []
    command += ["+WAVES"] if waves else []
    log = folder / "sim.log"
    with log.open("w") as file:
        result = subprocess.run(command, stdout=file, stderr=subprocess.STDOUT, cwd=folder)

    # The simulator exits with 0 even after UVM errors, so read UVM's summary.
    counts = dict(re.findall(r"^UVM_(ERROR|FATAL) :\s*(\d+)$", log.read_text(), re.MULTILINE))
    finished = result.returncode == 0 and counts.get("FATAL") == "0" and "ERROR" in counts
    return finished, int(counts.get("ERROR", 0)), log


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("blocks", nargs="*", help="folders in tests/ (default: all)")
    parser.add_argument("--seed", type=int, default=1, help="picks the random inputs")
    parser.add_argument("--waves", action="store_true", help="record waveforms")
    args = parser.parse_args()

    blocks = args.blocks or sorted(p.parent.name for p in ROOT.glob("tests/*/*_tb.sv"))
    if not blocks:
        sys.exit("no testbenches found")

    failed = False
    for block in blocks:
        start = time.monotonic()
        print(f"{block}: building", flush=True)
        sim = build(block, args.waves)
        print(f"{block}: built in {time.monotonic() - start:.0f} s")

        finished, errors, log = run(sim, block, args.seed, waves=args.waves)
        if finished and errors == 0:
            print(f"{block}: PASS (seed {args.seed})")
        else:
            failed = True
            print(f"{log.read_text()}\n{block}: FAIL (seed {args.seed}), {errors} UVM errors")

        finished, errors, log = run(sim, block, args.seed, broken=True)
        if finished and errors > 0:
            print(f"{block}: PASS, a deliberately wrong result was caught")
        else:
            failed = True
            print(f"{log.read_text()}\n{block}: FAIL, a deliberately wrong result was not caught")
    sys.exit(failed)


if __name__ == "__main__":
    main()
