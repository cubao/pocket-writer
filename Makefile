.PHONY: test sanitize firmware image-check card-test
BUILD ?= build/host
PYTHON ?= python3
PIO ?= $(if $(wildcard .venv/bin/pio),.venv/bin/pio,pio)

test:
	cmake -S . -B $(BUILD) $(CMAKE_ARGS)
	cmake --build $(BUILD) --parallel
	ctest --test-dir $(BUILD) --output-on-failure

sanitize:
	$(MAKE) test BUILD=build/sanitize CMAKE_ARGS=-DWRITER_SANITIZE=ON

firmware:
	$(PIO) run -e x4
	$(MAKE) image-check

image-check:
	$(PYTHON) scripts/check_firmware.py

card-test:
	cmake -S . -B build/card -DWRITER_CARD_TESTS=ON -DWRITER_SANITIZE=ON
	cmake --build build/card --parallel --target card_tests
	ctest --test-dir build/card -R '^card$$' --output-on-failure
