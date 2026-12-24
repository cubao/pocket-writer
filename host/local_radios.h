#pragma once

#include <KeyboardReports.h>

#include <string>

namespace writer::host {
// The desktop and device tests share these two stand-ins. No access to
// Bluetooth, physical media, or the computer's Wi-Fi configuration.
struct LocalRadios {
  uint32_t now = 0;
  bool desktop = false;
  bool wifi = false, bt = false;
  std::string peer;
  freeink::KeyboardReports reports;

  // Inject slow teardown and failed AP startup in transition tests.
  int delayedBleStops = 0, delayedWifiStops = 0;
  bool failWifiStart = false;
};
extern LocalRadios radios;

std::string randomToken();
}  // namespace writer::host
