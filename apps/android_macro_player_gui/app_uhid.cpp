// SPDX-License-Identifier: MIT
//
// The UHID tab: everything libadbhid lets a caller choose about the uhid
// devices it makes on the phone, per device and apart from the Devices tab's
// profile settings: the agent and the phone's HID parser limits, and for each
// HID its identity (name, bus, vendor, product, ...) and its control rules.
// Only a device connected through adb reads them.

#include "app.hpp"

#include "app_common.hpp"
#include "theme.hpp"
#include "uhid_settings.hpp"

#include "android_macro_player/device.hpp"
#include "android_macro_player/uhid_setup.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <string>

namespace gui {
using namespace detail;

namespace {

namespace rule = aoap::uhid_rule;

// An unsigned number as typed in decimal or, with `hex`, in hexadecimal.
bool input_u32(const char* id, uint32_t& value, const uint32_t maximum, const bool hex,
               const float width) {
    ImGui::SetNextItemWidth(width);
    uint32_t edited = value;
    const bool changed = ImGui::InputScalar(
        id, ImGuiDataType_U32, &edited, nullptr, nullptr, hex ? "0x%04X" : "%u",
        hex ? ImGuiInputTextFlags_CharsHexadecimal : ImGuiInputTextFlags_CharsDecimal);
    if (changed)
        value = std::min(edited, maximum);
    return changed;
}

bool input_u64(const char* id, uint64_t& value, const float width) {
    ImGui::SetNextItemWidth(width);
    uint64_t edited = value;
    const bool changed = ImGui::InputScalar(id, ImGuiDataType_U64, &edited, nullptr, nullptr, "%llu",
                                            ImGuiInputTextFlags_CharsDecimal);
    if (changed)
        value = edited;
    return changed;
}

// The actions a rule may take, by direction: Answer is for GET_REPORT and
// Accept for SET_REPORT.
struct ActionChoice {
    const char* label;
    uint32_t action;
};

constexpr ActionChoice get_actions[] = {
    {"Answer with bytes", rule::answer}, {"Ask the program", rule::ask}, {"Refuse", rule::stall}};
constexpr ActionChoice set_actions[] = {
    {"Accept, pass data on", rule::accept}, {"Ask the program", rule::ask}, {"Refuse", rule::stall}};

// A rule fixed up after a field changed, so its combination is one libadbhid
// takes: the action fits the direction, and only Ask has a timeout and a late
// action, only Answer has bytes.
void normalize(aoap::UhidRule& r) {
    if (r.direction == rule::get_report && r.action == rule::accept)
        r.action = rule::answer;
    if (r.direction == rule::set_report && r.action == rule::answer)
        r.action = rule::accept;
    if (r.action == rule::ask) {
        if (r.timeout_ms == 0U)
            r.timeout_ms = 100U;
        if (r.when_late == 0U)
            r.when_late = rule::late_stall;
    } else {
        r.timeout_ms = 0U;
        r.when_late = 0U;
    }
    if (r.action != rule::answer)
        r.bytes.clear();
    else if (r.bytes.empty())
        r.bytes.push_back(0);
}

void drop_hex(std::map<std::string, std::string>& hex, const std::string& scope) {
    for (auto it = hex.begin(); it != hex.end();)
        it = it->first.rfind(scope, 0) == 0 ? hex.erase(it) : std::next(it);
}

} // namespace

void App::draw_uhid_rules(aoap::UhidProfile& profile, const std::string& scope, bool& changed) {
    field("Control rules");
    small_dim("How the phone's GET_REPORT and SET_REPORT requests on this HID are answered. The "
              "first matching rule decides; a request no rule matches is refused. This player has no "
              "program to answer an asked request, so \"Ask the program\" ends with its late "
              "action after the wait.");
    int remove = -1;
    for (size_t index = 0; index < profile.rules.size(); ++index) {
        aoap::UhidRule& r = profile.rules[index];
        ImGui::PushID(static_cast<int>(index));
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Rule %zu", index + 1);
        ImGui::SameLine(0, px(10));
        if (ui::icon_button("##remove", ui::Icon::trash, ImGui::GetFrameHeight(), ui::Tone::quiet,
                            "Remove this rule"))
            remove = static_cast<int>(index);

        const float combo = px(150);
        // When the request is for.
        int direction = r.direction == rule::set_report ? 1 : 0;
        ImGui::SetNextItemWidth(combo);
        if (ImGui::Combo("##direction", &direction, "GET_REPORT\0SET_REPORT\0")) {
            r.direction = direction == 1 ? rule::set_report : rule::get_report;
            changed = true;
        }
        ImGui::SameLine(0, px(6));
        const ActionChoice* choices = r.direction == rule::set_report ? set_actions : get_actions;
        int action = 0;
        for (int at = 0; at < 3; ++at)
            action = choices[at].action == r.action ? at : action;
        ImGui::SetNextItemWidth(combo);
        if (ImGui::BeginCombo("##action", choices[action].label)) {
            for (int at = 0; at < 3; ++at) {
                if (ImGui::Selectable(choices[at].label, at == action) &&
                    r.action != choices[at].action) {
                    r.action = choices[at].action;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }

        // Which requests: any report type, or one; any Report ID, or one.
        int type = !r.match_report_type                          ? 0
                   : r.report_type == rule::report_feature       ? 1
                   : r.report_type == rule::report_output        ? 2
                                                                 : 3;
        ImGui::SetNextItemWidth(combo);
        if (ImGui::Combo("##type", &type, "Any report type\0Feature\0Output\0Input\0")) {
            r.match_report_type = type != 0;
            r.report_type = type == 2 ? rule::report_output
                            : type == 3 ? rule::report_input
                                        : rule::report_feature;
            changed = true;
        }
        ImGui::SameLine(0, px(6));
        if (ui::toggle("Report ID", &r.match_report_id))
            changed = true;
        if (r.match_report_id) {
            ImGui::SameLine(0, px(6));
            changed |= input_u32("##id", r.report_id, 255U, false, px(60));
        }

        if (r.action == rule::ask) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("Wait");
            ImGui::SameLine(0, px(6));
            changed |= input_u32("##timeout", r.timeout_ms, rule::max_ask_timeout_ms, false, px(70));
            ImGui::SameLine(0, px(4));
            ImGui::TextDisabled("ms, then");
            ImGui::SameLine(0, px(6));
            int late = r.when_late == rule::late_drop ? 1 : 0;
            ImGui::SetNextItemWidth(px(90));
            if (ImGui::Combo("##late", &late, "refuse\0drop\0")) {
                r.when_late = late == 1 ? rule::late_drop : rule::late_stall;
                changed = true;
            }
        }
        if (r.action == rule::answer) {
            std::string& text = uhid_hex_[scope + "/" + std::to_string(index)];
            if (text.empty() && !r.bytes.empty())
                text = bytes_to_hex(r.bytes);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("Bytes");
            ImGui::SameLine(0, px(6));
            ImGui::SetNextItemWidth(-FLT_MIN);
            std::vector<uint8_t> parsed;
            const bool valid = bytes_from_hex(text, parsed) && !parsed.empty() &&
                               parsed.size() <= rule::max_answer_bytes;
            if (!valid)
                ImGui::PushStyleColor(ImGuiCol_Text, theme::danger);
            if (ImGui::InputTextWithHint("##bytes", "hex, e.g. 02 1f 00 (starts with the Report ID "
                                                    "when the HID has them)",
                                         &text) &&
                valid) {
                r.bytes = std::move(parsed);
                changed = true;
            }
            if (!valid)
                ImGui::PopStyleColor();
        }
        normalize(r);
        ImGui::PopID();
        gap(2);
        thin_rule(0, 2);
    }
    if (remove >= 0) {
        profile.rules.erase(profile.rules.begin() + remove);
        drop_hex(uhid_hex_, scope);
        changed = true;
    }
    ImGui::BeginDisabled(profile.rules.size() >= rule::max_rules);
    if (ui::button("Add rule", ImVec2(px(100), 0), ui::Tone::secondary)) {
        aoap::UhidRule added;
        added.direction = rule::get_report;
        added.action = rule::stall;
        profile.rules.push_back(added);
        changed = true;
    }
    ImGui::EndDisabled();
}

void App::draw_uhid_profile(DeviceConfig& config, const aoap::Profile profile, const bool locked) {
    const size_t index = static_cast<size_t>(profile);
    aoap::UhidProfile& uhid = config.uhid.profiles[index];
    aoap::UhidIdentity& id = uhid.identity;
    const std::string scope =
        std::string(uhid_row_ == SIZE_MAX ? "default" : devices_[uhid_row_].key) + "/" +
        hid_file_name(profile);
    bool changed = false;

    ImGui::BeginDisabled(locked);
    field("Name");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##name", &id.name);
    if (id.name.empty())
        small_colored(theme::danger, "A name is required.");
    else if (id.name.size() > 127U)
        small_colored(theme::danger, "At most 127 bytes.");

    field("Bus");
    changed |= input_u32("##bus", id.bus, 65535U, false, px(70));
    ImGui::SameLine(0, px(8));
    ImGui::TextDisabled(id.bus == 3U   ? "USB: Android treats it as an external device"
                        : id.bus == 5U ? "Bluetooth: Android treats it as an external device"
                                       : "any other bus: Android treats it as built in");
    ImGui::SetItemTooltip("The Linux bus type (linux/input.h BUS_*). BUS_USB (3) and BUS_BLUETOOTH "
                          "(5) make the device external to Android; any other bus makes it built "
                          "in.");

    field("Vendor, product");
    changed |= input_u32("##vendor", id.vendor, UINT32_MAX, true, px(90));
    ImGui::SameLine(0, px(6));
    changed |= input_u32("##product", id.product, UINT32_MAX, true, px(90));
    field("Version, country");
    changed |= input_u32("##version", id.version, UINT32_MAX, true, px(90));
    ImGui::SameLine(0, px(6));
    changed |= input_u32("##country", id.country, UINT32_MAX, false, px(90));

    field("Phys");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##phys", "optional, at most 63 bytes", &id.phys);
    field("Uniq");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##uniq", "optional, at most 63 bytes", &id.uniq);

    gap(2);
    draw_uhid_rules(uhid, scope, changed);
    ImGui::EndDisabled();
    static_cast<void>(changed);
}

void App::draw_uhid_device(DeviceConfig& config, const bool locked) {
    aoap::UhidDevice& device = config.uhid.device;
    ImGui::BeginDisabled(locked);
    field("Agent folder");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##agent", &device.agent_directory);
    ImGui::SetItemTooltip("Where the small agent program is put on the phone: an absolute folder "
                          "the shell user can write to and run from. The file name carries the "
                          "agent's hash, so a newer agent is a new file.");
    if (device.agent_directory.empty() || device.agent_directory.front() != '/' ||
        (device.agent_directory.size() > 1U && device.agent_directory.back() == '/'))
        small_colored(theme::danger, "An absolute path with no trailing slash.");

    field("Connect wait");
    input_u32("##connect", device.connect_timeout_ms, UINT32_MAX, false, px(90));
    ImGui::SameLine(0, px(6));
    ImGui::TextDisabled("ms for each step of connecting");

    field("Largest report");
    input_u32("##report", device.maximum_report_bytes, 4096U, false, px(90));
    ImGui::SameLine(0, px(6));
    ImGui::TextDisabled("bytes, at most 4096");

    field("Check reports");
    ImGui::Checkbox("##validate", &device.validate_reports);
    ImGui::SameLine(0, px(6));
    ImGui::TextDisabled("decode each report again before sending (slower)");

    ImGui::EndDisabled();
    ImGui::PushID("linux");
    const bool open = uhid_linux_open_;
    if (ui::icon_button("##fold", open ? ui::Icon::chevron_down : ui::Icon::chevron_right,
                        ImGui::GetFrameHeight(), ui::Tone::quiet,
                        open ? "Hide the phone's HID parser limits" : "Show the phone's HID parser limits"))
        uhid_linux_open_ = !uhid_linux_open_;
    ImGui::SameLine(0, px(6));
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("The phone's Linux HID parser limits");
    if (uhid_linux_open_) {
        small_dim("libadbhid refuses a HID that exceeds one. They are the values of the kernel "
                  "its docs/LIMITS.md lists; change them for a phone whose kernel differs.");
        ImGui::BeginDisabled(locked);
        field("Descriptor");
        input_u32("##descriptor", device.descriptor_bytes, UINT32_MAX, false, px(110));
        ImGui::SameLine(0, px(6));
        ImGui::TextDisabled("bytes");
        field("Fields");
        input_u32("##fields", device.fields_per_report, UINT32_MAX, false, px(110));
        ImGui::SameLine(0, px(6));
        ImGui::TextDisabled("per report");
        field("Push depth");
        input_u32("##stack", device.global_stack_depth, UINT32_MAX, false, px(110));
        field("Report size");
        input_u32("##bits", device.report_size_bits, UINT32_MAX, false, px(110));
        ImGui::SameLine(0, px(6));
        ImGui::TextDisabled("bits, largest item");
        field("Usages");
        input_u64("##usages", device.usages, px(110));
        field("Data bits");
        input_u64("##data", device.report_data_bits, px(110));
        ImGui::SameLine(0, px(6));
        ImGui::TextDisabled("bits, largest report");
        ImGui::EndDisabled();
    }
    ImGui::PopID();
}

void App::draw_uhid() {
    const bool is_default = uhid_row_ == SIZE_MAX || uhid_row_ >= devices_.size();
    if (is_default)
        uhid_row_ = SIZE_MAX;

    ui::begin_card("##uhid_link");
    caption_row("adb link");
    small_dim("Reaches a phone through the adb server (USB debugging on) with a small agent that "
              "makes the uhid devices, instead of through USB accessory mode. The adb server is "
              "left running while this is on; off, it is stopped at start and before Connect so "
              "it cannot hold a phone from the accessory handshake.");
    gap(2);
    const bool link_busy = engine_.phase() != Phase::idle || startup_prep_task_.valid() ||
                           retry_task_.valid();
    ImGui::BeginDisabled(link_busy);
    bool link = adb_link_;
    if (ui::toggle("List phones through adb##adblink", &link)) {
        adb_link_ = link;
        engine_.set_adb_link(adb_link_, adb_host_, static_cast<uint16_t>(adb_server_port_));
        // Starts or stops the server to match, then searches again.
        retry();
    }
    if (adb_link_) {
        field("Server");
        ImGui::SetNextItemWidth(px(160));
        const bool host_edited = ImGui::InputText("##adbhost", &adb_host_);
        ImGui::SameLine(0, px(6));
        ImGui::SetNextItemWidth(px(80));
        const bool port_edited = ImGui::InputInt("##adbport", &adb_server_port_, 0, 0);
        if (port_edited)
            adb_server_port_ = std::clamp(adb_server_port_, 1, 65535);
        if (host_edited || port_edited)
            engine_.set_adb_link(adb_link_, adb_host_, static_cast<uint16_t>(adb_server_port_));
        ImGui::SameLine(0, px(10));
        ImGui::TextDisabled("where the adb server listens; the next refresh uses it");
    }
    ImGui::EndDisabled();
    ui::end_card();
    gap(2);

    ui::begin_card("##uhid_head");
    caption_row("UHID");
    small_dim("What the uhid device of each HID is made like on the phone: its name and ids, and "
              "how it answers the phone's report requests. Only a phone connected through adb "
              "uses these; the HIDs themselves (touch, mouse, ...) are set on the Devices tab.");
    gap(2);

    field("Device");
    std::string current = "Default (new devices start with these)";
    if (!is_default)
        current = devices_[uhid_row_].product + (devices_[uhid_row_].link == aoap::Link::adb
                                                     ? "  (adb)"
                                                     : "  (USB, AOA)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##uhid_device", current.c_str())) {
        if (ImGui::Selectable("Default (new devices start with these)", is_default))
            uhid_row_ = SIZE_MAX;
        for (size_t row = 0; row < devices_.size(); ++row) {
            ImGui::PushID(static_cast<int>(row));
            const std::string label =
                devices_[row].product +
                (devices_[row].link == aoap::Link::adb ? "  (adb)" : "  (USB, AOA)");
            if (ImGui::Selectable(label.c_str(), uhid_row_ == row))
                uhid_row_ = row;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    const bool now_default = uhid_row_ == SIZE_MAX;

    DeviceConfig& config = now_default ? device_default_ : config_for(devices_[uhid_row_].key);
    const bool adb = now_default || devices_[uhid_row_].link == aoap::Link::adb;
    if (!adb) {
        gap(2);
        small_colored(theme::warning,
                      "This phone is reached through USB (AOA). Android names and numbers an AOA "
                      "HID itself, so nothing here is used for it. Pick the same phone's adb "
                      "entry, if it is listed, to set its uhid devices.");
    }

    const std::vector<aoap::DeviceStatus> status =
        engine_.connected() ? engine_.device_status() : std::vector<aoap::DeviceStatus>{};
    const size_t connected_at = now_default ? SIZE_MAX : connected_index(uhid_row_, status);
    const bool connected = connected_at < status.size() && status[connected_at].active;
    const bool playing = engine_.phase() == Phase::playing &&
                         engine_.player().status().state != aoap::PlaybackState::paused;
    const bool busy = connected && setup_busy_.count(connected_at) != 0;
    const bool locked = engine_.busy() || (connected && (playing || busy));
    ui::end_card();
    gap(2);

    ui::begin_card("##uhid_device");
    caption_row("Agent and limits");
    small_dim("Read when the device is connected: a change here takes effect at the next Connect.");
    gap(2);
    draw_uhid_device(config, locked);
    ui::end_card();
    gap(2);

    ui::begin_card("##uhid_hids");
    caption_row("HIDs");
    small_dim("Each HID is a uhid device of its own. A change to one re-registers that HID when "
              "applied; the others are left alone. HIDs that are switched off on the Devices tab "
              "are listed too, so their settings are ready.");
    gap(2);
    const aoap::ProfileSetup built = build_setup(config);
    bool first = true;
    for (size_t index = 0; index < aoap::profile_count; ++index) {
        const aoap::Profile profile = static_cast<aoap::Profile>(index);
        if (!first)
            thin_rule(2, 4);
        first = false;
        const bool on = aoap::profile_enabled(built, profile);
        ImGui::PushID(static_cast<int>(index));
        const bool open = uhid_open_[index];
        if (ui::icon_button("##fold", open ? ui::Icon::chevron_down : ui::Icon::chevron_right,
                            ImGui::GetFrameHeight(), ui::Tone::quiet,
                            open ? "Hide the settings" : "Show the settings"))
            uhid_open_[index] = !uhid_open_[index];
        ImGui::SameLine(0, px(6));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::vec(on ? theme::text : theme::text_faint), "%s",
                           aoap::profile_title(profile));
        ImGui::SameLine(0, px(10));
        ImGui::PushFont(nullptr, theme::font_small);
        const aoap::UhidProfile& uhid = config.uhid.profiles[index];
        ImGui::TextColored(theme::vec(theme::text_faint), "%s%s  ·  %zu rule%s",
                           uhid.identity.name.c_str(), on ? "" : "  ·  off",
                           uhid.rules.size(), uhid.rules.size() == 1 ? "" : "s");
        ImGui::PopFont();
        if (uhid_open_[index]) {
            gap(2);
            ImGui::Indent(px(4));
            draw_uhid_profile(config, profile, locked);
            ImGui::Unindent(px(4));
        }
        ImGui::PopID();
    }

    const std::string problem = aoap::uhid_problem(config.uhid);
    if (!problem.empty()) {
        gap(2);
        small_colored(theme::danger, problem);
    }
    if (connected && !busy && adb && build_setup(config) != status[connected_at].setup) {
        gap(2);
        ImGui::BeginDisabled(!problem.empty() || playing);
        if (ui::button("Apply", ImVec2(px(90), 0), ui::Tone::primary)) {
            if (engine_.set_device_setup(connected_at, build_setup(config)))
                setup_busy_.insert(connected_at);
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0, px(10));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::vec(theme::warning), "%s",
                           playing ? "Stop or pause playback to apply."
                                   : "Changed settings are not applied yet.");
    } else if (busy) {
        gap(2);
        ui::spinner(ImGui::GetFrameHeight() * 0.4f, theme::accent);
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::vec(theme::text_dim), "%s", "Applying...");
    }
    ui::end_card();
}

} // namespace gui
