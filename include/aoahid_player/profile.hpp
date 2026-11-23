// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace aoap {

// The profile families this player drives. The CSV prefixes in README.md map
// one-to-one onto touch/mouse/key/gamepad/pen/digitizer. Each can also report
// a battery level (BatterySetup). libaoahid's raw profile stays out of scope.
enum class Profile : size_t { touch = 0, mouse, key, gamepad, pen, digitizer, toggle, count };

constexpr size_t profile_count = static_cast<size_t>(Profile::count);
constexpr uint32_t profile_bit(Profile profile) noexcept {
    return uint32_t{1} << static_cast<size_t>(profile);
}
const char* profile_name(Profile profile) noexcept;  // "touch", "key", ... (CLI flags)
const char* profile_title(Profile profile) noexcept; // "Touchscreen", "Keyboard", ...

// "touchscreen, keyboard and pen" for the profiles set in `mask`.
std::string describe_profiles(uint32_t mask);

} // namespace aoap
