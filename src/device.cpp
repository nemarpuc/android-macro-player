// SPDX-License-Identifier: MIT
#include "android_macro_player/device.hpp"

#include "android_macro_player/context.hpp"
#include "android_macro_player/waits.hpp"

#include <aoahid_adb_proxy.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace aoap {
namespace {

// Reports in flight that one libaoahid Device shares between its Nodes. Each
// Node reserves one slot (make_node_placement), so this is also the room the
// Nodes leave for continuation reports.
constexpr uint32_t pool_slots = 8U;

aoahid_device_options make_aoa_device_options() noexcept {
    aoahid_device_options options{};
    aoahid_device_options_init(&options); // the Linux HID limits of libaoahid's docs/LIMITS.md
    options.transfer_pool_slots = pool_slots;
    // The specs this player builds are fixed and already range-checked by the
    // profile factories, so the second wire-image scan is not run per report.
    options.validate_reports = 0U;
    return options;
}

adbhid_device_options make_adb_device_options(const UhidDevice& setup) noexcept {
    adbhid_device_options options{};
    adbhid_device_options_init(&options);
    options.agent_directory = setup.agent_directory.c_str();
    options.connect_timeout_ms = setup.connect_timeout_ms;
    options.maximum_report_bytes = setup.maximum_report_bytes;
    options.validate_reports = setup.validate_reports ? 1U : 0U;
    options.linux_hid.descriptor_bytes = setup.descriptor_bytes;
    options.linux_hid.fields_per_report = setup.fields_per_report;
    options.linux_hid.global_stack_depth = setup.global_stack_depth;
    options.linux_hid.report_size_bits = setup.report_size_bits;
    options.linux_hid.usages = setup.usages;
    options.linux_hid.report_data_bits = setup.report_data_bits;
    return options;
}

// Each profile is a registration of its own, so the phone has one HID device
// per profile and a profile can be added or removed on its own. `rules` backs
// the placement's control rules and must outlive the call.
template <class Api>
typename Api::node_placement make_node_placement(const Profile profile, const ProfileSetup& setup,
                                                 std::vector<adbhid_control_rule>& rules) {
    typename Api::node_placement placement{};
    placement.struct_size = static_cast<uint32_t>(sizeof(placement));
    placement.registration = static_cast<uint32_t>(profile) + 1U;
    if constexpr (Api::link == Link::aoa) {
        static_cast<void>(setup);
        static_cast<void>(rules);
        // A Node has one report in flight, so one reserved slot removes pool
        // contention between the profiles sharing this Device.
        placement.reserve_slot = 1U;
    } else {
        const UhidProfile& uhid = setup.uhid.profiles[static_cast<size_t>(profile)];
        placement.identity.name = uhid.identity.name.c_str();
        placement.identity.phys = uhid.identity.phys.empty() ? nullptr : uhid.identity.phys.c_str();
        placement.identity.uniq = uhid.identity.uniq.empty() ? nullptr : uhid.identity.uniq.c_str();
        placement.identity.bus = uhid.identity.bus;
        placement.identity.vendor = uhid.identity.vendor;
        placement.identity.product = uhid.identity.product;
        placement.identity.version = uhid.identity.version;
        placement.identity.country = uhid.identity.country;
        rules.clear();
        rules.reserve(uhid.rules.size());
        for (const UhidRule& rule : uhid.rules) {
            adbhid_control_rule converted{};
            converted.direction = static_cast<adbhid_control_direction>(rule.direction);
            converted.match_report_type = rule.match_report_type ? 1U : 0U;
            converted.report_type = static_cast<adbhid_report_type>(
                rule.match_report_type ? rule.report_type : 0U);
            converted.match_report_id = rule.match_report_id ? 1U : 0U;
            converted.report_id = rule.match_report_id ? rule.report_id : 0U;
            converted.action = static_cast<adbhid_control_rule_action>(rule.action);
            converted.timeout_ms = rule.timeout_ms;
            converted.when_late = static_cast<adbhid_control_action>(rule.when_late);
            converted.data = rule.bytes.empty() ? nullptr : rule.bytes.data();
            converted.length = rule.bytes.size();
            rules.push_back(converted);
        }
        placement.rule_count = rules.size();
        placement.rules = rules.empty() ? nullptr : rules.data();
    }
    return placement;
}

template <class Api> typename Api::commit_timeouts make_commit_timeouts() noexcept {
    typename Api::commit_timeouts timeouts{};
    timeouts.struct_size = static_cast<uint32_t>(sizeof(timeouts));
    timeouts.control_timeout_ms = waits::control_ms;
    timeouts.drain_timeout_ms = waits::drain_ms;
    return timeouts;
}

// The pen and the digitizer take samples with the same fields (`Out` is the
// one of the profile); `surface` is the one of the profile the sample is for.
template <typename Out, typename Sample>
Out stylus_sample(const Sample& value, const Space space, const Space surface) {
    Out sample{};
    sample.in_range = value.in_range ? 1U : 0U;
    sample.tip = value.tip ? 1U : 0U;
    sample.x = value.x;
    sample.y = value.y;
    if (space.width > 0 && space != surface) {
        sample.x = scale_coordinate(sample.x, space.width, surface.width);
        sample.y = scale_coordinate(sample.y, space.height, surface.height);
    }
    sample.pressure = value.pressure;
    return sample;
}

// The Device of one library. Everything that differs between the two (how it is
// opened, what a placement holds, the ADB Bridge) is behind `Api::link`.
template <class Api> class BasicDevice final : public Device {
  public:
    BasicDevice(typename Api::device* handle, std::string label) noexcept : handle_(handle) {
        label_ = std::move(label);
    }
    ~BasicDevice() override { close(); }

    [[nodiscard]] Link link() const noexcept override { return Api::link; }

    void close() noexcept override {
        stop_adb_bridge();
        // device_close consumes the Device and every child Node, so the Nodes
        // are not closed here.
        if (handle_ != nullptr)
            static_cast<void>(Api::device_close(handle_, waits::control_ms, waits::drain_ms));
        handle_ = nullptr;
        nodes_.fill(nullptr);
        raw_touch_.reset();
        profile_mask_ = 0U;
    }

    aoahid_result open_node(const Profile profile, const ProfileSetup& setup,
                            std::string& error) override {
        const size_t index = static_cast<size_t>(profile);
        if (handle_ == nullptr || nodes_[index] != nullptr)
            return AOAHID_ERR_PARAM;
        if constexpr (Api::link == Link::adb) {
            const std::string problem = uhid_profile_problem(setup.uhid.profiles[index]);
            if (!problem.empty()) {
                error = "The uhid settings of the " + describe_profiles(profile_bit(profile)) +
                        " were rejected. " + problem;
                return AOAHID_ERR_PARAM;
            }
        }
        typename Api::spec* spec = nullptr;
        if (!build_spec<Api>(profile, setup, spec, error))
            return AOAHID_ERR_PARAM;
        std::vector<adbhid_control_rule> rules;
        const auto placement = make_node_placement<Api>(profile, setup, rules);
        const auto timeouts = make_commit_timeouts<Api>();
        typename Api::node* opened = nullptr;
        const aoahid_result result =
            Api::node_open(handle_, spec, &placement, &timeouts, &opened);
        Api::spec_release(spec);
        if (result != AOAHID_OK) {
            error = "Could not register the " + describe_profiles(profile_bit(profile)) + " on " +
                    label_ + ". " + explain(result);
            return result;
        }
        nodes_[index] = opened;
        profile_mask_ |= profile_bit(profile);
        if (profile == Profile::touch) {
            setup_touch_size_ = setup.touch.contact_size_maximum > 0 ? setup.touch.contact_size : 0U;
            raw_touch_.reset();
            if (setup.touch.raw)
                raw_touch_ = std::make_unique<RawTouch>(spec_detail::raw_layout(setup.touch),
                                                         setup.touch.contact_size);
        }
        return AOAHID_OK;
    }

    aoahid_result close_node(const Profile profile) noexcept override {
        const size_t index = static_cast<size_t>(profile);
        if (nodes_[index] == nullptr)
            return AOAHID_OK;
        const auto timeouts = make_commit_timeouts<Api>();
        const aoahid_result closed = Api::node_close(nodes_[index], &timeouts);
        // Every result but these consumed the Node, an error included.
        if (closed != AOAHID_ERR_PARAM && closed != AOAHID_ERR_UNSET_FIELD &&
            closed != AOAHID_CLOSE_PENDING) {
            nodes_[index] = nullptr;
            if (profile == Profile::touch)
                raw_touch_.reset();
            profile_mask_ &= ~profile_bit(profile);
        }
        return closed;
    }

    aoahid_result apply(const EventPayload& payload, const Space space, const Space touch,
                        const Space pen, const Space digitizer) override {
        return std::visit(
            [&](const auto& value) -> aoahid_result {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, TouchEvent>) {
                    int32_t x = value.x;
                    int32_t y = value.y;
                    if (space.width > 0 && space != touch) {
                        x = scale_coordinate(x, space.width, touch.width);
                        y = scale_coordinate(y, space.height, touch.height);
                    }
                    if (raw_touch_)
                        return raw_contact(value.finger_id, value.state, x, y);
                    typename Api::touchscreen_extra extra{};
                    const bool sized = setup_touch_size_ > 0;
                    if (sized) {
                        extra.width = static_cast<int32_t>(setup_touch_size_);
                        extra.height = static_cast<int32_t>(setup_touch_size_);
                    }
                    return Api::touchscreen_contact(node(Profile::touch),
                                                    static_cast<uint32_t>(value.finger_id),
                                                    value.state, x, y, sized ? &extra : nullptr);
                } else if constexpr (std::is_same_v<T, MouseMove>) {
                    return Api::mouse_move(node(Profile::mouse), value.dx, value.dy);
                } else if constexpr (std::is_same_v<T, MouseButton>) {
                    // Both the CSV column and mouse_button are one-based.
                    return Api::mouse_button(node(Profile::mouse), value.button, value.pressed);
                } else if constexpr (std::is_same_v<T, KeyEvent>) {
                    return Api::keyboard_key(node(Profile::key), value.usage, value.down);
                } else if constexpr (std::is_same_v<T, GamepadButton>) {
                    return Api::gamepad_button(node(Profile::gamepad), value.button,
                                               value.pressed);
                } else if constexpr (std::is_same_v<T, GamepadAxis>) {
                    return Api::gamepad_axis(node(Profile::gamepad), value.axis_index,
                                             value.value);
                } else if constexpr (std::is_same_v<T, GamepadDpad>) {
                    return Api::gamepad_dpad(node(Profile::gamepad), value.up, value.down,
                                             value.right, value.left);
                } else if constexpr (std::is_same_v<T, MediaKey>) {
                    // Each Consumer usage has its own bit; a release of a usage
                    // that is not held changes nothing.
                    return Api::toggle_usage(node(Profile::toggle), value.usage, value.down);
                } else if constexpr (std::is_same_v<T, PenSample>) {
                    const auto sample =
                        stylus_sample<typename Api::pen_sample>(value, space, pen);
                    return Api::pen_update(node(Profile::pen), &sample);
                } else {
                    const auto sample =
                        stylus_sample<typename Api::digitizer_sample>(value, space, digitizer);
                    return Api::digitizer_update(node(Profile::digitizer), &sample);
                }
            },
            payload);
    }

    aoahid_result scroll(const int32_t wheel) override {
        return Api::mouse_scroll(node(Profile::mouse), wheel, 0);
    }

    aoahid_result toggle(const uint16_t usage, const bool down) override {
        return Api::toggle_usage(node(Profile::toggle), usage, down);
    }

    aoahid_result battery_update(const Profile profile, const int32_t level) override {
        return Api::battery_update(node(profile), level);
    }

    aoahid_result submit(const Profile profile, const uint32_t timeout_ms) override {
        if (profile == Profile::touch && raw_touch_)
            return raw_send(timeout_ms, false);
        return Api::node_submit(node(profile), timeout_ms);
    }

    aoahid_result submit_blocking(const Profile profile, const uint32_t timeout_ms) override {
        if (profile == Profile::touch && raw_touch_)
            return raw_send(timeout_ms, true);
        return Api::node_submit_blocking(node(profile), timeout_ms);
    }

    int start_adb_bridge(const uint16_t port) noexcept override {
        if constexpr (Api::link == Link::aoa) {
            if (handle_ == nullptr || adb_bridge_ != nullptr)
                return AOAHID_ADB_PROXY_ERR_ARGUMENT;
            const int result = aoahid_adb_proxy_start(handle_, port, waits::drain_ms, &adb_bridge_);
            if (result == AOAHID_ADB_PROXY_OK)
                adb_port_ = port;
            else
                adb_bridge_ = nullptr;
            return result;
        } else {
            static_cast<void>(port);
            return Device::start_adb_bridge(port);
        }
    }

    void stop_adb_bridge() noexcept override {
        if constexpr (Api::link == Link::aoa) {
            // Joins the proxy threads and closes its Channel; neither may
            // overlap aoahid_device_close.
            if (adb_bridge_ != nullptr)
                aoahid_adb_proxy_stop(adb_bridge_, waits::drain_ms);
            adb_bridge_ = nullptr;
            adb_port_ = 0U;
        }
    }

  private:
    // A raw touchscreen keeps its contacts here; the report goes out in submit.
    aoahid_result raw_contact(const int finger, const bool down, const int32_t x, const int32_t y) {
        switch (raw_touch_->contact(static_cast<uint32_t>(finger), down, x, y)) {
        case RawTouch::Status::ok:
            return Api::ok;
        case RawTouch::Status::busy:
            return Api::err_busy;
        case RawTouch::Status::overflow:
            return Api::err_overflow;
        default:
            return Api::err_param;
        }
    }

    // Sends the report when a contact changed. `wait` retries while the
    // previous report is still in flight, until timeout_ms has passed.
    aoahid_result raw_send(const uint32_t timeout_ms, const bool wait) {
        if (!raw_touch_->pending())
            return Api::ok;
        std::array<uint8_t, 4096> report{};
        const size_t length = raw_touch_->build(report.data());
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        for (;;) {
            const aoahid_result result = static_cast<aoahid_result>(
                Api::raw_submit(node(Profile::touch), report.data(), length, timeout_ms));
            if (result == Api::ok) {
                raw_touch_->sent();
                return result;
            }
            if (!wait || result != Api::err_busy || std::chrono::steady_clock::now() >= deadline)
                return result;
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }

    [[nodiscard]] typename Api::node* node(const Profile profile) const noexcept {
        return nodes_[static_cast<size_t>(profile)];
    }

    typename Api::device* handle_{};
    std::array<typename Api::node*, profile_count> nodes_{};
    uint32_t setup_touch_size_{}; // contact size sent with every touch; 0 = not declared
    std::unique_ptr<RawTouch> raw_touch_; // set when the touch profile is raw
    // Only a libaoahid device has one; the type is the proxy's opaque handle.
    std::conditional_t<Api::link == Link::aoa, aoahid_adb_proxy_context*, std::nullptr_t>
        adb_bridge_{};
};

} // namespace

int Device::start_adb_bridge(const uint16_t) noexcept { return AOAHID_ADB_PROXY_ERR_ARGUMENT; }

const char* profile_name(const Profile profile) noexcept {
    switch (profile) {
    case Profile::touch:
        return "touch";
    case Profile::mouse:
        return "mouse";
    case Profile::key:
        return "key";
    case Profile::gamepad:
        return "gamepad";
    case Profile::pen:
        return "pen";
    case Profile::digitizer:
        return "digitizer";
    case Profile::toggle:
        return "toggle";
    default:
        return "unknown";
    }
}

const char* profile_title(const Profile profile) noexcept {
    switch (profile) {
    case Profile::touch:
        return "Touchscreen";
    case Profile::mouse:
        return "Mouse";
    case Profile::key:
        return "Keyboard";
    case Profile::gamepad:
        return "Gamepad";
    case Profile::pen:
        return "Pen";
    case Profile::digitizer:
        return "Digitizer";
    case Profile::toggle:
        return "Toggle Controls";
    default:
        return "Unknown";
    }
}

std::string describe_profiles(const uint32_t mask) {
    std::vector<std::string> names;
    for (size_t index = 0; index < profile_count; ++index) {
        if ((mask & (uint32_t{1} << index)) == 0U)
            continue;
        std::string name = profile_title(static_cast<Profile>(index));
        for (char& c : name)
            c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        names.push_back(std::move(name));
    }
    std::string text;
    for (size_t index = 0; index < names.size(); ++index) {
        if (index != 0)
            text += index + 1 == names.size() ? " and " : ", ";
        text += names[index];
    }
    return text.empty() ? std::string("no profile") : text;
}

std::string device_label(const aoahid_device_info* info) {
    if (info == nullptr)
        return "(unknown device)";
    char identity[32];
    std::snprintf(identity, sizeof identity, "%04x:%04x", static_cast<unsigned>(info->vendor_id),
                  static_cast<unsigned>(info->product_id));
    std::string text = info->product != nullptr && info->product[0] != '\0' ? info->product
                                                                            : "(no product name)";
    text += "  ";
    text += identity;
    text += "  ";
    text += info->serial != nullptr && info->serial[0] != '\0' ? info->serial : "(no serial)";
    return text;
}


std::string device_label(const adbhid_device_info* info) {
    if (info == nullptr)
        return "(unknown device)";
    const auto text_of = [](const char* value) {
        return value != nullptr && value[0] != '\0' ? std::string(value) : std::string();
    };
    std::string model = text_of(info->model);
    if (model.empty())
        model = text_of(info->product);
    if (model.empty())
        model = "(no model name)";
    std::string serial = text_of(info->serial);
    return model + "  " + (serial.empty() ? std::string("(no serial)") : serial) + "  (adb)";
}

std::string explain_adb_bridge_error(const int code, const uint16_t port) {
    const std::string at = "127.0.0.1:" + std::to_string(port);
    switch (code) {
    case AOAHID_ADB_PROXY_ERR_INTERFACE: {
        // The proxy makes no libaoahid call after a failed aoahid_channel_open,
        // so this thread's last diagnostic is that failure.
        const aoahid_error_detail* detail = aoahid_last_error();
        const aoahid_result result = static_cast<aoahid_result>(detail->code);
        const char* hint =
            ". USB debugging may be off, or another program holds the interface";
#ifdef _WIN32
        // LIBUSB_ERROR_NOT_SUPPORTED: libusb cannot use the interface's driver.
        if (detail->transport_status == -12)
            hint = ". The phone's adb interface needs a driver libusb can use, such as WinUSB "
                   "(see Troubleshooting in README.md)";
#endif
        const std::string usb_status = std::to_string(detail->transport_status);
        return "the phone's ADB interface could not be opened: " + describe_error(result) +
               ", libusb status " + usb_status + hint;
    }
    case AOAHID_ADB_PROXY_ERR_BIND:
        return "port " + std::to_string(port) + " is already in use; choose another port";
    case AOAHID_ADB_PROXY_ERR_SOCKET:
    case AOAHID_ADB_PROXY_ERR_LISTEN:
        return "could not listen on " + at;
    case AOAHID_ADB_PROXY_ERR_RESOURCE:
        return "out of memory, or no thread could be started";
    default:
        return "failed (code " + std::to_string(code) + ")";
    }
}

bool adb_bridge_interface_unavailable(const int code) noexcept {
    return code == AOAHID_ADB_PROXY_ERR_INTERFACE;
}


std::unique_ptr<Device> open_aoa_device(const Context& context, const aoahid_device_info* selected,
                                        aoahid_result& result) {
    if (context.native_handle() == nullptr || selected == nullptr) {
        result = AOAHID_ERR_PARAM;
        return nullptr;
    }
    const aoahid_device_options options = make_aoa_device_options();
    aoahid_device* handle = nullptr;
    result = aoahid_device_open(context.native_handle(), selected, &options, &handle);
    if (result != AOAHID_OK)
        return nullptr;
    return std::make_unique<BasicDevice<AoaApi>>(handle, device_label(selected));
}

std::unique_ptr<Device> open_adb_device(const AdbContext& context,
                                        const adbhid_device_info* selected,
                                        const UhidDevice& options, aoahid_result& result) {
    if (context.native_handle() == nullptr || selected == nullptr) {
        result = AOAHID_ERR_PARAM;
        return nullptr;
    }
    const adbhid_device_options native = make_adb_device_options(options);
    adbhid_device* handle = nullptr;
    result = static_cast<aoahid_result>(
        adbhid_device_open(context.native_handle(), selected, &native, &handle));
    if (result != AOAHID_OK)
        return nullptr;
    return std::make_unique<BasicDevice<AdbApi>>(handle, device_label(selected));
}

} // namespace aoap
