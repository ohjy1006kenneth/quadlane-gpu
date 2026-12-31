.PHONY: all lint test clean

all: lint test

lint:
	./scripts/lint.sh

# WAVES=1 records waveforms
test:
	WAVES=$(WAVES) python -m pytest

clean:
	rm -rf build
