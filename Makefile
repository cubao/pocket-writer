.PHONY: test sanitize firmware image-check sd-image usb-check card-test simulator sim web-test mac mac-test mac-preview
BUILD ?= build/host
PYTHON ?= $(if $(wildcard .venv/bin/python),.venv/bin/python,python3)
PIO ?= $(if $(wildcard .venv/bin/pio),.venv/bin/pio,pio)
DRAFTS ?= build/sim/Writer
USB_WAIT ?= 0

test:
	cmake -S . -B $(BUILD) $(CMAKE_ARGS)
	cmake --build $(BUILD) --parallel
	ctest --test-dir $(BUILD) --output-on-failure

mac:
	$(MAKE) -C macos app

mac-test:
	$(MAKE) -C macos test

mac-preview:
	$(MAKE) -C macos preview

sanitize:
	$(MAKE) test BUILD=build/sanitize CMAKE_ARGS=-DWRITER_SANITIZE=ON

simulator:
	cmake -S . -B build/sim -DWRITER_SIMULATOR=ON
	cmake --build build/sim --parallel --target pocket-writer-sim simulator_tests
	ctest --test-dir build/sim -R '^simulator$$' --output-on-failure

sim: simulator
	build/sim/pocket-writer-sim --root "$(DRAFTS)"

web-test:
	cmake -S . -B $(BUILD)
	cmake --build $(BUILD) --parallel --target pocket-writer
	WRITER_EXE="$(abspath $(BUILD))/pocket-writer" $(PYTHON) tests/test_web.py

firmware:
	$(PIO) run -e x4
	$(MAKE) image-check

image-check:
	$(PYTHON) scripts/check_firmware.py

sd-image:
	$(PIO) run -e x4
	$(PYTHON) scripts/check_firmware.py --package

usb-check:
	$(PYTHON) scripts/check_usb.py --wait "$(USB_WAIT)"

card-test:
	cmake -S . -B build/card -DWRITER_CARD_TESTS=ON -DWRITER_SANITIZE=ON
	cmake --build build/card --parallel --target card_tests
	ctest --test-dir build/card -R '^card$$' --output-on-failure
