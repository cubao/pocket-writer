SHELL := /bin/bash
OUT := ../build/mac
SWIFTC := xcrun swiftc
ARCH := $(shell uname -m)
FLAGS := -swift-version 5 -target $(ARCH)-apple-macosx13.0 -warnings-as-errors
CORE := Sources/Keyboard.swift $(OUT)/Layout.swift
PYTHON ?= $(if $(wildcard ../.venv/bin/python),../.venv/bin/python,python3)

.PHONY: test
$(OUT):
	mkdir -p $@

$(OUT)/Layout.swift: Tools/layout.py ../assets/layouts.inc | $(OUT)
	$(PYTHON) $< > "$@.tmp" && mv "$@.tmp" "$@"

$(OUT)/keyboard_tests: $(CORE) Tests/KeyboardTests.swift
	$(SWIFTC) $(FLAGS) -parse-as-library $^ -o $@

test: $(OUT)/keyboard_tests
	cmake -S .. -B ../build/host
	cmake --build ../build/host --parallel --target host_files
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I../core -I../core/editor -I../lib/BleKeyboardHost/include \
	    -I../host -I../tests Tests/Receiver.cpp ../build/host/libhost_files.a ../build/host/libwriter.a -o $(OUT)/receiver_tests
	$(OUT)/keyboard_tests $(OUT)
	$(OUT)/receiver_tests $(OUT)/physical.hid $(OUT)/local.hid
