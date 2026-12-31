.PHONY: all lint test clean

all: lint test

lint:
	./scripts/lint.sh

# Options: BLOCK=counter runs one testbench, SEED=2 changes the random inputs,
# WAVES=1 records waveforms.
SEED ?= 1
test: tests/uvm/src/uvm_pkg.sv
	python scripts/sim.py $(BLOCK) --seed $(SEED) $(if $(filter 1,$(WAVES)),--waves)

# Downloads the UVM library the first time.
tests/uvm/src/uvm_pkg.sv:
	git submodule update --init tests/uvm

clean:
	rm -rf build
