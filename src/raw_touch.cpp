// SPDX-License-Identifier: MIT
#include "android_macro_player/raw_touch.hpp"

#include <algorithm>
#include <cstdio>
#include <initializer_list>

namespace aoap {

namespace {

// HID 1.11 section 6.2.2.2 (short items): a prefix byte of tag, type and size,
// then the value in little endian. The sizes used here are 1, 2 and 4 bytes.
constexpr uint8_t item_usage_page = 0x04;
constexpr uint8_t item_usage = 0x08;
constexpr uint8_t item_logical_minimum = 0x14;
constexpr uint8_t item_logical_maximum = 0x24;
constexpr uint8_t item_report_size = 0x74;
constexpr uint8_t item_report_count = 0x94;
constexpr uint8_t item_input = 0x80;
constexpr uint8_t item_collection = 0xA0;
constexpr uint8_t item_end_collection = 0xC0;
constexpr uint8_t item_report_id = 0x84;

constexpr uint8_t input_data_variable = 0x02;
constexpr uint8_t input_constant = 0x03;
constexpr uint8_t collection_application = 0x01;
constexpr uint8_t collection_logical = 0x02;

constexpr uint16_t page_generic_desktop = 0x01;
constexpr uint16_t page_digitizers = 0x0D;
constexpr uint16_t usage_x = 0x30;
constexpr uint16_t usage_y = 0x31;
constexpr uint16_t usage_touch_screen = 0x04;
constexpr uint16_t usage_finger = 0x22;
constexpr uint16_t usage_tip_switch = 0x42;
constexpr uint16_t usage_contact_identifier = 0x51;
constexpr uint16_t usage_width = 0x48;
constexpr uint16_t usage_height = 0x49;
constexpr uint16_t usage_contact_count = 0x54;

constexpr uint32_t largest_contact_id = 15U;

// Bytes a field needs for values 0..maximum, kept to the signed range of the
// logical maximum item that describes it.
size_t field_bytes(const int64_t maximum) noexcept {
    if (maximum <= 127)
        return 1U;
    if (maximum <= 32767)
        return 2U;
    return 4U;
}

void put_item(std::vector<uint8_t>& out, const uint8_t base, const size_t bytes,
              const int64_t value) {
    const uint8_t size_code = bytes == 1U ? 1U : (bytes == 2U ? 2U : 3U);
    out.push_back(static_cast<uint8_t>(base | size_code));
    for (size_t index = 0; index < bytes; ++index)
        out.push_back(static_cast<uint8_t>((static_cast<uint64_t>(value) >> (8U * index)) & 0xFFU));
}

void put_usage_page(std::vector<uint8_t>& out, const uint16_t page) {
    put_item(out, item_usage_page, page < 256U ? 1U : 2U, page);
}

void put_usage(std::vector<uint8_t>& out, const uint16_t usage) {
    put_item(out, item_usage, usage < 256U ? 1U : 2U, usage);
}

void put_input(std::vector<uint8_t>& out, const uint8_t flags) {
    put_item(out, item_input, 1U, flags);
}

void put_size_and_count(std::vector<uint8_t>& out, const size_t bits) {
    put_item(out, item_report_size, 1U, static_cast<int64_t>(bits));
    put_item(out, item_report_count, 1U, 1);
}

// One Input variable of `bytes` bytes holding 0..maximum.
void put_variable(std::vector<uint8_t>& out, const uint16_t page, const uint16_t usage,
                  const int64_t maximum, const size_t bytes) {
    put_usage_page(out, page);
    put_usage(out, usage);
    put_item(out, item_logical_minimum, 1U, 0);
    put_item(out, item_logical_maximum, field_bytes(maximum), maximum);
    put_size_and_count(out, bytes * 8U);
    put_input(out, input_data_variable);
}

void put_le(uint8_t*& at, const int64_t value, const size_t bytes) noexcept {
    for (size_t index = 0; index < bytes; ++index)
        *at++ = static_cast<uint8_t>((static_cast<uint64_t>(value) >> (8U * index)) & 0xFFU);
}

size_t size_bytes(const RawTouchLayout& layout) noexcept {
    return layout.size_maximum == 0U ? 0U : field_bytes(static_cast<int64_t>(layout.size_maximum));
}

size_t contact_size(const RawTouchLayout& layout) noexcept {
    return 2U + field_bytes(layout.x_maximum) +
           field_bytes(layout.y_maximum) + 2U * size_bytes(layout);
}

int64_t clamp_to(const int64_t value, const int64_t maximum) noexcept {
    return std::clamp<int64_t>(value, 0, maximum);
}

bool parse_hex(std::string_view text, uint32_t& out) noexcept {
    if (text.size() > 2U && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
        text.remove_prefix(2U);
    if (text.empty() || text.size() > 4U)
        return false;
    uint32_t value = 0;
    for (const char c : text) {
        uint32_t digit = 0;
        if (c >= '0' && c <= '9')
            digit = static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f')
            digit = static_cast<uint32_t>(c - 'a') + 10U;
        else if (c >= 'A' && c <= 'F')
            digit = static_cast<uint32_t>(c - 'A') + 10U;
        else
            return false;
        value = value * 16U + digit;
    }
    out = value;
    return true;
}

} // namespace

bool parse_raw_usages(const std::string_view text, std::vector<RawUsage>& out,
                      std::string& error) {
    std::vector<RawUsage> parsed;
    size_t at = 0;
    while (at < text.size()) {
        while (at < text.size() &&
               (text[at] == ' ' || text[at] == ',' || text[at] == ';' || text[at] == '\t' ||
                text[at] == '\n'))
            ++at;
        if (at >= text.size())
            break;
        size_t end = at;
        while (end < text.size() && text[end] != ' ' && text[end] != ',' && text[end] != ';' &&
               text[end] != '\t' && text[end] != '\n')
            ++end;
        const std::string_view token = text.substr(at, end - at);
        at = end;
        const size_t colon = token.find(':');
        uint32_t page = 0;
        uint32_t usage = 0;
        if (colon == std::string_view::npos || !parse_hex(token.substr(0, colon), page) ||
            !parse_hex(token.substr(colon + 1U), usage) || page == 0U || usage == 0U) {
            error = "\"" + std::string(token) +
                    "\" is not PAGE:USAGE in hex (1 to FFFF each), for example 09:36.";
            return false;
        }
        if (parsed.size() >= raw_touch_max_extras) {
            error = "At most " + std::to_string(raw_touch_max_extras) + " usages are allowed.";
            return false;
        }
        parsed.push_back({static_cast<uint16_t>(page), static_cast<uint16_t>(usage)});
    }
    out = std::move(parsed);
    return true;
}

std::string format_raw_usages(const std::vector<RawUsage>& usages) {
    std::string text;
    for (const RawUsage& usage : usages) {
        char token[16];
        std::snprintf(token, sizeof token, "%02X:%02X", static_cast<unsigned>(usage.page),
                      static_cast<unsigned>(usage.usage));
        if (!text.empty())
            text += ' ';
        text += token;
    }
    return text;
}

std::string raw_touch_problem(const RawTouchLayout& layout) {
    if (layout.contacts < 1U || layout.contacts > 16U)
        return "Contacts must be 1 to 16.";
    if (layout.x_maximum < 1 || layout.y_maximum < 1)
        return "The touch size must be known (at least 2 x 2).";
    if (layout.size_maximum > 65535U)
        return "The contact size maximum must be 0 to 65535.";
    if (layout.extras.size() > raw_touch_max_extras)
        return "Too many extra usages.";
    for (const RawUsage& usage : layout.extras) {
        if (usage.page == 0U || usage.usage == 0U)
            return "An extra usage has a zero page or usage.";
    }
    return {};
}

std::vector<uint8_t> raw_touch_descriptor(const RawTouchLayout& layout) {
    std::vector<uint8_t> d;
    put_usage_page(d, page_digitizers);
    put_usage(d, usage_touch_screen);
    put_item(d, item_collection, 1U, collection_application);
    put_item(d, item_report_id, 1U, raw_touch_report_id);

    const size_t x_bytes = field_bytes(layout.x_maximum);
    const size_t y_bytes = field_bytes(layout.y_maximum);
    const size_t s_bytes = size_bytes(layout);
    for (uint32_t contact = 0; contact < layout.contacts; ++contact) {
        put_usage_page(d, page_digitizers);
        put_usage(d, usage_finger);
        put_item(d, item_collection, 1U, collection_logical);
        // Tip Switch is one bit; seven constant bits bring it to a byte.
        put_usage_page(d, page_digitizers);
        put_usage(d, usage_tip_switch);
        put_item(d, item_logical_minimum, 1U, 0);
        put_item(d, item_logical_maximum, 1U, 1);
        put_size_and_count(d, 1U);
        put_input(d, input_data_variable);
        put_size_and_count(d, 7U);
        put_input(d, input_constant);
        put_variable(d, page_digitizers, usage_contact_identifier, largest_contact_id, 1U);
        put_variable(d, page_generic_desktop, usage_x, layout.x_maximum, x_bytes);
        put_variable(d, page_generic_desktop, usage_y, layout.y_maximum, y_bytes);
        if (s_bytes > 0U) {
            put_variable(d, page_digitizers, usage_width, layout.size_maximum, s_bytes);
            put_variable(d, page_digitizers, usage_height, layout.size_maximum, s_bytes);
        }
        d.push_back(item_end_collection);
    }
    put_variable(d, page_digitizers, usage_contact_count, layout.contacts, 1U);

    if (!layout.extras.empty() && layout.extras_report)
        put_item(d, item_report_id, 1U, raw_touch_extras_report_id);
    for (const RawUsage& extra : layout.extras) {
        put_usage_page(d, extra.page);
        put_usage(d, extra.usage);
        put_item(d, item_logical_minimum, 1U, 0);
        put_item(d, item_logical_maximum, 1U, 1);
        put_size_and_count(d, 1U);
        put_input(d, input_data_variable);
    }
    const size_t trailing = layout.extras.size() % 8U;
    if (trailing != 0U) {
        put_size_and_count(d, 8U - trailing);
        put_input(d, input_constant);
    }
    d.push_back(item_end_collection);
    return d;
}

namespace {
size_t extras_bytes(const RawTouchLayout& layout) noexcept {
    return (layout.extras.size() + 7U) / 8U;
}
} // namespace

size_t raw_touch_report_size(const RawTouchLayout& layout) {
    return 1U + layout.contacts * contact_size(layout) + 1U +
           (layout.extras_report ? 0U : extras_bytes(layout));
}

size_t raw_touch_extras_report_size(const RawTouchLayout& layout) {
    return layout.extras.empty() || !layout.extras_report ? 0U : 1U + extras_bytes(layout);
}

RawTouch::RawTouch(const RawTouchLayout& layout, const uint32_t size_value)
    : layout_(layout), size_value_(std::min(size_value, layout.size_maximum)) {}

RawTouch::Status RawTouch::contact(const uint32_t id, const bool down, const int32_t x,
                                   const int32_t y) {
    if (id > largest_contact_id)
        return Status::param;
    Slot* active = nullptr;
    Slot* lifting = nullptr;
    Slot* free_slot = nullptr;
    for (uint32_t index = 0; index < layout_.contacts; ++index) {
        Slot& slot = slots_[index];
        if (slot.active && slot.id == id)
            active = &slot;
        else if (slot.lifting && slot.id == id)
            lifting = &slot;
        else if (!slot.active && !slot.lifting && free_slot == nullptr)
            free_slot = &slot;
    }
    if (!down) {
        if (active == nullptr)
            return Status::param;
        active->active = false;
        active->lifting = true;
        active->x = x;
        active->y = y;
        pending_ = true;
        return Status::ok;
    }
    if (active != nullptr) {
        active->x = x;
        active->y = y;
        pending_ = true;
        return Status::ok;
    }
    if (lifting != nullptr)
        return Status::busy;
    if (free_slot == nullptr)
        return Status::overflow;
    free_slot->active = true;
    free_slot->id = id;
    free_slot->x = x;
    free_slot->y = y;
    pending_ = true;
    return Status::ok;
}

size_t RawTouch::build(uint8_t* out) const {
    uint8_t* at = out;
    *at++ = raw_touch_report_id;
    const size_t x_bytes = field_bytes(layout_.x_maximum);
    const size_t y_bytes = field_bytes(layout_.y_maximum);
    const size_t s_bytes = size_bytes(layout_);

    // An id no live contact has, for the slots a report fills up with: a slot
    // that repeats a live id would release it.
    bool used[largest_contact_id + 1U]{};
    uint32_t live = 0;
    for (uint32_t index = 0; index < layout_.contacts; ++index) {
        const Slot& slot = slots_[index];
        if (slot.active || slot.lifting) {
            used[slot.id] = true;
            ++live;
        }
    }
    uint32_t spare = 0;
    while (spare < largest_contact_id && used[spare])
        ++spare;

    const auto write = [&](const Slot* slot) {
        const bool live_slot = slot != nullptr;
        *at++ = static_cast<uint8_t>(live_slot && slot->active ? 1U : 0U);
        *at++ = static_cast<uint8_t>(live_slot ? slot->id : spare);
        put_le(at, live_slot ? clamp_to(slot->x, layout_.x_maximum) : 0, x_bytes);
        put_le(at, live_slot ? clamp_to(slot->y, layout_.y_maximum) : 0, y_bytes);
        if (s_bytes > 0U) {
            put_le(at, live_slot ? size_value_ : 0U, s_bytes);
            put_le(at, live_slot ? size_value_ : 0U, s_bytes);
        }
    };
    for (uint32_t index = 0; index < layout_.contacts; ++index) {
        if (slots_[index].active || slots_[index].lifting)
            write(&slots_[index]);
    }
    for (uint32_t index = live; index < layout_.contacts; ++index)
        write(nullptr);
    *at++ = static_cast<uint8_t>(live);
    if (!layout_.extras_report) {
        for (size_t index = 0; index < extras_bytes(layout_); ++index)
            *at++ = 0U;
    }
    return static_cast<size_t>(at - out);
}

void RawTouch::sent() noexcept {
    for (Slot& slot : slots_) {
        if (slot.lifting)
            slot = Slot{};
    }
    pending_ = false;
}

} // namespace aoap
