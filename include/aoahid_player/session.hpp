// SPDX-License-Identifier: MIT
#pragma once

#include <aoahid.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "context.hpp"
#include "device_group.hpp"
#include "events.hpp"
#include "spec_builder.hpp"

namespace aoap {

// Where the adb server listens (libadbhid does not read ADB_SERVER_SOCKET).
struct AdbServer {
    std::string host{"127.0.0.1"};
    uint16_t port{5037};
};

// One device from the last refresh: an AOA-capable phone on the USB bus
// (Link::aoa) or a phone the adb server lists (Link::adb). A phone that is both
// is listed twice, once per way to reach it.
struct DeviceEntry {
    Link link{Link::aoa};
    std::string label; // "product  vid:pid  serial"
    std::string product;
    std::string serial;
    uint16_t vendor_id{};
    uint16_t product_id{};
    uint8_t bus{};
    uint8_t port_path_length{};
    uint8_t port_path[7]{}; // MAX_PORT_PATH in libusb is 7
    std::string key; // stable across refreshes, for keeping a selection
                     // (the serial; "adb:<serial>" for Link::adb)
    std::string state; // Link::adb: the adb server's state, "device" when usable
};

// The ADB Bridge (see Device::start_adb_bridge()). The n-th connected device
// listens on first_port + n.
struct AdbBridgeOptions {
    bool enabled{};
    uint16_t first_port{default_adb_bridge_port};
};

// Owns the libaoahid Context, the device list, and the connected DeviceGroup.
//
// Connecting opens, on every selected device, a Node for each profile of that
// device's own setup; reconfigure() changes them while connected. Every
// method belongs to the single thread that owns the Context.
class Session {
  public:
    explicit Session(EventSink* sink = nullptr);

    // Where libadbhid finds the adb server. Takes effect at the next refresh;
    // not while connected.
    void set_adb_server(AdbServer server) { adb_server_ = std::move(server); }
    // Whether refresh() also lists phones through the adb server (off by
    // default). Off, only AOA devices are listed and adb is never contacted.
    void set_adb_enabled(const bool enabled) noexcept { adb_enabled_ = enabled; }
    ~Session();

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) = delete;
    Session& operator=(Session&&) = delete;

    // Lists AOA-capable devices and, when enabled, the phones the adb server
    // lists. One of the two failing is reported through the sink and the other
    // still listed; false only when neither could be searched. Not allowed
    // while connected.
    bool refresh(std::vector<DeviceEntry>& devices, std::string& error);

    // Opens the given entries of the last refresh, with one ProfileSetup per
    // selected entry, in the same order. A profile that cannot be registered
    // is left off; a device on which none could be, or that fails to open, is
    // reported through the sink and skipped; false means none could be opened.
    // With `bridge` enabled, each device's ADB Bridge starts after its Nodes;
    // a bridge that cannot start is a warning, not a failed device. Stop the
    // adb server first, or it keeps the ADB interface.
    bool connect(const std::vector<size_t>& selection, const std::vector<ProfileSetup>& setups,
                 std::string& error, const AdbBridgeOptions& bridge = {});

    // See DeviceGroup::reconfigure(). Waits for Android to register what was
    // opened before it returns. False when `error` says what was not done.
    bool reconfigure(size_t device, const ProfileSetup& setup, std::string& error);

    // Closes every device; each Node close sends its neutral report first.
    void disconnect() noexcept;

    // Requests accessory mode for the given entries of the last refresh.
    bool accessory(const std::vector<size_t>& selection, std::string& error);

    [[nodiscard]] bool connected() const noexcept { return !group_.empty(); }
    [[nodiscard]] DeviceGroup& group() noexcept { return group_; }
    [[nodiscard]] const DeviceGroup& group() const noexcept { return group_; }
    [[nodiscard]] Context& context() noexcept { return context_; }

  private:
    bool ensure_context(std::string& error);
    bool ensure_adb_context(std::string& error);
    bool refresh_aoa(std::vector<DeviceEntry>& devices, std::string& error);
    bool refresh_adb(std::vector<DeviceEntry>& devices, std::string& error);
    void note(Severity severity, const std::string& text) const;

    EventSink* sink_;
    Context context_;
    aoahid_discovery* discovery_{};
    // The discovery index and key of each listed DeviceEntry.
    struct Listed {
        Link link;
        size_t index;
    };
    std::vector<Listed> listed_;
    std::vector<std::string> listed_keys_;
    AdbServer adb_server_;
    bool adb_enabled_{};
    AdbContext adb_context_;
    adbhid_discovery* adb_discovery_{};
    DeviceGroup group_;
};

} // namespace aoap
