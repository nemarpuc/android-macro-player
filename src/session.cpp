// SPDX-License-Identifier: MIT
#include "android_macro_player/session.hpp"

#include "android_macro_player/timing.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace aoap {
namespace {

constexpr uint32_t discover_timeout_ms = 500U;
// Each of the accessory requests 51, 52 and 53.
constexpr uint32_t accessory_timeout_ms = 500U;
// Android registers a HID device asynchronously after aoahid_node_open
// returns, and a report sent before that is refused (STALL) or lost.
// libaoahid's docs/API.md asks for a short gap such as 100 ms.
constexpr int32_t registration_settle_ms = 100;

std::string text_or(const char* value, const char* fallback) {
    return value != nullptr && value[0] != '\0' ? std::string(value) : std::string(fallback);
}

} // namespace

Session::Session(EventSink* sink) : sink_(sink), group_(sink) {}

Session::~Session() {
    disconnect();
    if (discovery_ != nullptr)
        aoahid_discovery_destroy(discovery_);
    if (adb_discovery_ != nullptr)
        adbhid_discovery_destroy(adb_discovery_);
}

void Session::note(const Severity severity, const std::string& text) const {
    if (sink_ != nullptr)
        sink_->message(severity, text);
}

bool Session::ensure_context(std::string& error) {
    if (context_)
        return true;
    const aoahid_result result = context_.create();
    if (result != AOAHID_OK) {
        // UNSUPPORTED here means libusb itself could not start, not the phone.
        error = "USB access could not be initialised (" + describe_error(result) + ").";
        return false;
    }
    return true;
}

bool Session::ensure_adb_context(std::string& error) {
    if (adb_context_)
        return true;
    const aoahid_result result = adb_context_.create(adb_server_.host, adb_server_.port);
    if (result != AOAHID_OK) {
        error = "The adb connection could not be set up. " + explain_adb_error(result);
        return false;
    }
    return true;
}

bool Session::refresh(std::vector<DeviceEntry>& devices, std::string& error) {
    devices.clear();
    listed_.clear();
    listed_keys_.clear();
    if (connected()) {
        error = "Disconnect before refreshing the device list.";
        return false;
    }

    std::string aoa_error;
    const bool aoa_ok = refresh_aoa(devices, aoa_error);
    std::string adb_error;
    bool adb_ok = false;
    if (adb_enabled_)
        adb_ok = refresh_adb(devices, adb_error);

    if (!aoa_ok && !adb_ok) {
        error = aoa_error;
        if (!adb_error.empty())
            error += (error.empty() ? "" : " ") + adb_error;
        return false;
    }
    // One way failing is not the other's problem: the phones the working way
    // found are listed and the failure is told once.
    if (!aoa_ok)
        note(Severity::warning, aoa_error);
    if (adb_enabled_ && !adb_ok)
        note(Severity::info, adb_error);
    return true;
}

bool Session::refresh_aoa(std::vector<DeviceEntry>& devices, std::string& error) {
    if (!ensure_context(error))
        return false;

    aoahid_discovery* found = nullptr;
    // aoahid_discover probes AOA request 51 and returns only devices that
    // answered with a nonzero protocol version. AOA 1.0 has no HID, so those
    // are not listed.
    const aoahid_result result = aoahid_discover(context_.native_handle(), discover_timeout_ms,
                                                 &found);
    if (result != AOAHID_OK) {
        error = "Searching for devices failed. " + explain_error(result);
        return false;
    }
    if (discovery_ != nullptr)
        aoahid_discovery_destroy(discovery_);
    discovery_ = found;

    const size_t count = aoahid_discovery_count(discovery_);
    for (size_t index = 0; index < count; ++index) {
        const aoahid_device_info* info = aoahid_discovery_get(discovery_, index);
        if (info == nullptr || info->protocol_version < 2U)
            continue;
        DeviceEntry entry;
        entry.link = Link::aoa;
        entry.label = device_label(info);
        entry.product = text_or(info->product, "Android device");
        entry.serial = text_or(info->serial, "");
        entry.vendor_id = info->vendor_id;
        entry.product_id = info->product_id;
        entry.bus = info->bus_number;
        const size_t ports = std::min<size_t>(sizeof(entry.port_path), info->port_path_length);
        entry.port_path_length = static_cast<uint8_t>(ports);
        if (ports != 0U)
            std::memcpy(entry.port_path, info->port_path, ports);
        char identity[48];
        std::snprintf(identity, sizeof identity, "%04x:%04x@%u.%u",
                      static_cast<unsigned>(info->vendor_id),
                      static_cast<unsigned>(info->product_id),
                      static_cast<unsigned>(info->bus_number),
                      static_cast<unsigned>(info->device_address));
        // The serial survives a replug; the bus address is the fallback.
        entry.key = entry.serial.empty() ? std::string(identity) : entry.serial;
        listed_keys_.push_back(entry.key);
        devices.push_back(std::move(entry));
        listed_.push_back({Link::aoa, index});
    }
    return true;
}

bool Session::refresh_adb(std::vector<DeviceEntry>& devices, std::string& error) {
    if (!ensure_adb_context(error))
        return false;
    adbhid_discovery* found = nullptr;
    const aoahid_result result = static_cast<aoahid_result>(
        adbhid_discover(adb_context_.native_handle(), discover_timeout_ms, &found));
    if (result != AOAHID_OK) {
        error = "Searching for phones through adb failed. " + explain_adb_error(result);
        return false;
    }
    if (adb_discovery_ != nullptr)
        adbhid_discovery_destroy(adb_discovery_);
    adb_discovery_ = found;

    const size_t count = adbhid_discovery_count(adb_discovery_);
    for (size_t index = 0; index < count; ++index) {
        const adbhid_device_info* info = adbhid_discovery_get(adb_discovery_, index);
        if (info == nullptr || info->serial == nullptr || info->serial[0] == '\0')
            continue;
        DeviceEntry entry;
        entry.link = Link::adb;
        entry.label = device_label(info);
        entry.product = text_or(info->model, text_or(info->product, "Android device").c_str());
        entry.serial = info->serial;
        entry.state = text_or(info->state, "");
        entry.key = "adb:" + entry.serial;
        listed_keys_.push_back(entry.key);
        devices.push_back(std::move(entry));
        listed_.push_back({Link::adb, index});
    }
    return true;
}

bool Session::accessory(const std::vector<size_t>& selection, std::string& error) {
    if (connected()) {
        error = "Already connected. Disconnect first.";
        return false;
    }
    if (discovery_ == nullptr) {
        error = "Refresh the device list first.";
        return false;
    }
    if (selection.empty()) {
        error = "Select at least one device.";
        return false;
    }
    if (!ensure_context(error))
        return false;

    bool success = false;
    for (const size_t index : selection) {
        if (index < listed_.size() && listed_[index].link == Link::adb) {
            note(Severity::info, "A phone reached through adb needs no accessory mode.");
            continue;
        }
        const aoahid_device_info* info = index < listed_.size()
                                             ? aoahid_discovery_get(discovery_, listed_[index].index)
                                             : nullptr;
        if (info == nullptr) {
            note(Severity::warning, "A selected device is no longer in the list; refresh it.");
            continue;
        }

        aoahid_accessory_options opt{};
        aoahid_accessory_options_init(&opt);
        opt.strings.manufacturer = "android-macro-player";
        opt.strings.model = "android-macro-player";
        opt.strings.description = "android-macro-player accessory mode";

        const aoahid_result res =
            aoahid_accessory_start(context_.native_handle(), info, &opt, accessory_timeout_ms);
        if (res == AOAHID_OK) {
            note(Severity::info, "Requested accessory mode for " + device_label(info));
            success = true;
        } else {
            note(Severity::error, "Accessory request failed: " + explain_error(res));
        }
    }
    return success;
}

bool Session::connect(const std::vector<size_t>& selection,
                      const std::vector<ProfileSetup>& setups, std::string& error,
                      const AdbBridgeOptions& bridge) {
    if (connected()) {
        error = "Already connected. Disconnect first.";
        return false;
    }
    if (listed_.empty()) {
        error = "Refresh the device list first.";
        return false;
    }
    if (selection.empty()) {
        error = "Select at least one device.";
        return false;
    }
    if (setups.size() != selection.size()) {
        error = "Each selected device needs its own profile setup.";
        return false;
    }
    for (size_t chosen = 0; chosen < selection.size(); ++chosen) {
        if (!validate_setup(setups[chosen], error))
            return false;
        // The uhid settings are read only for a device reached through adb.
        if (selection[chosen] < listed_.size() && listed_[selection[chosen]].link == Link::adb) {
            const std::string problem = uhid_problem(setups[chosen].uhid);
            if (!problem.empty()) {
                error = "The uhid settings were rejected. " + problem;
                return false;
            }
        }
    }

    for (size_t chosen = 0; chosen < selection.size(); ++chosen) {
        const size_t index = selection[chosen];
        if (index >= listed_.size()) {
            note(Severity::warning, "A selected device is no longer in the list; refresh it.");
            continue;
        }
        const Link link = listed_[index].link;
        std::unique_ptr<Device> device;
        std::string label;
        aoahid_result result = AOAHID_OK;
        if (link == Link::aoa) {
            const aoahid_device_info* info =
                discovery_ != nullptr ? aoahid_discovery_get(discovery_, listed_[index].index)
                                      : nullptr;
            if (info == nullptr || !ensure_context(error)) {
                note(Severity::warning, "A selected device is no longer in the list; refresh it.");
                continue;
            }
            label = device_label(info);
            device = open_aoa_device(context_, info, result);
        } else {
            const adbhid_device_info* info =
                adb_discovery_ != nullptr
                    ? adbhid_discovery_get(adb_discovery_, listed_[index].index)
                    : nullptr;
            if (info == nullptr || !ensure_adb_context(error)) {
                note(Severity::warning, "A selected device is no longer in the list; refresh it.");
                continue;
            }
            label = device_label(info);
            device = open_adb_device(adb_context_, info, setups[chosen].uhid.device, result);
        }
        if (device == nullptr) {
            note(Severity::warning,
                 "Could not open " + label + ". " + explain_result(link, result));
            continue;
        }
        ProfileSetup setup = setups[chosen];
        resolve_pen_surface(setup);
        const uint32_t wanted = enabled_profiles(setup);
        std::string problems;
        open_profiles(*device, setup, problems);
        if (!problems.empty())
            note(Severity::warning, problems);
        if (wanted != 0U && device->profile_mask() == 0U)
            continue; // nothing could be registered; Device's destructor closes it
        note(Severity::info, "Connected " + label + ".");
        // libaoahid's documented order: the Bulk Channel opens after the Nodes.
        // Only a libaoahid device has an ADB interface to serve.
        if (bridge.enabled && link == Link::aoa) {
            const size_t port = size_t{bridge.first_port} + group_.size();
            if (port > UINT16_MAX) {
                note(Severity::warning, "ADB Bridge for " + label + " not started: no port left "
                                                                    "above " +
                                            std::to_string(bridge.first_port) + ".");
            } else if (const int code = device->start_adb_bridge(static_cast<uint16_t>(port));
                       code != 0) {
                note(Severity::warning, "ADB Bridge for " + label + " not started: " +
                                            explain_adb_bridge_error(
                                                code, static_cast<uint16_t>(port)) +
                                            ".");
            } else {
                note(Severity::info, "ADB Bridge for " + label + " on 127.0.0.1:" +
                                         std::to_string(port) + ".");
            }
        }
        group_.add_device(std::move(device), listed_keys_[index], setup);
    }

    if (group_.empty()) {
        error = "None of the selected devices could be connected.";
        return false;
    }
    Timing::sleep_ms(registration_settle_ms);
    group_.send_battery_levels();
    return true;
}

bool Session::reconfigure(const size_t device, const ProfileSetup& setup, std::string& error) {
    if (group_.reconfigure(device, setup, error) != 0U)
        Timing::sleep_ms(registration_settle_ms);
    // Also when nothing was opened: the level alone may have changed.
    group_.send_battery_levels(device);
    return error.empty();
}

void Session::disconnect() noexcept { group_.reset(); }

} // namespace aoap
