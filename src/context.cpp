// SPDX-License-Identifier: MIT
#include "android_macro_player/context.hpp"
#include "android_macro_player/waits.hpp"

#include <string_view>
#include <utility>

namespace aoap {

std::string describe_error(const aoahid_result result) {
    const aoahid_error_detail* detail = aoahid_last_error();
    // Copy both borrowed strings before aoahid_result_name() replaces them.
    const std::string field =
        detail != nullptr && detail->field != nullptr ? detail->field : "no field";
    const std::string reason =
        detail != nullptr && detail->reason != nullptr ? detail->reason : "no detail";
    std::string text = aoahid_result_name(result);
    text += " (";
    text += field;
    text += ": ";
    text += reason;
    text += ')';
    return text;
}

namespace {

const char* plain_reason(const aoahid_result result) noexcept {
    switch (result) {
    case AOAHID_OK:
        return "No error";
    case AOAHID_ERR_PARAM:
        return "A value was rejected as invalid";
    case AOAHID_ERR_UNSET_FIELD:
        return "A required setting is missing";
    case AOAHID_ERR_UNSUPPORTED:
        return "The device does not support this";
    case AOAHID_ERR_NOT_AOA:
        return "The device does not support Android Open Accessory (AOA)";
    case AOAHID_ERR_ACCESS:
#ifdef _WIN32
        return "Access to the USB device was denied. Another program, such as the adb server, "
               "may have it open, or the device needs a driver libusb can open, such as WinUSB "
               "(see Troubleshooting in README.md)";
#else
        return "Access to the USB device was denied. Install udev/51-aoahid.rules and replug "
               "the device";
#endif
    case AOAHID_ERR_BUSY:
        return "The device is busy or held by another program, such as the adb server";
    case AOAHID_ERR_NO_DEVICE:
        return "The device is no longer connected";
    case AOAHID_ERR_STALL:
        return "The device refused the request";
    case AOAHID_ERR_TIMEOUT:
        return "The device did not respond in time";
    case AOAHID_ERR_SHORT_TRANSFER:
        return "A USB transfer was cut short";
    case AOAHID_ERR_DESCRIPTOR_REJECTED:
        return "Android rejected the HID description of this profile";
    case AOAHID_ERR_IO:
        return "USB communication failed; check the cable and the port";
    case AOAHID_ERR_OVERFLOW:
        return "A limit was exceeded";
    case AOAHID_CLOSE_PENDING:
        return "The device is still closing";
    case AOAHID_ERR_INTERNAL:
    default:
        return "Internal error in libaoahid";
    }
}

} // namespace

std::string describe_adb_error(const aoahid_result result) {
    const adbhid_error_detail* detail = adbhid_last_error();
    const std::string field =
        detail != nullptr && detail->field != nullptr ? detail->field : "no field";
    const std::string reason =
        detail != nullptr && detail->reason != nullptr ? detail->reason : "no detail";
    const int32_t status = detail != nullptr ? detail->transport_status : 0;
    std::string text = adbhid_result_name(result);
    text += " (";
    text += field;
    text += ": ";
    text += reason;
    if (status != 0) {
        text += ", status ";
        text += std::to_string(status);
    }
    text += ')';
    return text;
}

namespace {

const char* plain_adb_reason(const aoahid_result result) noexcept {
    if (result == result_no_server)
        return "The adb server is not running. Start it with `adb start-server`";
    if (result == result_unauthorized)
        return "The phone has not accepted this computer's adb key. Unlock the phone and "
               "allow USB debugging";
    if (result == result_no_uhid)
        return "The phone does not let the adb shell user open /dev/uhid";
    if (result == result_agent_exec)
        return "The agent could not be put on the phone or started; check the agent directory";
    if (result == result_agent_version)
        return "The agent on the phone speaks another version than this library";
    if (result == result_protocol)
        return "The adb server or the agent sent something invalid";
    switch (result) {
    case AOAHID_ERR_PARAM:
        return "A value was rejected as invalid";
    case AOAHID_ERR_UNSET_FIELD:
        return "A required setting is missing";
    case AOAHID_ERR_UNSUPPORTED:
        return "The phone or the adb connection does not support this";
    case AOAHID_ERR_BUSY:
        return "A report or a registration is still in progress";
    case AOAHID_ERR_NO_DEVICE:
        return "The phone is no longer connected through adb";
    case AOAHID_ERR_STALL:
        return "The phone refused the request";
    case AOAHID_ERR_TIMEOUT:
        return "The phone did not respond in time";
    case AOAHID_ERR_IO:
        return "The adb connection failed";
    case AOAHID_ERR_OVERFLOW:
        return "A limit was exceeded";
    case AOAHID_CLOSE_PENDING:
        return "The device is still closing";
    default:
        return "Internal error in libadbhid";
    }
}

} // namespace

std::string explain_adb_error(const aoahid_result result) {
    const std::string detail = describe_adb_error(result);
    std::string text = plain_adb_reason(result);
    text += " (";
    text += detail;
    text += ')';
    return text;
}

std::string explain_result(const Link link, const aoahid_result result) {
    return link == Link::adb ? explain_adb_error(result) : explain_error(result);
}

std::string explain_error(const aoahid_result result) {
    // describe_error() reads the thread's last diagnostic, so it goes first.
    const std::string detail = describe_error(result);
    std::string text = plain_reason(result);
    text += " (";
    text += detail;
    text += ')';
    return text;
}

AdbContext::~AdbContext() { destroy(); }

AdbContext::AdbContext(AdbContext&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)) {}

AdbContext& AdbContext::operator=(AdbContext&& other) noexcept {
    if (this != &other) {
        destroy();
        handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
}

aoahid_result AdbContext::create(const std::string& host, const uint16_t port) noexcept {
    destroy();
    adbhid_context_options options{};
    adbhid_context_options_init(&options);
    options.event_mode = ADBHID_EVENT_INTERNAL_THREAD;
    options.log_level = ADBHID_LOG_DISABLED;
    options.server_host = host.c_str();
    options.server_port = port;
    return static_cast<aoahid_result>(adbhid_context_create(&options, &handle_));
}

void AdbContext::destroy() noexcept {
    if (handle_ == nullptr)
        return;
    adbhid_result result = adbhid_context_destroy_blocking(handle_, waits::control_ms,
                                                           waits::drain_ms, 3000U);
    if (result == ADBHID_ERR_TIMEOUT) {
        const adbhid_error_detail* detail = adbhid_last_error();
        const bool retained = detail != nullptr && detail->field != nullptr &&
                              std::string_view(detail->field) == "context.destroy";
        if (retained)
            result = adbhid_context_destroy_blocking(handle_, waits::control_ms, waits::drain_ms,
                                                     3000U);
    }
    static_cast<void>(result);
    handle_ = nullptr;
}

Context::~Context() { destroy(); }

Context::Context(Context&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}

Context& Context::operator=(Context&& other) noexcept {
    if (this != &other) {
        destroy();
        handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
}

aoahid_result Context::create() noexcept {
    destroy();
    aoahid_context_options options{};
    options.struct_size = static_cast<uint32_t>(sizeof(options));
    options.event_mode = AOAHID_EVENT_INTERNAL_THREAD;
    options.log_level = AOAHID_LOG_DISABLED;
    options.log_sink = nullptr;
    options.log_user = nullptr;
    return aoahid_context_create(&options, &handle_);
}

void Context::destroy() noexcept {
    if (handle_ == nullptr)
        return;
    // Only a deadline-expired AOAHID_ERR_TIMEOUT retains ownership; every
    // other result consumes the Context and invalidates the pointer.
    aoahid_result result = aoahid_context_destroy_blocking(handle_, waits::control_ms,
                                                           waits::drain_ms, destroy_timeout_ms);
    if (result == AOAHID_ERR_TIMEOUT) {
        const aoahid_error_detail* detail = aoahid_last_error();
        const bool retained = detail != nullptr && detail->field != nullptr &&
                              std::string_view(detail->field) == "context.destroy";
        if (retained)
            result = aoahid_context_destroy_blocking(handle_, waits::control_ms, waits::drain_ms,
                                                     destroy_timeout_ms);
    }
    static_cast<void>(result);
    handle_ = nullptr;
}

} // namespace aoap
