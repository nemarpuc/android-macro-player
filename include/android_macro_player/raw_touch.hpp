// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// A touchscreen made from a HID report descriptor this player writes itself
// (the library's Raw Spec), instead of the library's touchscreen profile.
//
// The library's profile declares a fixed set of fields, so the input device it
// makes has one key (BTN_TOUCH) and no other. A raw descriptor can add Usages
// of the caller's choosing, one bit each, in the touchscreen's own report; the
// phone's Linux hid-multitouch / hid-input drivers turn each into an input key
// or axis. That is how a phone's own panel, which reports more keys than
// BTN_TOUCH, can be matched.
//
// The touch report (Report ID 1, little endian) holds, per contact slot:
//   flags (bit 0 = Tip Switch), contact id (1 byte), X, Y, [Width, Height],
// then the Contact Count (1 byte). Width and Height (Linux ABS_MT_TOUCH_MAJOR /
// MINOR) are present only when size_maximum is above 0.
//
// The extra Usages are one bit each, padded to a byte, in one of two places
// (RawTouchLayout::extras_report), and they are never pressed: this player only
// declares the keys.
//  - In the touch report (after the Contact Count). hid-multitouch then takes
//    every Button of the report for a touchpad's button: it adds
//    INPUT_PROP_POINTER and the BTN_TOOL_* keys and numbers the button
//    BTN_MOUSE + n - 1. The key stays on the touchscreen's input device.
//  - In a second report (Report ID 2) of the same application. hid-input then
//    maps Button n to BTN_MISC + n - 1 and nothing else is added, but a phone's
//    kernel may put that report on an input device of its own.

namespace aoap {

// One Usage Page and Usage, written "PAGE:USAGE" in hex ("09:36", "01:82").
struct RawUsage {
    uint16_t page{};
    uint16_t usage{};

    bool operator==(const RawUsage&) const = default;
};

inline constexpr uint8_t raw_touch_report_id = 1U;
inline constexpr uint8_t raw_touch_extras_report_id = 2U;
inline constexpr size_t raw_touch_max_extras = 64U;

struct RawTouchLayout {
    uint32_t contacts{};     // slots in one report, 1 to 16
    int32_t x_maximum{};     // largest X, 1 or more
    int32_t y_maximum{};     // largest Y, 1 or more
    uint32_t size_maximum{}; // largest Width / Height; 0 leaves both out
    std::vector<RawUsage> extras;
    // true: the extras are a report of their own (Report ID 2); false: they
    // are the last bits of the touch report.
    bool extras_report{true};
};

// "09:36 01:82" or comma separated; false with `error` for a bad token.
bool parse_raw_usages(std::string_view text, std::vector<RawUsage>& out, std::string& error);
std::string format_raw_usages(const std::vector<RawUsage>& usages);

// Empty when the layout can be described; otherwise what is wrong.
std::string raw_touch_problem(const RawTouchLayout& layout);

std::vector<uint8_t> raw_touch_descriptor(const RawTouchLayout& layout);

// The length of the touch report on the wire, Report ID included (the figure
// the library's report table wants).
size_t raw_touch_report_size(const RawTouchLayout& layout);

// The same for the extras report; 0 when the layout has no extra usages.
size_t raw_touch_extras_report_size(const RawTouchLayout& layout);

// The contact slots of one raw touchscreen and the report they make.
class RawTouch {
  public:
    enum class Status : uint8_t {
        ok,
        busy,     // a lift of this id has not been sent yet: send first, then retry
        param,    // an id outside 0 to 15, or a lift of a contact that is not down
        overflow, // every slot is in use
    };

    // `size_value` is the Width and Height every contact reports (clamped to
    // the layout's maximum).
    RawTouch(const RawTouchLayout& layout, uint32_t size_value);

    // down: place the contact in a free slot, or move it; not down: lift it at x, y.
    Status contact(uint32_t id, bool down, int32_t x, int32_t y);

    // Whether a report has changed since the last one was sent.
    [[nodiscard]] bool pending() const noexcept { return pending_; }

    // Writes the report into `out` (at least raw_touch_report_size() bytes);
    // returns its length.
    size_t build(uint8_t* out) const;

    // The report built last was sent: lifted contacts are forgotten.
    void sent() noexcept;

  private:
    struct Slot {
        bool active{};
        bool lifting{};
        uint32_t id{};
        int32_t x{};
        int32_t y{};
    };

    RawTouchLayout layout_;
    uint32_t size_value_{};
    std::array<Slot, 16> slots_{}; // the first layout_.contacts are used
    bool pending_{};
};

} // namespace aoap
