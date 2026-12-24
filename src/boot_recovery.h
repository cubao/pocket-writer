#pragma once

class InputManager;

namespace writer {
enum class Recovery { NotRequested, Unavailable, Selected };

// Only during boot, after the power latch and before display, SD or radios.
Recovery selectRecovery(InputManager& buttons);
}  // namespace writer
