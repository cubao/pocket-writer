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

$(OUT)/profile_tests: $(CORE) Sources/HIDProfile.swift Tests/ProfileTests.swift
	$(SWIFTC) $(FLAGS) -parse-as-library $^ -o $@

.PHONY: profile-test
profile-test: $(OUT)/profile_tests
	$<

test: profile-test

APP := $(OUT)/Pocket Keys.app
SOURCES := $(wildcard Sources/*.swift) $(OUT)/Layout.swift

$(OUT)/PocketKeys: $(SOURCES)
	$(SWIFTC) $(FLAGS) -parse-as-library -O -framework AppKit -framework CoreBluetooth $^ -o "$@"

$(OUT)/PocketKeys.icns: Tools/Icon.swift | $(OUT)
	xcrun swift $< $(OUT)/PocketKeys.iconset
	iconutil -c icns $(OUT)/PocketKeys.iconset -o "$@"

.PHONY: app preview
app: $(OUT)/PocketKeys $(OUT)/PocketKeys.icns Info.plist
	plutil -lint Info.plist
	mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources"
	cp Info.plist "$(APP)/Contents/Info.plist"
	cp $(OUT)/PocketKeys "$(APP)/Contents/MacOS/PocketKeys"
	cp $(OUT)/PocketKeys.icns "$(APP)/Contents/Resources/"
	codesign --force --sign - --timestamp=none "$(APP)"
	codesign --verify --strict "$(APP)"

preview: $(OUT)/PocketKeys
	$(OUT)/PocketKeys --snapshot $(OUT)

$(OUT)/input_tests: $(filter-out Sources/Main.swift Sources/Window.swift,$(SOURCES)) Tests/InputTests.swift
	$(SWIFTC) $(FLAGS) -parse-as-library $^ -o $@

.PHONY: input-test
input-test: $(OUT)/input_tests
	$<

test: input-test
