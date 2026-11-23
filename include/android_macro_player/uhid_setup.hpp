// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "profile.hpp"

// Everything libadbhid lets a caller choose about the uhid devices it makes on
// the phone, per connected device. The settings reach only a device connected
// through libadbhid (Link::adb): libaoahid registers a HID by its descriptor
// alone, so Android names and numbers it itself and there is nothing to set.
//
// Nothing here is guessed from the profile settings: a field holds exactly what
// the user typed or the default below, and libadbhid checks it again.

namespace aoap {

// What a control rule matches and does; the numbers are libadbhid's
// (adbhid_control_direction, adbhid_control_action, adbhid_control_late_action).
namespace uhid_rule {
inline constexpr uint32_t get_report = 1U;
inline constexpr uint32_t set_report = 2U;
inline constexpr uint32_t answer = 1U;  // GET_REPORT: reply with `bytes`
inline constexpr uint32_t accept = 2U;  // SET_REPORT: reply with success, pass the data on
inline constexpr uint32_t ask = 3U;     // hold the request for the program
inline constexpr uint32_t stall = 4U;   // reply with an error
inline constexpr uint32_t late_stall = 1U;
inline constexpr uint32_t late_drop = 2U;
inline constexpr uint32_t report_feature = 0U; // enum uhid_report_type
inline constexpr uint32_t report_output = 1U;
inline constexpr uint32_t report_input = 2U;
inline constexpr uint32_t max_ask_timeout_ms = 5000U;
inline constexpr size_t max_rules = 16U;
inline constexpr size_t max_answer_bytes = 4096U;
} // namespace uhid_rule

// What the uhid device calls itself (struct uhid_create2_req). The Linux bus
// type decides whether Android treats the device as external: BUS_USB (3) and
// BUS_BLUETOOTH (5) are external, any other bus is built in.
struct UhidIdentity {
    std::string name; // required, at most 127 bytes
    std::string phys; // at most 63 bytes, may be empty
    std::string uniq; // at most 63 bytes, may be empty
    uint32_t bus{3};  // 1 to 65535
    uint32_t vendor{0};
    uint32_t product{0};
    uint32_t version{0};
    uint32_t country{0};

    bool operator==(const UhidIdentity&) const = default;
};

// One control rule (adbhid_control_rule): how the phone's GET_REPORT and
// SET_REPORT requests on this HID are answered. Rules are tried in order and
// the first match decides; a request no rule matches is refused.
struct UhidRule {
    uint32_t direction{uhid_rule::get_report};
    bool match_report_type{};
    uint32_t report_type{uhid_rule::report_feature};
    bool match_report_id{};
    uint32_t report_id{};
    uint32_t action{uhid_rule::stall};
    uint32_t timeout_ms{};  // ASK only
    uint32_t when_late{};   // ASK only
    std::vector<uint8_t> bytes; // ANSWER only

    bool operator==(const UhidRule&) const = default;
};

// One HID of the device: each profile is a registration of its own, so each has
// its own identity and rules.
struct UhidProfile {
    UhidIdentity identity;
    std::vector<UhidRule> rules;

    bool operator==(const UhidProfile&) const = default;
};

// What a Device is opened with (adbhid_device_options). These are read once, at
// connect; changing them later takes effect at the next connect.
struct UhidDevice {
    // Where the agent is put on the phone: a directory the shell user can write
    // and run from.
    std::string agent_directory{"/data/local/tmp"};
    uint32_t connect_timeout_ms{};
    uint32_t maximum_report_bytes{}; // at most 4096
    bool validate_reports{};
    // The limits of the phone's Linux HID parser (adbhid_linux_hid_policy); the
    // values of libadbhid's docs/LIMITS.md for the kernel it lists.
    uint32_t descriptor_bytes{};
    uint32_t fields_per_report{};
    uint32_t global_stack_depth{};
    uint32_t report_size_bits{};
    uint64_t usages{};
    uint64_t report_data_bits{};

    UhidDevice(); // fills the numbers from libadbhid's own initializer
    bool operator==(const UhidDevice&) const = default;
};

struct UhidSetup {
    UhidDevice device;
    std::array<UhidProfile, profile_count> profiles;

    UhidSetup(); // names each HID "android-macro-player <profile>"
    bool operator==(const UhidSetup&) const = default;
};

// Why `profile`'s identity and rules cannot be sent to libadbhid, or empty.
std::string uhid_profile_problem(const UhidProfile& profile);
// Why the device-level settings cannot be used, or empty.
std::string uhid_device_problem(const UhidDevice& device);
// The first problem found in `setup`, naming the profile, or empty.
std::string uhid_problem(const UhidSetup& setup);

} // namespace aoap
