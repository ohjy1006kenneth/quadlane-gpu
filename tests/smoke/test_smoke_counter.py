from pathlib import Path

import pytest
from sim import simulate

HERE = Path(__file__).parent


@pytest.mark.parametrize("width", [4, 8])
def test_smoke_counter(width):
    simulate(
        top="smoke_counter",
        sources=["tests/smoke/smoke_counter.sv"],
        test_file=HERE / "cocotb_smoke_counter.py",
        parameters={"WIDTH": width},
    )
