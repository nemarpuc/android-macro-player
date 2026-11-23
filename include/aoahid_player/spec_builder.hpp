// SPDX-License-Identifier: MIT
#pragma once

#include <aoahid.h>

#include <array>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api.hpp"
#include "context.hpp"
#include "key_names.hpp"
#include "profile.hpp"
#include "raw_touch.hpp"
#include "uhid_setup.hpp"

// Turns the chosen profile settings into the immutable aoahid_spec objects a
// connection uses. A Spec is built for one Node when it is opened and released
// right after; nothing here runs inside the playback loop.

namespace aoap {

// A battery level one HID reports as a second report of its own. Linux shows
// a battery only on a device that also has input, so it belongs to a HID.
// `level` is what is sent; changing only it never re-registers the HID.
struct BatterySetup {
    bool enabled{};
    int32_t minimum{1};
    int32_t maximum{100};
    int32_t level{100};

    bool operator==(const BatterySetup&) const = default;
};

struct TouchSetup {
    bool enabled{};
    int32_t width{};
    int32_t height{};
    uint32_t max_contacts{};
    BatterySetup battery;
    // Contact size (HID Width and Height, Linux ABS_MT_TOUCH_MAJOR / MINOR):
    // the largest value, or 0 to leave both out of the descriptor. A touch
    // sends contact_size in both (it must not exceed the maximum).
    uint32_t contact_size_maximum{};
    uint32_t contact_size{};
    // Raw touchscreen: this player writes the report descriptor (raw_touch.hpp)
    // instead of using the library's touchscreen profile, and adds the
    // usages below, one bit each, to it. contact_size_maximum above is then
    // the Width / Height range.
    bool raw{};
    bool raw_extras_report{true}; // the usages in a report of their own (RawTouchLayout)
    std::vector<RawUsage> raw_usages;
    std::string raw_error; // why the usages could not be read; empty when they could

    bool operator==(const TouchSetup&) const = default;
};

struct MouseSetup {
    bool enabled{};
    uint32_t buttons{};
    BatterySetup battery;

    bool operator==(const MouseSetup&) const = default;
};

struct KeySetup {
    bool enabled{};
    uint16_t usage_minimum{0x04};
    uint16_t usage_maximum{0x65};
    BatterySetup battery;

    bool operator==(const KeySetup&) const = default;
};

struct GamepadSetup {
    bool enabled{};
    uint32_t buttons{};
    uint32_t axis_bits{};
    aoahid_dpad_representation dpad{AOAHID_DPAD_NONE};
    std::vector<aoahid_axis_role> axes;
    BatterySetup battery;

    bool operator==(const GamepadSetup&) const = default;
};

struct PenSetup {
    bool enabled{};
    int32_t width{};
    int32_t height{};
    int32_t pressure_maximum{4095};
    BatterySetup battery;

    bool operator==(const PenSetup&) const = default;
};

// The same stylus report shape as the pen, under the Digitizer Application
// Collection instead of Pen.
struct DigitizerSetup {
    bool enabled{};
    int32_t width{};
    int32_t height{};
    int32_t pressure_maximum{4095};
    BatterySetup battery;

    bool operator==(const DigitizerSetup&) const = default;
};

struct ToggleSetup {
    bool enabled{};
    BatterySetup battery;

    bool operator==(const ToggleSetup&) const = default;
};

struct ProfileSetup {
    TouchSetup touch;
    MouseSetup mouse;
    KeySetup key;
    GamepadSetup gamepad;
    PenSetup pen;
    DigitizerSetup digitizer;
    ToggleSetup toggle;
    // What libadbhid may choose about the uhid devices; used only by a device
    // connected through libadbhid (see uhid_setup.hpp).
    UhidSetup uhid;

    bool operator==(const ProfileSetup&) const = default;
};

namespace spec_detail {

// Smallest width that represents 0..maximum, or a signed -maximum..maximum.
inline uint32_t unsigned_bits(const int64_t maximum) noexcept {
    uint32_t bits = 1;
    while (bits < 32 && (int64_t{1} << bits) - 1 < maximum)
        ++bits;
    return bits;
}

template <class Api>
inline typename Api::integer_field field(const int32_t minimum, const int32_t maximum,
                                         const uint32_t bits) noexcept {
    typename Api::integer_field value{};
    value.logical_minimum = minimum;
    value.logical_maximum = maximum;
    value.bit_width = bits;
    return value;
}

struct AxisIdentity {
    std::string_view name;
    aoahid_axis_role role;
    uint16_t usage_page;
    uint16_t usage;
    const char* linux_code;
    const char* android_axis;
};

// Usage Page/Usage are the audited HUT 1.7 identities libaoahid re-checks. The
// Linux codes follow hidinput_configure_usage's Generic Desktop `usage & 0xf`
// and Simulation Controls mappings; the Android names are their MotionEvent
// counterparts. libaoahid stores both as required target evidence.
inline constexpr std::array<AxisIdentity, 14> axis_table{{
    {"x", AOAHID_AXIS_X, 0x01, 0x30, "ABS_X", "AXIS_X"},
    {"y", AOAHID_AXIS_Y, 0x01, 0x31, "ABS_Y", "AXIS_Y"},
    {"z", AOAHID_AXIS_Z, 0x01, 0x32, "ABS_Z", "AXIS_Z"},
    {"rx", AOAHID_AXIS_RX, 0x01, 0x33, "ABS_RX", "AXIS_RX"},
    {"ry", AOAHID_AXIS_RY, 0x01, 0x34, "ABS_RY", "AXIS_RY"},
    {"rz", AOAHID_AXIS_RZ, 0x01, 0x35, "ABS_RZ", "AXIS_RZ"},
    {"slider", AOAHID_AXIS_SLIDER, 0x01, 0x36, "ABS_THROTTLE", "AXIS_THROTTLE"},
    {"dial", AOAHID_AXIS_DIAL, 0x01, 0x37, "ABS_RUDDER", "AXIS_RUDDER"},
    {"wheel", AOAHID_AXIS_WHEEL, 0x01, 0x38, "ABS_WHEEL", "AXIS_WHEEL"},
    {"rudder", AOAHID_AXIS_SIMULATION_RUDDER, 0x02, 0xBA, "ABS_RUDDER", "AXIS_RUDDER"},
    {"throttle", AOAHID_AXIS_SIMULATION_THROTTLE, 0x02, 0xBB, "ABS_THROTTLE", "AXIS_THROTTLE"},
    {"accelerator", AOAHID_AXIS_SIMULATION_ACCELERATOR, 0x02, 0xC4, "ABS_GAS", "AXIS_GAS"},
    {"brake", AOAHID_AXIS_SIMULATION_BRAKE, 0x02, 0xC5, "ABS_BRAKE", "AXIS_BRAKE"},
    {"steering", AOAHID_AXIS_SIMULATION_STEERING, 0x02, 0xC8, "ABS_WHEEL", "AXIS_WHEEL"},
}};

inline const AxisIdentity* find_axis(const std::string_view name) noexcept {
    for (const AxisIdentity& entry : axis_table) {
        if (entry.name == name)
            return &entry;
    }
    return nullptr;
}

inline const AxisIdentity* find_axis(const aoahid_axis_role role) noexcept {
    for (const AxisIdentity& entry : axis_table) {
        if (entry.role == role)
            return &entry;
    }
    return nullptr;
}

// Accelerator/Brake/Throttle need 0..max with neutral 0; Steering/Rudder need
// a signed interval around zero. Every other role keeps the signed stick range.
inline bool axis_is_unipolar(const aoahid_axis_role role) noexcept {
    return role == AOAHID_AXIS_SIMULATION_ACCELERATOR || role == AOAHID_AXIS_SIMULATION_BRAKE ||
           role == AOAHID_AXIS_SIMULATION_THROTTLE;
}

inline RawTouchLayout raw_layout(const TouchSetup& setup) {
    RawTouchLayout layout;
    layout.contacts = setup.max_contacts;
    layout.x_maximum = setup.width - 1;
    layout.y_maximum = setup.height - 1;
    layout.size_maximum = setup.contact_size_maximum;
    layout.extras = setup.raw_usages;
    layout.extras_report = setup.raw_extras_report;
    return layout;
}

} // namespace spec_detail

inline bool profile_enabled(const ProfileSetup& setup, const Profile profile) noexcept {
    switch (profile) {
    case Profile::touch:
        return setup.touch.enabled;
    case Profile::mouse:
        return setup.mouse.enabled;
    case Profile::key:
        return setup.key.enabled;
    case Profile::gamepad:
        return setup.gamepad.enabled;
    case Profile::pen:
        return setup.pen.enabled;
    case Profile::digitizer:
        return setup.digitizer.enabled;
    case Profile::toggle:
        return setup.toggle.enabled;
    default:
        return false;
    }
}

inline void set_profile_enabled(ProfileSetup& setup, const Profile profile,
                                const bool enabled) noexcept {
    switch (profile) {
    case Profile::touch:
        setup.touch.enabled = enabled;
        break;
    case Profile::mouse:
        setup.mouse.enabled = enabled;
        break;
    case Profile::key:
        setup.key.enabled = enabled;
        break;
    case Profile::gamepad:
        setup.gamepad.enabled = enabled;
        break;
    case Profile::pen:
        setup.pen.enabled = enabled;
        break;
    case Profile::digitizer:
        setup.digitizer.enabled = enabled;
        break;
    case Profile::toggle:
        setup.toggle.enabled = enabled;
        break;
    default:
        break;
    }
}

// Whether one profile is set up the same way in both, its switch included.
inline bool same_profile(const ProfileSetup& a, const ProfileSetup& b,
                         const Profile profile) noexcept {
    // A changed identity or rule re-registers the HID, like any other setting.
    if (!(a.uhid.profiles[static_cast<size_t>(profile)] ==
          b.uhid.profiles[static_cast<size_t>(profile)]))
        return false;
    switch (profile) {
    case Profile::touch:
        return a.touch == b.touch;
    case Profile::mouse:
        return a.mouse == b.mouse;
    case Profile::key:
        return a.key == b.key;
    case Profile::gamepad:
        return a.gamepad == b.gamepad;
    case Profile::pen:
        return a.pen == b.pen;
    case Profile::digitizer:
        return a.digitizer == b.digitizer;
    case Profile::toggle:
        return a.toggle == b.toggle;
    default:
        return true;
    }
}

// The battery of one profile. `profile` must be a real profile.
inline BatterySetup& battery_of(ProfileSetup& setup, const Profile profile) noexcept {
    switch (profile) {
    case Profile::touch:
        return setup.touch.battery;
    case Profile::mouse:
        return setup.mouse.battery;
    case Profile::key:
        return setup.key.battery;
    case Profile::gamepad:
        return setup.gamepad.battery;
    case Profile::pen:
        return setup.pen.battery;
    case Profile::digitizer:
        return setup.digitizer.battery;
    default:
        return setup.toggle.battery;
    }
}
inline const BatterySetup& battery_of(const ProfileSetup& setup, const Profile profile) noexcept {
    return battery_of(const_cast<ProfileSetup&>(setup), profile);
}

// Whether one profile would register the same HID in both: same_profile()
// without the battery level, and without the battery's numbers while it is
// off in both.
inline bool same_node(ProfileSetup a, const ProfileSetup& b, const Profile profile) noexcept {
    BatterySetup& mine = battery_of(a, profile);
    const BatterySetup& theirs = battery_of(b, profile);
    if (!mine.enabled && !theirs.enabled)
        mine = theirs;
    else
        mine.level = theirs.level;
    return same_profile(a, b, profile);
}

inline uint32_t enabled_profiles(const ProfileSetup& setup) noexcept {
    uint32_t mask = 0;
    for (size_t index = 0; index < profile_count; ++index) {
        const Profile profile = static_cast<Profile>(index);
        if (profile_enabled(setup, profile))
            mask |= profile_bit(profile);
    }
    return mask;
}

// The CSV pen and digitizer rows have no resolution column, so they share the
// touch surface when one is set and otherwise use a unitless 0..32767 square
// the target maps onto its own screen.
inline void resolve_pen_surface(ProfileSetup& setup) noexcept {
    const bool touch = setup.touch.enabled && setup.touch.width > 0 && setup.touch.height > 0;
    setup.pen.width = touch ? setup.touch.width : 32768;
    setup.pen.height = touch ? setup.touch.height : 32768;
    setup.digitizer.width = setup.pen.width;
    setup.digitizer.height = setup.pen.height;
}

// Checks one profile's settings, whether or not it is switched on. Returns
// false with a message a user can act on; libaoahid still performs its own
// full checks.
inline bool validate_battery(const BatterySetup& battery, std::string& error) {
    if (!battery.enabled)
        return true;
    if (battery.minimum < 0 || battery.maximum <= battery.minimum || battery.maximum > 65535) {
        error = "The battery range must be 0-65535 with the maximum above the minimum.";
        return false;
    }
    if (battery.level < battery.minimum || battery.level > battery.maximum) {
        error = "The battery level must be inside its range.";
        return false;
    }
    return true;
}

inline bool validate_profile_fields(const ProfileSetup& setup, const Profile profile,
                                    std::string& error) {
    // The int32_t width/height already tops out at INT32_MAX (2147483647), not
    // 2^32: a HID Logical Maximum item is always signed (HID 1.11 6.2.2.7),
    // matching both aoahid_integer_field.logical_maximum (int32_t) and the
    // Linux kernel's struct input_absinfo.maximum (__s32) that the eventual
    // ABS_MT_POSITION_X/Y range lands in.
    const auto size_ok = [](const int32_t value) { return value > 0; };
    switch (profile) {
    case Profile::touch:
        if (!size_ok(setup.touch.width) || !size_ok(setup.touch.height)) {
            error = "Set the touchscreen resolution (width and height, 1-2147483647).";
            return false;
        }
        if (setup.touch.max_contacts < 1 || setup.touch.max_contacts > 16) {
            error = "Touchscreen contacts must be between 1 and 16.";
            return false;
        }
        if (setup.touch.raw) {
            if (!setup.touch.raw_error.empty()) {
                error = "The raw touchscreen's extra usages: " + setup.touch.raw_error;
                return false;
            }
            const std::string problem = raw_touch_problem(spec_detail::raw_layout(setup.touch));
            if (!problem.empty()) {
                error = "The raw touchscreen: " + problem;
                return false;
            }
        }
        return true;
    case Profile::mouse:
        if (setup.mouse.buttons < 1 || setup.mouse.buttons > 65535) {
            error = "Mouse buttons must be between 1 and 65535.";
            return false;
        }
        return true;
    case Profile::key:
        if (setup.key.usage_minimum < 0x04 ||
            setup.key.usage_maximum < setup.key.usage_minimum ||
            setup.key.usage_maximum >= 0xE0) {
            error = "The keyboard usage range must be ordered, start at 0x04 or above and end "
                    "below 0xE0 (0xE0-0xE7 are the modifier keys).";
            return false;
        }
        return true;
    case Profile::gamepad: {
        const GamepadSetup& pad = setup.gamepad;
        if (pad.buttons < 1 || pad.buttons > 65535) {
            error = "Gamepad buttons must be between 1 and 65535.";
            return false;
        }
        if (pad.axis_bits < 2 || pad.axis_bits > 32) {
            error = "Gamepad axis resolution must be between 2 and 32 bits.";
            return false;
        }
        bool has_x = false;
        bool has_y = false;
        for (size_t index = 0; index < pad.axes.size(); ++index) {
            has_x = has_x || pad.axes[index] == AOAHID_AXIS_X;
            has_y = has_y || pad.axes[index] == AOAHID_AXIS_Y;
            for (size_t other = 0; other < index; ++other) {
                if (pad.axes[other] == pad.axes[index]) {
                    error = "Each gamepad axis can only be listed once.";
                    return false;
                }
            }
        }
        if (!has_x || !has_y) {
            error = "The gamepad needs at least the X and Y axes.";
            return false;
        }
        return true;
    }
    case Profile::pen:
        if (!size_ok(setup.pen.width) || !size_ok(setup.pen.height)) {
            error = "The pen surface size is not set.";
            return false;
        }
        return true;
    case Profile::digitizer:
        if (!size_ok(setup.digitizer.width) || !size_ok(setup.digitizer.height)) {
            error = "The digitizer surface size is not set.";
            return false;
        }
        return true;
    default:
        return true;
    }
}

// Checks one profile's settings, its battery included, whether or not it is
// switched on.
inline bool validate_profile(const ProfileSetup& setup, const Profile profile,
                             std::string& error) {
    return validate_profile_fields(setup, profile, error) &&
           validate_battery(battery_of(setup, profile), error);
}

// Checks every enabled profile before any USB work. A setup with no profile
// is valid: the device is connected and receives nothing.
inline bool validate_setup(const ProfileSetup& setup, std::string& error) {
    for (size_t index = 0; index < profile_count; ++index) {
        const Profile profile = static_cast<Profile>(index);
        if (profile_enabled(setup, profile) && !validate_profile(setup, profile, error))
            return false;
    }
    return true;
}

namespace spec_detail {

// Adds the battery report. Both reports then need a Report ID: 1 for the
// HID's own report, 2 for the battery.
template <class Api, typename Options>
void apply_battery(Options& options, const BatterySetup& battery) noexcept {
    if (!battery.enabled)
        return;
    options.report_id = {1U, 1U, {0U, 0U, 0U}};
    options.enable_battery = 1U;
    options.battery.report_id = {1U, 2U, {0U, 0U, 0U}};
    options.battery.strength =
        field<Api>(battery.minimum, battery.maximum, unsigned_bits(battery.maximum));
}

template <class Api>
inline aoahid_result create_raw_touch(const TouchSetup& setup, typename Api::spec** spec) {
    const RawTouchLayout layout = raw_layout(setup);
    if (!raw_touch_problem(layout).empty())
        return static_cast<aoahid_result>(Api::err_param);
    const std::vector<uint8_t> descriptor = raw_touch_descriptor(layout);
    // Every Input report of the descriptor is listed, the extras one too,
    // though only the touch report is ever sent.
    typename Api::raw_report reports[2]{};
    reports[0].report_id.enabled = 1U;
    reports[0].report_id.value = raw_touch_report_id;
    reports[0].wire_length = static_cast<uint32_t>(raw_touch_report_size(layout));
    size_t report_count = 1U;
    if (const size_t extras = raw_touch_extras_report_size(layout); extras > 0U) {
        reports[1].report_id.enabled = 1U;
        reports[1].report_id.value = raw_touch_extras_report_id;
        reports[1].wire_length = static_cast<uint32_t>(extras);
        report_count = 2U;
    }
    typename Api::raw_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.descriptor = descriptor.data();
    options.descriptor_length = descriptor.size();
    options.reports = reports;
    options.report_count = report_count;
    // The library asks for this acknowledgement of every descriptor it did not
    // write itself: nothing promises the phone's drivers accept it.
    options.acknowledges_no_android_support = 1U;
    return static_cast<aoahid_result>(Api::spec_create_raw(&options, spec));
}

template <class Api>
inline aoahid_result create_touch(const TouchSetup& setup, typename Api::spec** spec) {
    if (setup.raw)
        return create_raw_touch<Api>(setup, spec);
    typename Api::touchscreen_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.maximum_contacts = setup.max_contacts;
    // One report carries every declared slot, so a frame is never split
    // across control transfers.
    options.contacts_per_report = setup.max_contacts;
    // Four bits cover the 0..15 Contact Identifier space that
    // maximum_contacts is itself capped at.
    options.contact_id = field<Api>(0, 15, 4);
    options.x = field<Api>(0, setup.width - 1, unsigned_bits(setup.width - 1));
    options.y = field<Api>(0, setup.height - 1, unsigned_bits(setup.height - 1));
    options.contact_count = field<Api>(0, static_cast<int32_t>(setup.max_contacts),
                                  unsigned_bits(static_cast<int64_t>(setup.max_contacts)));
    // The CSV touch row carries no pressure or scan time, so those optional
    // fields stay out of the descriptor. Contact size is declared only when
    // the setup asks for it (a phone's own panel reports it).
    if (setup.contact_size_maximum > 0) {
        const auto maximum = static_cast<int32_t>(setup.contact_size_maximum);
        options.enable_width = 1U;
        options.width = field<Api>(0, maximum, unsigned_bits(maximum));
        options.enable_height = 1U;
        options.height = field<Api>(0, maximum, unsigned_bits(maximum));
    }
    apply_battery<Api>(options, setup.battery);
    return static_cast<aoahid_result>(Api::spec_create_touchscreen(&options, spec));
}

template <class Api>
inline aoahid_result create_mouse(const MouseSetup& setup, typename Api::spec** spec) {
    typename Api::mouse_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.button_count = setup.buttons;
    // Relative deltas; libaoahid keeps a 64-bit pending total and emits
    // in-range fragments, so this range bounds one report, not one script
    // row. The wheel serves live control; AC Pan stays undeclared.
    options.x = field<Api>(-32767, 32767, 16);
    options.y = field<Api>(-32767, 32767, 16);
    options.enable_wheel = 1U;
    options.wheel = field<Api>(-127, 127, 8);
    apply_battery<Api>(options, setup.battery);
    return static_cast<aoahid_result>(Api::spec_create_mouse(&options, spec));
}

template <class Api>
inline aoahid_result create_key(const KeySetup& setup, typename Api::spec** spec) {
    typename Api::keyboard_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    // The keyboard profile is full NKRO: every usage is a one-bit Variable
    // field, so there is no Array slot count or ErrorRollOver encoding to
    // configure.
    options.usage_minimum = setup.usage_minimum;
    options.usage_maximum = setup.usage_maximum;
    apply_battery<Api>(options, setup.battery);
    return static_cast<aoahid_result>(Api::spec_create_keyboard(&options, spec));
}

template <class Api>
inline aoahid_result create_gamepad(const GamepadSetup& setup, typename Api::spec** spec) {
    const uint32_t bits = setup.axis_bits;
    const int32_t signed_extent = static_cast<int32_t>((int64_t{1} << (bits - 1)) - 1);
    // A 32-bit unipolar axis would need 2^32-1, which no longer fits the
    // signed logical maximum, so it saturates at INT32_MAX.
    const int64_t unsigned_span = (int64_t{1} << bits) - 1;
    const int32_t unsigned_extent = static_cast<int32_t>(
        unsigned_span > int64_t{INT32_MAX} ? int64_t{INT32_MAX} : unsigned_span);

    std::vector<typename Api::gamepad_axis_option> axes;
    axes.reserve(setup.axes.size());
    for (const aoahid_axis_role role : setup.axes) {
        const AxisIdentity* identity = find_axis(role);
        if (identity == nullptr)
            return AOAHID_ERR_PARAM;
        typename Api::gamepad_axis_option axis{};
        axis.role = identity->role;
        axis.usage_page = identity->usage_page;
        axis.usage = identity->usage;
        axis.value = axis_is_unipolar(role) ? field<Api>(0, unsigned_extent, bits)
                                            : field<Api>(-signed_extent, signed_extent, bits);
        axis.neutral_value = 0;
        axis.expected_linux_code = identity->linux_code;
        axis.expected_android_axis = identity->android_axis;
        axes.push_back(axis);
    }

    typename Api::gamepad_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    // aoahid_spec_create_gamepad always emits the Generic Desktop / Game Pad
    // Application Collection; there is no Joystick form to select.
    options.axes = axes.data();
    options.axis_count = axes.size();
    options.button_count = setup.buttons;
    options.button_usage_minimum = 1U;
    options.dpad_representation = setup.dpad;
    if (setup.dpad == AOAHID_DPAD_HAT) {
        // The Android portable-candidate Hat is fixed at logical 0..7 in
        // four bits, leaving 15 as the Null State encoding.
        options.hat_logical_minimum = 0;
        options.hat_logical_maximum = 7;
        options.hat_bit_width = 4U;
    }
    apply_battery<Api>(options, setup.battery);
    return static_cast<aoahid_result>(Api::spec_create_gamepad(&options, spec));
}

template <class Api>
inline aoahid_result create_pen(const PenSetup& setup, typename Api::spec** spec) {
    typename Api::pen_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.x = field<Api>(0, setup.width - 1, unsigned_bits(setup.width - 1));
    options.y = field<Api>(0, setup.height - 1, unsigned_bits(setup.height - 1));
    options.enable_pressure = 1U;
    options.pressure =
        field<Api>(0, setup.pressure_maximum, unsigned_bits(setup.pressure_maximum));
    // Hover must be declared, or libaoahid rejects the in_range=1, tip=0
    // sample the CSV pen row is able to express.
    options.enable_hover = 1U;
    apply_battery<Api>(options, setup.battery);
    return static_cast<aoahid_result>(Api::spec_create_pen(&options, spec));
}

template <class Api>
inline aoahid_result create_digitizer(const DigitizerSetup& setup, typename Api::spec** spec) {
    typename Api::digitizer_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.x = field<Api>(0, setup.width - 1, unsigned_bits(setup.width - 1));
    options.y = field<Api>(0, setup.height - 1, unsigned_bits(setup.height - 1));
    options.enable_pressure = 1U;
    options.pressure =
        field<Api>(0, setup.pressure_maximum, unsigned_bits(setup.pressure_maximum));
    // Hover must be declared, or libaoahid rejects the in_range=1, tip=0
    // sample the CSV digitizer row is able to express.
    options.enable_hover = 1U;
    apply_battery<Api>(options, setup.battery);
    return static_cast<aoahid_result>(Api::spec_create_digitizer(&options, spec));
}

template <class Api>
inline aoahid_result create_toggle(const ToggleSetup& setup, typename Api::spec** spec) {
    typename Api::toggle_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.application_page = 0x0CU; // Consumer
    options.application_usage = 0x01U; // Consumer Control
    options.field_page = 0x0CU;

    // media_usages (key_names.hpp) is the one list the CSV parser also
    // checks media key rows against; the arrays below follow its order:
    // Next, Prev, Stop, Play/Pause, Mute, Vol Up, Vol Down, AC Home,
    // AC Back, AC Pan, AC New, Brightness Up, Brightness Down. Brightness
    // Increment/Decrement are RTC (HUT 1.5, 15.5).
    const auto& usages = media_usages;
    static const aoahid_usage_semantic semantics[] = {
        AOAHID_USAGE_ONE_SHOT,          // Next
        AOAHID_USAGE_ONE_SHOT,          // Prev
        AOAHID_USAGE_ONE_SHOT,          // Stop
        AOAHID_USAGE_ONE_SHOT,          // Play/Pause
        AOAHID_USAGE_ON_OFF_MAINTAINED, // Mute
        AOAHID_USAGE_RETRIGGER,         // Vol Up
        AOAHID_USAGE_RETRIGGER,         // Vol Down
        AOAHID_USAGE_ONE_SHOT,          // AC Home
        AOAHID_USAGE_ONE_SHOT,          // AC Back
        AOAHID_USAGE_ONE_SHOT,          // AC Pan
        AOAHID_USAGE_SELECTOR_BITMAP,   // AC New
        AOAHID_USAGE_RETRIGGER,         // Brightness Up
        AOAHID_USAGE_RETRIGGER          // Brightness Down
    };
    // Linux hid-input maps AC Pan to the horizontal wheel, not to a key.
    static const char* expected_types[] = {
        "EV_KEY", "EV_KEY", "EV_KEY", "EV_KEY", "EV_KEY",
        "EV_KEY", "EV_KEY", "EV_KEY", "EV_KEY", "EV_REL", "EV_KEY",
        "EV_KEY", "EV_KEY"
    };
    static const char* expected_codes[] = {
        "KEY_NEXTSONG", "KEY_PREVIOUSSONG", "KEY_STOPCD", "KEY_PLAYPAUSE", "KEY_MUTE",
        "KEY_VOLUMEUP", "KEY_VOLUMEDOWN", "KEY_HOMEPAGE", "KEY_BACK", "REL_HWHEEL", "KEY_NEW",
        "KEY_BRIGHTNESSUP", "KEY_BRIGHTNESSDOWN"
    };
    static_assert(std::size(semantics) == std::size(usages) &&
                  std::size(expected_types) == std::size(usages) &&
                  std::size(expected_codes) == std::size(usages));

    options.allowed_usages = usages;
    options.allowed_usage_count = std::size(usages);
    options.usage_semantics = semantics;
    options.expected_linux_event_types = expected_types;
    options.expected_linux_codes = expected_codes;

    apply_battery<Api>(options, setup.battery);
    return static_cast<aoahid_result>(Api::spec_create_toggle(&options, spec));
}

} // namespace spec_detail

// Builds the Spec of one profile with library `Api` (AoaApi or AdbApi). The
// Node keeps its own reference, so the caller releases `spec` once the Node is
// open.
template <class Api>
inline bool build_spec(const Profile profile, const ProfileSetup& setup, typename Api::spec*& spec,
                       std::string& error) {
    spec = nullptr;
    aoahid_result result = AOAHID_ERR_PARAM;
    switch (profile) {
    case Profile::touch:
        result = spec_detail::create_touch<Api>(setup.touch, &spec);
        break;
    case Profile::mouse:
        result = spec_detail::create_mouse<Api>(setup.mouse, &spec);
        break;
    case Profile::key:
        result = spec_detail::create_key<Api>(setup.key, &spec);
        break;
    case Profile::gamepad:
        result = spec_detail::create_gamepad<Api>(setup.gamepad, &spec);
        break;
    case Profile::pen:
        result = spec_detail::create_pen<Api>(setup.pen, &spec);
        break;
    case Profile::digitizer:
        result = spec_detail::create_digitizer<Api>(setup.digitizer, &spec);
        break;
    case Profile::toggle:
        result = spec_detail::create_toggle<Api>(setup.toggle, &spec);
        break;
    default:
        break;
    }
    if (result != AOAHID_OK) {
        spec = nullptr;
        error = "The " + describe_profiles(profile_bit(profile)) +
                " settings were rejected: " + explain_result(Api::link, result);
        return false;
    }
    return true;
}

// The libaoahid form.
inline bool build_spec(const Profile profile, const ProfileSetup& setup, aoahid_spec*& spec,
                       std::string& error) {
    return build_spec<AoaApi>(profile, setup, spec, error);
}

} // namespace aoap
