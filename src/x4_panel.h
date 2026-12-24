#pragma once

#include "screen.h"

namespace writer::panel {
bool begin();
bool busy();
void finish();
Screen acquire();
void present(bool clean = false);
void sleep();
}  // namespace writer::panel
