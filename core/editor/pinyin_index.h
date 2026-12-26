// GPL-3.0. Shared read-only index for the firmware and host corpus evaluator.
#pragma once

#include <cstdint>
#include <iterator>

namespace naive_pinyin::flash {
struct Reading {
  uint16_t base, count;
};
struct Scheme {
  const char* name;
  uint16_t ids[26 * 27];
};
#include "../../assets/pinyin.inc"
}  // namespace naive_pinyin::flash
