.PHONY: test sanitize firmware
BUILD ?= build/host
PIO ?= $(if $(wildcard .venv/bin/pio),.venv/bin/pio,pio)

test:
	cmake -S . -B $(BUILD) $(CMAKE_ARGS)
	cmake --build $(BUILD) --parallel
	ctest --test-dir $(BUILD) --output-on-failure

sanitize:
	$(MAKE) test BUILD=build/sanitize CMAKE_ARGS=-DWRITER_SANITIZE=ON

firmware:
	$(PIO) run -e x4
