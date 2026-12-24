#pragma once

#include <BleKeyboardHost.h>

#include "workspace.h"

namespace writer {
// Translate only completed HID presses. Physical shortcuts stay reachable
// even when an alternative character layout is selected.
std::string editorKey(const Workspace& app, const freeink::KeyEvent& key);
}  // namespace writer
