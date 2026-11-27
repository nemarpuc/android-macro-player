// SPDX-License-Identifier: MIT
#include "android_macro_player/uhid_setup.hpp"

#include "android_macro_player/api.hpp"

namespace aoap {

// The numbers in uhid_setup.hpp are libadbhid's.
static_assert(uhid_rule::get_report == ADBHID_CONTROL_GET_REPORT);
static_assert(uhid_rule::set_report == ADBHID_CONTROL_SET_REPORT);
static_assert(uhid_rule::answer == ADBHID_CONTROL_ANSWER);
static_assert(uhid_rule::accept == ADBHID_CONTROL_ACCEPT);
static_assert(uhid_rule::ask == ADBHID_CONTROL_ASK);
static_assert(uhid_rule::stall == ADBHID_CONTROL_STALL);
static_assert(uhid_rule::late_stall == ADBHID_CONTROL_ACTION_STALL);
static_assert(uhid_rule::late_drop == ADBHID_CONTROL_ACTION_DROP);
static_assert(uhid_rule::report_feature == ADBHID_REPORT_TYPE_FEATURE);
static_assert(uhid_rule::report_output == ADBHID_REPORT_TYPE_OUTPUT);
static_assert(uhid_rule::report_input == ADBHID_REPORT_TYPE_INPUT);
static_assert(uhid_rule::max_ask_timeout_ms == ADBHID_CONTROL_MAX_TIMEOUT_MS);

UhidDevice::UhidDevice() {
    adbhid_device_options options{};
    adbhid_device_options_init(&options);
    connect_timeout_ms = options.connect_timeout_ms;
    maximum_report_bytes = options.maximum_report_bytes;
    validate_reports = options.validate_reports != 0U;
    descriptor_bytes = options.linux_hid.descriptor_bytes;
    fields_per_report = options.linux_hid.fields_per_report;
    global_stack_depth = options.linux_hid.global_stack_depth;
    report_size_bits = options.linux_hid.report_size_bits;
    usages = options.linux_hid.usages;
    report_data_bits = options.linux_hid.report_data_bits;
}

UhidSetup::UhidSetup() {
    for (size_t index = 0; index < profile_count; ++index)
        profiles[index].identity.name =
            std::string("android-macro-player ") + profile_name(static_cast<Profile>(index));
}

namespace {

std::string rule_problem(const UhidRule& rule, const size_t number) {
    const std::string at = "Rule " + std::to_string(number + 1) + ": ";
    if (rule.direction != uhid_rule::get_report && rule.direction != uhid_rule::set_report)
        return at + "choose GET_REPORT or SET_REPORT.";
    if (rule.action != uhid_rule::answer && rule.action != uhid_rule::accept &&
        rule.action != uhid_rule::ask && rule.action != uhid_rule::stall)
        return at + "choose what the rule does.";
    if (rule.match_report_type && rule.report_type > uhid_rule::report_input)
        return at + "the report type is Feature (0), Output (1) or Input (2).";
    if (rule.match_report_id && rule.report_id > 255U)
        return at + "the Report ID is at most 255.";
    if (rule.action == uhid_rule::answer && rule.direction != uhid_rule::get_report)
        return at + "Answer is for GET_REPORT only.";
    if (rule.action == uhid_rule::accept && rule.direction != uhid_rule::set_report)
        return at + "Accept is for SET_REPORT only.";
    if (rule.action == uhid_rule::ask) {
        if (rule.timeout_ms < 1U || rule.timeout_ms > uhid_rule::max_ask_timeout_ms)
            return at + "Ask waits 1 to 5000 ms for the reply.";
        if (rule.when_late != uhid_rule::late_stall && rule.when_late != uhid_rule::late_drop)
            return at + "choose what happens when the reply is late.";
    } else if (rule.timeout_ms != 0U || rule.when_late != 0U) {
        return at + "only Ask has a timeout and a late action.";
    }
    if (rule.action == uhid_rule::answer) {
        if (rule.bytes.empty() || rule.bytes.size() > uhid_rule::max_answer_bytes)
            return at + "Answer needs 1 to 4096 bytes.";
    } else if (!rule.bytes.empty()) {
        return at + "only Answer has bytes.";
    }
    return {};
}

} // namespace

std::string uhid_profile_problem(const UhidProfile& profile) {
    const UhidIdentity& id = profile.identity;
    if (id.name.empty() || id.name.size() > 127U)
        return "The name is required and at most 127 bytes.";
    if (id.phys.size() > 63U)
        return "The phys string is at most 63 bytes.";
    if (id.uniq.size() > 63U)
        return "The uniq string is at most 63 bytes.";
    if (id.bus < 1U || id.bus > 65535U)
        return "The bus type is 1 to 65535.";
    if (profile.rules.size() > uhid_rule::max_rules)
        return "A HID has at most 16 control rules.";
    for (size_t index = 0; index < profile.rules.size(); ++index) {
        std::string problem = rule_problem(profile.rules[index], index);
        if (!problem.empty())
            return problem;
    }
    return {};
}

std::string uhid_device_problem(const UhidDevice& device) {
    if (device.agent_directory.empty() || device.agent_directory.front() != '/' ||
        (device.agent_directory.size() > 1U && device.agent_directory.back() == '/'))
        return "The agent directory is an absolute path with no trailing slash.";
    if (device.connect_timeout_ms == 0U)
        return "The connect timeout is required.";
    if (device.maximum_report_bytes < 1U || device.maximum_report_bytes > 4096U)
        return "The largest report is 1 to 4096 bytes.";
    if (device.descriptor_bytes == 0U || device.fields_per_report == 0U ||
        device.global_stack_depth == 0U || device.report_size_bits == 0U || device.usages == 0U ||
        device.report_data_bits == 0U)
        return "Every Linux HID parser limit is required.";
    return {};
}

std::string uhid_problem(const UhidSetup& setup) {
    std::string problem = uhid_device_problem(setup.device);
    if (!problem.empty())
        return problem;
    for (size_t index = 0; index < profile_count; ++index) {
        problem = uhid_profile_problem(setup.profiles[index]);
        if (!problem.empty())
            return std::string(profile_title(static_cast<Profile>(index))) + ": " + problem;
    }
    return {};
}

} // namespace aoap
