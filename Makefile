.PHONY: all lint test test-model asm demo clean

all: lint test

lint:
	./scripts/lint.sh

# Options: BLOCK=counter runs one testbench, SEED=2 changes the random inputs,
# WAVES=1 records waveforms.
SEED ?= 1
test: test-model tests/uvm/src/uvm_pkg.sv
	python scripts/sim.py $(BLOCK) --seed $(SEED) $(if $(filter 1,$(WAVES)),--waves)

# Downloads the UVM library the first time.
tests/uvm/src/uvm_pkg.sv:
	git submodule update --init tests/uvm

# Tests only the C++ model and the assembler. Takes a few seconds.
test-model: build/model_test
	build/model_test
	verilator --binary -j 0 --Mdir build/dpi_test -o sim model/model_pkg.sv model/dpi_test.sv \
	  model/shader.cpp model/gpu.cpp model/dpi.cpp > build/dpi_test.log || (cat build/dpi_test.log; false)
	build/dpi_test/sim

# Turns the programs in shaders/ into build/<name>.hex.
asm: $(patsubst shaders/%.asm,build/%.hex,$(wildcard shaders/*.asm))
build/%.hex: shaders/%.asm build/gpu
	build/gpu asm $< $@

# Draws a picture with the model.
demo: build/gpu
	build/gpu demo build/demo.bmp

MODEL = model/shader.cpp model/assembler.cpp model/gpu.cpp
build/gpu: model/main.cpp $(MODEL) model/shader.h model/gpu.h
build/model_test: model/test.cpp $(MODEL) model/shader.h model/gpu.h
build/gpu build/model_test:
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -o $@ $(filter %.cpp,$^)

clean:
	rm -rf build
