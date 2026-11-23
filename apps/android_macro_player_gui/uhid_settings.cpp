// SPDX-License-Identifier: MIT
#include "uhid_settings.hpp"

#include <array>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <ostream>
#include <sstream>
#include <vector>

namespace gui {
namespace {

constexpr std::array<const char*, aoap::profile_count> hid_names{
    "touch", "mouse", "keyboard", "gamepad", "pen", "digitizer", "toggle"};

bool read_number(const std::string& text, const uint64_t maximum, uint64_t& out) {
    if (text.empty())
        return false;
    errno = 0;
    char* end = nullptr;
    const unsigned long long value = std::strtoull(text.c_str(), &end, 0);
    if (errno != 0 || end == text.c_str() || *end != '\0' || value > maximum || text[0] == '-')
        return false;
    out = value;
    return true;
}

bool read_u32(const std::string& text, const uint32_t maximum, uint32_t& out) {
    uint64_t value = 0;
    if (!read_number(text, maximum, value))
        return false;
    out = static_cast<uint32_t>(value);
    return true;
}

// A string value is one line, so a line break cannot add lines to the file.
std::string one_line(const std::string& value) {
    return value.find_first_of("\r\n") == std::string::npos ? value : std::string();
}

std::vector<std::string> split(const std::string& text, const char separator) {
    std::vector<std::string> parts;
    std::stringstream stream(text);
    std::string piece;
    while (std::getline(stream, piece, separator))
        parts.push_back(piece);
    if (!text.empty() && text.back() == separator)
        parts.emplace_back();
    return parts;
}

bool read_uhid_profile_key(const std::string& field, const std::string& value,
                           aoap::UhidProfile& profile) {
    aoap::UhidIdentity& id = profile.identity;
    if (field == "name") {
        if (!value.empty() && value.size() <= 127U)
            id.name = value;
    } else if (field == "phys") {
        if (value.size() <= 63U)
            id.phys = value;
    } else if (field == "uniq") {
        if (value.size() <= 63U)
            id.uniq = value;
    } else if (field == "bus") {
        read_u32(value, 65535U, id.bus);
    } else if (field == "vendor") {
        read_u32(value, UINT32_MAX, id.vendor);
    } else if (field == "product") {
        read_u32(value, UINT32_MAX, id.product);
    } else if (field == "version") {
        read_u32(value, UINT32_MAX, id.version);
    } else if (field == "country") {
        read_u32(value, UINT32_MAX, id.country);
    } else if (field == "rules") {
        uint32_t count = 0;
        if (read_u32(value, aoap::uhid_rule::max_rules, count))
            profile.rules.assign(count, aoap::UhidRule{});
    } else if (field.rfind("rule.", 0) == 0) {
        uint32_t number = 0;
        aoap::UhidRule rule;
        if (read_u32(field.substr(5), aoap::uhid_rule::max_rules - 1U, number) &&
            rule_from_text(value, rule)) {
            if (profile.rules.size() <= number)
                profile.rules.resize(number + 1U);
            profile.rules[number] = std::move(rule);
        }
    } else {
        return false;
    }
    return true;
}

} // namespace

const char* hid_file_name(const aoap::Profile profile) noexcept {
    return hid_names[static_cast<size_t>(profile)];
}

bool bytes_from_hex(const std::string& text, std::vector<uint8_t>& bytes) {
    std::vector<uint8_t> out;
    int high = -1;
    for (const char c : text) {
        if (c == ' ' || c == '\t')
            continue;
        if (!std::isxdigit(static_cast<unsigned char>(c)))
            return false;
        const int digit = std::isdigit(static_cast<unsigned char>(c))
                              ? c - '0'
                              : std::tolower(static_cast<unsigned char>(c)) - 'a' + 10;
        if (high < 0) {
            high = digit;
        } else {
            out.push_back(static_cast<uint8_t>(high * 16 + digit));
            high = -1;
        }
    }
    if (high >= 0)
        return false;
    bytes = std::move(out);
    return true;
}

std::string bytes_to_hex(const std::vector<uint8_t>& bytes) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string text;
    for (const uint8_t byte : bytes) {
        text += digits[byte >> 4];
        text += digits[byte & 0x0F];
    }
    return text;
}

std::string rule_to_text(const aoap::UhidRule& rule) {
    namespace r = aoap::uhid_rule;
    std::string text = rule.direction == r::set_report ? "set" : "get";
    text += ',';
    text += rule.action == r::answer   ? "answer"
            : rule.action == r::accept ? "accept"
            : rule.action == r::ask    ? "ask"
                                       : "stall";
    text += ',';
    text += !rule.match_report_type             ? "any"
            : rule.report_type == r::report_feature ? "feature"
            : rule.report_type == r::report_output  ? "output"
                                                    : "input";
    text += ',';
    text += rule.match_report_id ? std::to_string(rule.report_id) : std::string("any");
    text += ',';
    text += std::to_string(rule.timeout_ms);
    text += ',';
    text += rule.when_late == r::late_stall  ? "stall"
            : rule.when_late == r::late_drop ? "drop"
                                             : "none";
    text += ',';
    text += rule.bytes.empty() ? std::string("-") : bytes_to_hex(rule.bytes);
    return text;
}

bool rule_from_text(const std::string& text, aoap::UhidRule& rule) {
    namespace r = aoap::uhid_rule;
    const std::vector<std::string> part = split(text, ',');
    if (part.size() != 7U)
        return false;
    aoap::UhidRule out;
    if (part[0] == "get")
        out.direction = r::get_report;
    else if (part[0] == "set")
        out.direction = r::set_report;
    else
        return false;
    if (part[1] == "answer")
        out.action = r::answer;
    else if (part[1] == "accept")
        out.action = r::accept;
    else if (part[1] == "ask")
        out.action = r::ask;
    else if (part[1] == "stall")
        out.action = r::stall;
    else
        return false;
    out.match_report_type = part[2] != "any";
    if (part[2] == "feature")
        out.report_type = r::report_feature;
    else if (part[2] == "output")
        out.report_type = r::report_output;
    else if (part[2] == "input")
        out.report_type = r::report_input;
    else if (part[2] != "any")
        return false;
    out.match_report_id = part[3] != "any";
    if (out.match_report_id && !read_u32(part[3], 255U, out.report_id))
        return false;
    if (!read_u32(part[4], r::max_ask_timeout_ms, out.timeout_ms))
        return false;
    if (part[5] == "stall")
        out.when_late = r::late_stall;
    else if (part[5] == "drop")
        out.when_late = r::late_drop;
    else if (part[5] != "none")
        return false;
    if (part[6] != "-" && !bytes_from_hex(part[6], out.bytes))
        return false;
    rule = std::move(out);
    return true;
}

bool read_uhid_key(const std::string& key, const std::string& value, aoap::UhidSetup& setup) {
    aoap::UhidDevice& device = setup.device;
    if (key.rfind("uhid.", 0) == 0) {
        const std::string field = key.substr(5);
        if (field == "agent_directory") {
            if (!value.empty() && value.front() == '/')
                device.agent_directory = one_line(value);
        } else if (field == "connect_timeout_ms") {
            read_u32(value, UINT32_MAX, device.connect_timeout_ms);
        } else if (field == "maximum_report_bytes") {
            read_u32(value, 4096U, device.maximum_report_bytes);
        } else if (field == "validate_reports") {
            if (value == "1" || value == "0")
                device.validate_reports = value == "1";
        } else if (field == "linux.descriptor_bytes") {
            read_u32(value, UINT32_MAX, device.descriptor_bytes);
        } else if (field == "linux.fields_per_report") {
            read_u32(value, UINT32_MAX, device.fields_per_report);
        } else if (field == "linux.global_stack_depth") {
            read_u32(value, UINT32_MAX, device.global_stack_depth);
        } else if (field == "linux.report_size_bits") {
            read_u32(value, UINT32_MAX, device.report_size_bits);
        } else if (field == "linux.usages") {
            read_number(value, UINT64_MAX, device.usages);
        } else if (field == "linux.report_data_bits") {
            read_number(value, UINT64_MAX, device.report_data_bits);
        }
        return true;
    }
    for (size_t index = 0; index < hid_names.size(); ++index) {
        const std::string prefix = std::string(hid_names[index]) + ".uhid.";
        if (key.rfind(prefix, 0) == 0) {
            read_uhid_profile_key(key.substr(prefix.size()), value, setup.profiles[index]);
            return true;
        }
    }
    return false;
}

void write_uhid(std::ostream& out, const aoap::UhidSetup& setup) {
    const aoap::UhidDevice& device = setup.device;
    out << "uhid.agent_directory = " << one_line(device.agent_directory) << '\n';
    out << "uhid.connect_timeout_ms = " << device.connect_timeout_ms << '\n';
    out << "uhid.maximum_report_bytes = " << device.maximum_report_bytes << '\n';
    out << "uhid.validate_reports = " << (device.validate_reports ? 1 : 0) << '\n';
    out << "uhid.linux.descriptor_bytes = " << device.descriptor_bytes << '\n';
    out << "uhid.linux.fields_per_report = " << device.fields_per_report << '\n';
    out << "uhid.linux.global_stack_depth = " << device.global_stack_depth << '\n';
    out << "uhid.linux.report_size_bits = " << device.report_size_bits << '\n';
    out << "uhid.linux.usages = " << device.usages << '\n';
    out << "uhid.linux.report_data_bits = " << device.report_data_bits << '\n';
    for (size_t index = 0; index < hid_names.size(); ++index) {
        const aoap::UhidProfile& profile = setup.profiles[index];
        const aoap::UhidIdentity& id = profile.identity;
        const std::string prefix = std::string(hid_names[index]) + ".uhid.";
        out << prefix << "name = " << one_line(id.name) << '\n';
        out << prefix << "phys = " << one_line(id.phys) << '\n';
        out << prefix << "uniq = " << one_line(id.uniq) << '\n';
        out << prefix << "bus = " << id.bus << '\n';
        out << prefix << "vendor = " << id.vendor << '\n';
        out << prefix << "product = " << id.product << '\n';
        out << prefix << "version = " << id.version << '\n';
        out << prefix << "country = " << id.country << '\n';
        out << prefix << "rules = " << profile.rules.size() << '\n';
        for (size_t rule = 0; rule < profile.rules.size(); ++rule)
            out << prefix << "rule." << rule << " = " << rule_to_text(profile.rules[rule]) << '\n';
    }
}

} // namespace gui
