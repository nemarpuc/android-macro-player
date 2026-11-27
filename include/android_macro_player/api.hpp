// SPDX-License-Identifier: MIT
#pragma once

#include <adbhid.h>
#include <aoahid.h>

#include <cstdint>
#include <utility>

// libaoahid and libadbhid share one API shape: libadbhid is libaoahid with the
// prefix renamed and the USB transport replaced (see libadbhid's README). The
// player keeps one code path for both by naming a library through a traits
// struct: AoaApi for libaoahid, AdbApi for libadbhid. A call such as
// Api::touchscreen_contact(...) is a direct call of aoahid_touchscreen_contact
// or adbhid_touchscreen_contact; nothing is wrapped at run time.
//
// Results, enumerations and every option struct the profile factories take have
// the same layout and values in both, which the static_asserts below pin down.

namespace aoap {

// Which library reaches the phone.
enum class Link : uint8_t {
    aoa, // libaoahid: Android Open Accessory over USB (the phone's USB port is used)
    adb, // libadbhid: a uhid device made through the adb server by a small agent
};

// `p` is the C prefix in lower case (aoahid, adbhid), `P` in upper case.
#define AOAP_DEFINE_API(Name, p, P, link_value)                                                    \
    struct Name {                                                                                  \
        static constexpr Link link = link_value;                                                   \
        using result = p##_result;                                                                 \
        using spec = p##_spec;                                                                     \
        using node = p##_node;                                                                     \
        using device = p##_device;                                                                 \
        using integer_field = p##_integer_field;                                                   \
        using touchscreen_options = p##_touchscreen_options;                                       \
        using touchscreen_extra = p##_touchscreen_extra;                                           \
        using raw_options = p##_raw_options;                                                       \
        using raw_report = p##_raw_report;                                                         \
        using mouse_options = p##_mouse_options;                                                   \
        using keyboard_options = p##_keyboard_options;                                             \
        using gamepad_options = p##_gamepad_options;                                               \
        using gamepad_axis_option = p##_gamepad_axis_option;                                       \
        using pen_options = p##_pen_options;                                                       \
        using digitizer_options = p##_digitizer_options;                                           \
        using toggle_options = p##_toggle_options;                                                 \
        using pen_sample = p##_pen_sample;                                                         \
        using digitizer_sample = p##_digitizer_sample;                                             \
        using node_placement = p##_node_placement;                                                 \
        using commit_timeouts = p##_commit_timeouts;                                               \
        static constexpr result ok = P##_OK;                                                       \
        static constexpr result err_param = P##_ERR_PARAM;                                         \
        static constexpr result err_busy = P##_ERR_BUSY;                                           \
        static constexpr result err_stall = P##_ERR_STALL;                                         \
        static constexpr result err_overflow = P##_ERR_OVERFLOW;                                   \
        static constexpr result close_pending = P##_CLOSE_PENDING;                                 \
        static constexpr result err_unset_field = P##_ERR_UNSET_FIELD;                             \
        template <typename... Args> static auto touchscreen_contact(Args&&... args) noexcept {     \
            return p##_touchscreen_contact(std::forward<Args>(args)...);                           \
        }                                                                                          \
        template <typename... Args> static auto mouse_move(Args&&... args) noexcept {              \
            return p##_mouse_move(std::forward<Args>(args)...);                                    \
        }                                                                                          \
        template <typename... Args> static auto mouse_button(Args&&... args) noexcept {            \
            return p##_mouse_button(std::forward<Args>(args)...);                                  \
        }                                                                                          \
        template <typename... Args> static auto mouse_scroll(Args&&... args) noexcept {            \
            return p##_mouse_scroll(std::forward<Args>(args)...);                                  \
        }                                                                                          \
        template <typename... Args> static auto keyboard_key(Args&&... args) noexcept {            \
            return p##_keyboard_key(std::forward<Args>(args)...);                                  \
        }                                                                                          \
        template <typename... Args> static auto gamepad_button(Args&&... args) noexcept {          \
            return p##_gamepad_button(std::forward<Args>(args)...);                                \
        }                                                                                          \
        template <typename... Args> static auto gamepad_axis(Args&&... args) noexcept {            \
            return p##_gamepad_axis(std::forward<Args>(args)...);                                  \
        }                                                                                          \
        template <typename... Args> static auto gamepad_dpad(Args&&... args) noexcept {            \
            return p##_gamepad_dpad(std::forward<Args>(args)...);                                  \
        }                                                                                          \
        template <typename... Args> static auto toggle_usage(Args&&... args) noexcept {            \
            return p##_toggle_usage(std::forward<Args>(args)...);                                  \
        }                                                                                          \
        template <typename... Args> static auto pen_update(Args&&... args) noexcept {              \
            return p##_pen_update(std::forward<Args>(args)...);                                    \
        }                                                                                          \
        template <typename... Args> static auto digitizer_update(Args&&... args) noexcept {        \
            return p##_digitizer_update(std::forward<Args>(args)...);                              \
        }                                                                                          \
        template <typename... Args> static auto battery_update(Args&&... args) noexcept {          \
            return p##_battery_update(std::forward<Args>(args)...);                                \
        }                                                                                          \
        template <typename... Args> static auto node_submit(Args&&... args) noexcept {             \
            return p##_node_submit(std::forward<Args>(args)...);                                   \
        }                                                                                          \
        template <typename... Args> static auto node_submit_blocking(Args&&... args) noexcept {    \
            return p##_node_submit_blocking(std::forward<Args>(args)...);                          \
        }                                                                                          \
        template <typename... Args> static auto node_open(Args&&... args) noexcept {               \
            return p##_node_open(std::forward<Args>(args)...);                                     \
        }                                                                                          \
        template <typename... Args> static auto node_close(Args&&... args) noexcept {              \
            return p##_node_close(std::forward<Args>(args)...);                                    \
        }                                                                                          \
        template <typename... Args> static auto device_close(Args&&... args) noexcept {            \
            return p##_device_close(std::forward<Args>(args)...);                                  \
        }                                                                                          \
        template <typename... Args> static auto spec_release(Args&&... args) noexcept {            \
            return p##_spec_release(std::forward<Args>(args)...);                                  \
        }                                                                                          \
        template <typename... Args> static auto spec_create_touchscreen(Args&&... args) noexcept { \
            return p##_spec_create_touchscreen(std::forward<Args>(args)...);                       \
        }                                                                                          \
        template <typename... Args> static auto spec_create_mouse(Args&&... args) noexcept {       \
            return p##_spec_create_mouse(std::forward<Args>(args)...);                             \
        }                                                                                          \
        template <typename... Args> static auto spec_create_keyboard(Args&&... args) noexcept {    \
            return p##_spec_create_keyboard(std::forward<Args>(args)...);                          \
        }                                                                                          \
        template <typename... Args> static auto spec_create_gamepad(Args&&... args) noexcept {     \
            return p##_spec_create_gamepad(std::forward<Args>(args)...);                           \
        }                                                                                          \
        template <typename... Args> static auto spec_create_pen(Args&&... args) noexcept {         \
            return p##_spec_create_pen(std::forward<Args>(args)...);                               \
        }                                                                                          \
        template <typename... Args> static auto spec_create_digitizer(Args&&... args) noexcept {   \
            return p##_spec_create_digitizer(std::forward<Args>(args)...);                         \
        }                                                                                          \
        template <typename... Args> static auto spec_create_raw(Args&&... args) noexcept {         \
            return p##_spec_create_raw(std::forward<Args>(args)...);                               \
        }                                                                                          \
        template <typename... Args> static auto raw_submit(Args&&... args) noexcept {              \
            return p##_raw_submit(std::forward<Args>(args)...);                                    \
        }                                                                                          \
        template <typename... Args> static auto spec_create_toggle(Args&&... args) noexcept {      \
            return p##_spec_create_toggle(std::forward<Args>(args)...);                            \
        }                                                                                          \
        static auto last_error() noexcept { return p##_last_error(); }                             \
        static auto result_name(result value) noexcept { return p##_result_name(value); }          \
    }

AOAP_DEFINE_API(AoaApi, aoahid, AOAHID, Link::aoa);
AOAP_DEFINE_API(AdbApi, adbhid, ADBHID, Link::adb);

#undef AOAP_DEFINE_API

// The shared result type: libadbhid's results keep libaoahid's numbers where
// both have one (libadbhid's header says so). Its own codes are 17 and later,
// after libaoahid's last one, and ERR_PROTOCOL, whose number (4) libaoahid uses
// for NOT_AOA: only the adb link's functions read it. Every result is therefore
// carried as aoahid_result.
static_assert(static_cast<int>(ADBHID_OK) == static_cast<int>(AOAHID_OK));
static_assert(static_cast<int>(ADBHID_ERR_PARAM) == static_cast<int>(AOAHID_ERR_PARAM));
static_assert(static_cast<int>(ADBHID_ERR_UNSET_FIELD) == static_cast<int>(AOAHID_ERR_UNSET_FIELD));
static_assert(static_cast<int>(ADBHID_ERR_UNSUPPORTED) == static_cast<int>(AOAHID_ERR_UNSUPPORTED));
static_assert(static_cast<int>(ADBHID_ERR_BUSY) == static_cast<int>(AOAHID_ERR_BUSY));
static_assert(static_cast<int>(ADBHID_ERR_NO_DEVICE) == static_cast<int>(AOAHID_ERR_NO_DEVICE));
static_assert(static_cast<int>(ADBHID_ERR_STALL) == static_cast<int>(AOAHID_ERR_STALL));
static_assert(static_cast<int>(ADBHID_ERR_TIMEOUT) == static_cast<int>(AOAHID_ERR_TIMEOUT));
static_assert(static_cast<int>(ADBHID_ERR_IO) == static_cast<int>(AOAHID_ERR_IO));
static_assert(static_cast<int>(ADBHID_ERR_OVERFLOW) == static_cast<int>(AOAHID_ERR_OVERFLOW));
static_assert(static_cast<int>(ADBHID_CLOSE_PENDING) == static_cast<int>(AOAHID_CLOSE_PENDING));
static_assert(static_cast<int>(ADBHID_ERR_INTERNAL) == static_cast<int>(AOAHID_ERR_INTERNAL));
// The profile settings keep libaoahid's enumerations; libadbhid takes the same values.
static_assert(static_cast<int>(ADBHID_AXIS_X) == static_cast<int>(AOAHID_AXIS_X));
static_assert(static_cast<int>(ADBHID_AXIS_SIMULATION_STEERING) ==
              static_cast<int>(AOAHID_AXIS_SIMULATION_STEERING));
static_assert(static_cast<int>(ADBHID_DPAD_HAT) == static_cast<int>(AOAHID_DPAD_HAT));
static_assert(static_cast<int>(ADBHID_DPAD_BUTTONS) == static_cast<int>(AOAHID_DPAD_BUTTONS));
static_assert(static_cast<int>(ADBHID_USAGE_RETRIGGER) == static_cast<int>(AOAHID_USAGE_RETRIGGER));

// libadbhid's own result codes, which libaoahid has no name for.
inline constexpr aoahid_result result_no_server = static_cast<aoahid_result>(ADBHID_ERR_NO_SERVER);
inline constexpr aoahid_result result_unauthorized =
    static_cast<aoahid_result>(ADBHID_ERR_UNAUTHORIZED);
inline constexpr aoahid_result result_no_uhid = static_cast<aoahid_result>(ADBHID_ERR_NO_UHID);
inline constexpr aoahid_result result_agent_exec =
    static_cast<aoahid_result>(ADBHID_ERR_AGENT_EXEC);
inline constexpr aoahid_result result_agent_version =
    static_cast<aoahid_result>(ADBHID_ERR_AGENT_VERSION);
inline constexpr aoahid_result result_protocol = static_cast<aoahid_result>(ADBHID_ERR_PROTOCOL);

} // namespace aoap
