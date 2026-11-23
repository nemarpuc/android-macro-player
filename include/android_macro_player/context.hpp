// SPDX-License-Identifier: MIT
#pragma once

#include <adbhid.h>
#include <aoahid.h>

#include <cstdint>
#include <string>

#include "api.hpp"

namespace aoap {

// Formats the calling thread's last libaoahid diagnostic. The returned string
// owns its bytes, because aoahid_result_name() is itself a public call and
// would replace the borrowed field/reason pointers.
std::string describe_error(aoahid_result result);

// A plain-language sentence for `result`, followed by describe_error() in
// parentheses for diagnosis. Call it right after the failing libaoahid call.
std::string explain_error(aoahid_result result);

// The same two functions for a result of libadbhid (adbhid_last_error()).
std::string describe_adb_error(aoahid_result result);
std::string explain_adb_error(aoahid_result result);

// explain_error() or explain_adb_error(), by the library the failing call was
// made on. Call it right after that call, on the same thread.
std::string explain_result(Link link, aoahid_result result);

// RAII wrapper around adbhid_context: the connection settings of the adb
// server, with libadbhid's own event thread.
class AdbContext {
  public:
    AdbContext() noexcept = default;
    ~AdbContext();

    AdbContext(const AdbContext&) = delete;
    AdbContext& operator=(const AdbContext&) = delete;
    AdbContext(AdbContext&& other) noexcept;
    AdbContext& operator=(AdbContext&& other) noexcept;

    // The adb server is not started here; `host` and `port` say where it listens.
    aoahid_result create(const std::string& host, uint16_t port) noexcept;
    void destroy() noexcept;

    [[nodiscard]] adbhid_context* native_handle() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

  private:
    adbhid_context* handle_{};
};

// RAII wrapper around aoahid_context. Always created with
// AOAHID_EVENT_INTERNAL_THREAD: this project hangs multiple Devices off one
// Context and lets libaoahid's own event thread drive completion, instead of
// the application running its own poll loop across several devices.
//
// libaoahid still requires the application to serialize every call that
// touches one Context, so all state mutation and submission happens on the
// single playback thread; see libaoahid's docs/API.md "Threading domains".
class Context {
  public:
    Context() noexcept = default;
    ~Context();

    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    Context(Context&& other) noexcept;
    Context& operator=(Context&& other) noexcept;

    aoahid_result create() noexcept;
    void destroy() noexcept;

    [[nodiscard]] aoahid_context* native_handle() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

  private:
    static constexpr uint32_t destroy_timeout_ms = 3000U;

    aoahid_context* handle_{};
};

} // namespace aoap
