// SPDX-License-Identifier: MIT
#pragma once

#include <adbhid.h>
#include <aoahid.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "api.hpp"
#include "context.hpp"
#include "event_script.hpp"
#include "profile.hpp"
#include "spec_builder.hpp"

namespace aoap {

// The ADB Bridge's first TCP port. adb scans 5555-5585 for emulators, so the
// default stays outside that range.
constexpr uint16_t default_adb_bridge_port = 6555U;

// One phone, reached either by libaoahid or by libadbhid (see Link). It owns
// the Nodes opened for the profiles the connection was configured with, one
// per profile, each opened from a Spec built for it. Everything the playback
// loop does to a Node goes through this class, so the loop does not know which
// library is under it; each call is one virtual call that forwards to a
// libaoahid or libadbhid function (no allocation, no lock of its own).
//
// Every method belongs to the one thread that owns the Context.
class Device {
  public:
    Device() noexcept = default;
    virtual ~Device() = default;

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    Device(Device&&) = delete;
    Device& operator=(Device&&) = delete;

    [[nodiscard]] virtual Link link() const noexcept = 0;

    // Closes every Node (each sends its neutral report first) and the Device.
    virtual void close() noexcept = 0;

    // Builds the Spec of `profile` from `setup` (and, for libadbhid, the
    // identity and rules of `setup.uhid`) and opens a Node for it. On a result
    // other than AOAHID_OK, `error` is a sentence saying what failed.
    virtual aoahid_result open_node(Profile profile, const ProfileSetup& setup,
                                    std::string& error) = 0;
    // Sends the Node's neutral report and unregisters it. On any result but
    // AOAHID_OK the Node stays open.
    virtual aoahid_result close_node(Profile profile) noexcept = 0;

    // Applies one script row in memory only; the caller has checked that the
    // profile is present. Positions are scaled from `space` onto the surface of
    // the profile they are for.
    virtual aoahid_result apply(const EventPayload& payload, Space space, Space touch, Space pen,
                                Space digitizer) = 0;
    virtual aoahid_result scroll(int32_t wheel) = 0;
    virtual aoahid_result toggle(uint16_t usage, bool down) = 0;
    virtual aoahid_result battery_update(Profile profile, int32_t level) = 0;

    // Sends the Node's pending report without waiting, and waits for it.
    virtual aoahid_result submit(Profile profile, uint32_t timeout_ms) = 0;
    virtual aoahid_result submit_blocking(Profile profile, uint32_t timeout_ms) = 0;

    // The sentence for a result this device just returned (call it right after,
    // on the same thread: it reads that library's last diagnostic).
    [[nodiscard]] std::string explain(aoahid_result result) const {
        return explain_result(link(), result);
    }

    // Serves the phone's ADB interface on 127.0.0.1:`port` (aoahid_adb_proxy)
    // so `adb connect` works while this program holds the USB device. Only a
    // libaoahid device has an ADB interface to hold; a libadbhid device is
    // already reached through adb. Call it after every open_node(), with no adb
    // server holding the interface. Returns aoahid_adb_proxy_start()'s code
    // (AOAHID_ADB_PROXY_*): 0 on success; describe it with
    // explain_adb_bridge_error().
    virtual int start_adb_bridge(uint16_t port) noexcept;
    virtual void stop_adb_bridge() noexcept {}
    // The port the bridge listens on, or 0 when it is not running.
    [[nodiscard]] uint16_t adb_port() const noexcept { return adb_port_; }

    [[nodiscard]] bool has(Profile profile) const noexcept {
        return (profile_mask_ & profile_bit(profile)) != 0U;
    }
    [[nodiscard]] uint32_t profile_mask() const noexcept { return profile_mask_; }
    [[nodiscard]] const std::string& label() const noexcept { return label_; }

  protected:
    uint16_t adb_port_{};
    uint32_t profile_mask_{};
    std::string label_;
};

// Opens a Device on the phone `selected` names. On failure the result says why
// (read the explanation with explain_result(link, result) at once) and the
// pointer is null. `selected` is borrowed for the call only.
std::unique_ptr<Device> open_aoa_device(const Context& context, const aoahid_device_info* selected,
                                        aoahid_result& result);
std::unique_ptr<Device> open_adb_device(const AdbContext& context,
                                        const adbhid_device_info* selected,
                                        const UhidDevice& options, aoahid_result& result);

// Human-readable "product (vid:pid) serial" used by the picker and the error
// summary. Safe against null strings in aoahid_device_info.
std::string device_label(const aoahid_device_info* info);
// The same for a phone found through adb: "model  serial  (adb)".
std::string device_label(const adbhid_device_info* info);

// A sentence for a nonzero Device::start_adb_bridge() result.
std::string explain_adb_bridge_error(int code, uint16_t port);
// Whether that result is the proxy's AOAHID_ADB_PROXY_ERR_INTERFACE: the
// phone's ADB interface could not be claimed.
[[nodiscard]] bool adb_bridge_interface_unavailable(int code) noexcept;

} // namespace aoap
