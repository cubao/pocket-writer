#pragma once

class InputManager;

namespace writer {
enum class Recovery { NotRequested, Unavailable, Selected };

// Only during boot, after the power latch and before display, SD or radios.
Recovery selectRecovery(InputManager& buttons);

// While a new build is being tried, a reset should boot the verified reader.
// Keep the application partitions intact and change only IDF's boot selection.
enum class Trial { Normal, Armed, Unavailable };
Trial armFirstBoot(bool alreadyAccepted);
bool keepWriter();

enum class Choice { Wait, Keep, Return };
class TrialButtons {
 public:
  Choice poll(InputManager& buttons);

 private:
  bool released_ = false;
};
}  // namespace writer
