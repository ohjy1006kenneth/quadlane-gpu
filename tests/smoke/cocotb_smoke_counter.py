import cocotb
from cocotb.clock import Clock
from cocotb.triggers import FallingEdge


async def reset(dut):
    """Start a 100 MHz clock and hold reset for two cycles.

    Inputs change on the falling edge, away from the rising edge the
    hardware uses, so there is no doubt about which cycle sees them.
    """
    Clock(dut.clk, 10, unit="ns").start()
    dut.enable.value = 0
    dut.rst_n.value = 0
    for _ in range(2):
        await FallingEdge(dut.clk)
    dut.rst_n.value = 1


@cocotb.test()
async def counts_only_when_enabled(dut):
    await reset(dut)
    assert dut.count.value == 0

    dut.enable.value = 1
    for _ in range(5):
        await FallingEdge(dut.clk)
    assert dut.count.value == 5

    dut.enable.value = 0
    for _ in range(3):
        await FallingEdge(dut.clk)
    assert dut.count.value == 5


@cocotb.test()
async def wraps_to_zero(dut):
    await reset(dut)
    dut.enable.value = 1
    for _ in range(2 ** len(dut.count)):
        await FallingEdge(dut.clk)
    assert dut.count.value == 0
