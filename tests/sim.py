"""Builds a SystemVerilog module with Verilator and runs cocotb tests on it."""

import os
import sys
from pathlib import Path

from cocotb_tools.check_results import get_results
from cocotb_tools.runner import get_runner

ROOT = Path(__file__).resolve().parent.parent


def simulate(top, sources, test_file, parameters=None):
    """Simulate module `top` and run the cocotb tests in `test_file`.

    sources: files to compile, relative to the repo root, packages first.
    parameters: module parameters to override, such as {"WIDTH": 4}.
    """
    parameters = parameters or {}
    test_file = Path(test_file)
    waves = os.environ.get("WAVES", "") not in ("", "0")
    name = "-".join([top, *(f"{k}{v}" for k, v in parameters.items())])
    build_dir = ROOT / "build" / (name + ("-waves" if waves else ""))

    # The runner passes sys.path to the simulator, which must import test_file.
    if str(test_file.parent) not in sys.path:
        sys.path.insert(0, str(test_file.parent))

    runner = get_runner("verilator")
    runner.build(
        sources=[ROOT / source for source in sources],
        hdl_toplevel=top,
        parameters=parameters,
        build_args=["--trace-fst", "--trace-structs"] if waves else [],
        build_dir=build_dir,
        timescale=("1ns", "1ps"),
        waves=waves,
        always=True,
    )
    results = runner.test(
        hdl_toplevel=top,
        test_module=test_file.stem,
        test_dir=build_dir,
        build_dir=build_dir,
        waves=waves,
    )
    total, failed = get_results(results)
    assert total > 0, f"no cocotb tests ran from {test_file}"
    assert failed == 0, f"{failed} of {total} cocotb tests failed"
