// SPDX-License-Identifier: MIT
#include "android_macro_player/device_group.hpp"

#include "android_macro_player/timing.hpp"
#include "android_macro_player/waits.hpp"

#include <iterator>
#include <type_traits>
#include <utility>

namespace aoap {

Profile profile_of(const EventPayload& payload) noexcept {
    return std::visit(
        [](const auto& value) noexcept {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, TouchEvent>)
                return Profile::touch;
            else if constexpr (std::is_same_v<T, MouseMove> || std::is_same_v<T, MouseButton>)
                return Profile::mouse;
            else if constexpr (std::is_same_v<T, KeyEvent>)
                return Profile::key;
            else if constexpr (std::is_same_v<T, PenSample>)
                return Profile::pen;
            else if constexpr (std::is_same_v<T, DigitizerSample>)
                return Profile::digitizer;
            else if constexpr (std::is_same_v<T, MediaKey>)
                return Profile::toggle;
            else
                return Profile::gamepad;
        },
        payload);
}

DeviceGroup::~DeviceGroup() { reset(); }

void DeviceGroup::add_device(std::unique_ptr<Device> device, std::string key,
                             const ProfileSetup& setup) {
    auto slot = std::make_unique<Slot>();
    slot->label = device->label();
    slot->key = std::move(key);
    slot->setup = setup;
    slot->battery_sent.fill(INT32_MIN);
    set_surfaces(*slot);
    slot->adb_port.store(device->adb_port(), std::memory_order_relaxed);
    slot->profiles.store(device->profile_mask(), std::memory_order_relaxed);
    slot->device = std::move(device);
    {
        const std::lock_guard lock(mutex_);
        slots_.push_back(std::move(slot));
    }
    active_count_.fetch_add(1, std::memory_order_relaxed);
    refresh_mask();
}

void DeviceGroup::set_surfaces(Slot& slot) noexcept {
    slot.touch = {slot.setup.touch.width, slot.setup.touch.height};
    slot.pen = {slot.setup.pen.width, slot.setup.pen.height};
    slot.digitizer = {slot.setup.digitizer.width, slot.setup.digitizer.height};
}

void DeviceGroup::refresh_mask() noexcept {
    uint32_t mask = 0;
    for (const std::unique_ptr<Slot>& slot : slots_) {
        if (slot->active.load(std::memory_order_relaxed))
            mask |= slot->profiles.load(std::memory_order_relaxed);
    }
    profile_mask_.store(mask, std::memory_order_relaxed);
}

void DeviceGroup::reset() noexcept {
    std::vector<std::unique_ptr<Slot>> closing;
    {
        const std::lock_guard lock(mutex_);
        closing.swap(slots_);
        profile_mask_.store(0U, std::memory_order_relaxed);
        active_count_.store(0U, std::memory_order_relaxed);
    }
    dirty_mask_ = 0U;
    rejected_rows_ = 0U;
    rejection_detail_.clear();
    // Closing drains and unregisters, which can block, so it runs without
    // the lock a UI thread may be waiting on in snapshot().
    for (const std::unique_ptr<Slot>& slot : closing)
        slot->device->close();
}

void DeviceGroup::fail(Slot& slot, const aoahid_result result) {
    bump(slot.errors);
    std::string detail = slot.device->explain(result);
    const bool was_active = slot.active.exchange(false, std::memory_order_relaxed);
    {
        const std::lock_guard lock(mutex_);
        slot.last_error = detail;
    }
    if (!was_active)
        return;
    active_count_.fetch_sub(1, std::memory_order_relaxed);
    slot.device->close();
    slot.adb_port.store(0U, std::memory_order_relaxed);
    slot.profiles.store(0U, std::memory_order_relaxed);
    refresh_mask();
    if (sink_ == nullptr)
        return;
    if (result == AOAHID_ERR_STALL) {
        // A STALL is the phone refusing the report, not silence. Right after
        // connecting it usually means Android is still registering the HID.
        sink_->message(Severity::warning,
                       slot.label + " refused a report and was dropped. Right after connecting, "
                                    "Android may still be registering the device; start input "
                                    "about 100 ms after connecting. " +
                           detail);
    } else {
        sink_->message(Severity::warning,
                       slot.label + " stopped responding and was dropped. " + detail);
    }
}

// Runs `mutate_one` on every active device that has `profile`. See apply()
// for the results.
template <typename Mutate>
aoahid_result DeviceGroup::broadcast(const Profile profile, Mutate&& mutate_one) {
    bool present = false;
    bool applied = false;
    // Refusals are counted only once the row is known not to be retried.
    Slot* refused[16];
    size_t refused_count = 0;
    for (const std::unique_ptr<Slot>& slot : slots_) {
        if (!slot->active.load(std::memory_order_relaxed) || !slot->device->has(profile))
            continue;
        present = true;
        const aoahid_result result = mutate_one(*slot);
        if (result == AOAHID_OK) {
            applied = true;
            continue;
        }
        if (result == AOAHID_ERR_BUSY) {
            if (!applied) {
                // Nothing has been applied yet, so the caller can flush and
                // retry without leaving the devices in different states.
                return AOAHID_ERR_BUSY;
            }
            // Another device already took this event, so retrying would
            // apply it twice there. This one is just behind on draining its
            // previous report, not unresponsive, so drop the event for it
            // alone instead of disconnecting it.
            continue;
        }
        if (result == AOAHID_ERR_PARAM || result == AOAHID_ERR_OVERFLOW) {
            // Outside what this device's Spec declared (OVERFLOW: more
            // contacts than its slots): a script or settings matter, so the
            // device is kept and skips the row.
            if (refused_count < std::size(refused))
                refused[refused_count++] = slot.get();
            // Explained now: the next call on another device replaces the
            // thread's last diagnostic.
            if (rejection_detail_.empty() && refused_count != 0)
                rejection_detail_ = refused[0]->label + ": " + slot->device->explain(result);
            continue;
        }
        fail(*slot, result);
    }
    for (size_t index = 0; index < refused_count; ++index)
        bump(refused[index]->skipped);
    if (refused_count != 0) {
        ++rejected_rows_;
    }
    if (applied) {
        dirty_mask_ |= profile_bit(profile);
        return AOAHID_OK;
    }
    if (!present)
        return AOAHID_ERR_UNSUPPORTED;
    return refused_count != 0 ? AOAHID_ERR_PARAM : AOAHID_OK;
}

aoahid_result DeviceGroup::apply(const EventPayload& payload, const Space space) {
    return broadcast(profile_of(payload), [&](const Slot& slot) {
        return slot.device->apply(payload, space, slot.touch, slot.pen, slot.digitizer);
    });
}

aoahid_result DeviceGroup::scroll(const int32_t wheel) {
    return broadcast(Profile::mouse, [&](const Slot& slot) {
        return slot.device->scroll(wheel);
    });
}

aoahid_result DeviceGroup::toggle(const uint16_t usage, const uint8_t value) {
    return broadcast(Profile::toggle, [&](const Slot& slot) {
        return slot.device->toggle(usage, value != 0);
    });
}

bool DeviceGroup::flush() {
    if (dirty_mask_ == 0U)
        return false;
    const uint32_t flushed = dirty_mask_;
    dirty_mask_ = 0U;

    for (const std::unique_ptr<Slot>& slot : slots_) {
        if (!slot->active.load(std::memory_order_relaxed))
            continue;
        aoahid_result failure = AOAHID_OK;
        for (size_t profile = 0; profile < profile_count; ++profile) {
            if ((flushed & (uint32_t{1} << profile)) == 0U)
                continue;
            const Profile kind = static_cast<Profile>(profile);
            if (!slot->device->has(kind))
                continue;
            const aoahid_result result = slot->device->submit(kind, waits::send_ms);
            if (result != AOAHID_OK) {
                failure = result;
                break;
            }
        }
        if (failure != AOAHID_OK)
            fail(*slot, failure);
    }

    for (const std::unique_ptr<Slot>& slot : slots_) {
        if (!slot->active.load(std::memory_order_relaxed))
            continue;
        aoahid_result failure = AOAHID_OK;
        bool sent = false;
        for (size_t profile = 0; profile < profile_count; ++profile) {
            if ((flushed & (uint32_t{1} << profile)) == 0U)
                continue;
            const Profile kind = static_cast<Profile>(profile);
            if (!slot->device->has(kind))
                continue;
            // Drains the report queued above, including any continuation
            // fragment the profile still owes.
            const aoahid_result result = slot->device->submit_blocking(kind, drain_deadline_ms);
            if (result != AOAHID_OK) {
                failure = result;
                break;
            }
            sent = true;
        }
        if (failure != AOAHID_OK) {
            fail(*slot, failure);
            continue;
        }
        // A device with none of the flushed profiles was sent nothing.
        if (sent)
            bump(slot->reports);
    }
    return true;
}

uint32_t open_profiles(Device& device, ProfileSetup& setup, std::string& error) {
    uint32_t opened = 0;
    for (size_t index = 0; index < profile_count; ++index) {
        const Profile profile = static_cast<Profile>(index);
        if (!profile_enabled(setup, profile) || device.has(profile))
            continue;
        std::string why;
        if (validate_profile(setup, profile, why) &&
            device.open_node(profile, setup, why) == AOAHID_OK) {
            opened |= profile_bit(profile);
            continue;
        }
        set_profile_enabled(setup, profile, false);
        if (!error.empty())
            error += ' ';
        error += why;
    }
    return opened;
}

uint32_t DeviceGroup::reconfigure(const size_t index, ProfileSetup wanted, std::string& error) {
    error.clear();
    if (index >= slots_.size() || !slots_[index]->active.load(std::memory_order_relaxed)) {
        error = "That device is not connected.";
        return 0U;
    }
    Slot& slot = *slots_[index];
    flush();
    if (!slot.active.load(std::memory_order_relaxed)) {
        error = "That device was dropped.";
        return 0U;
    }
    resolve_pen_surface(wanted);
    // This thread is the only writer of slot.setup, so it reads it unlocked.
    // Settings that cannot be registered are refused before anything is
    // closed, so a mistake never costs a HID that works.
    for (size_t profile = 0; profile < profile_count; ++profile) {
        const Profile kind = static_cast<Profile>(profile);
        if (profile_enabled(wanted, kind) &&
            !(slot.device->has(kind) && same_node(slot.setup, wanted, kind)) &&
            !validate_profile(wanted, kind, error))
            return 0U;
    }
    for (size_t profile = 0; profile < profile_count; ++profile) {
        const Profile kind = static_cast<Profile>(profile);
        if (!slot.device->has(kind) ||
            (profile_enabled(wanted, kind) && same_node(slot.setup, wanted, kind)))
            continue;
        slot.battery_sent[profile] = INT32_MIN;
        const aoahid_result closed = slot.device->close_node(kind);
        if (closed != AOAHID_OK) {
            // The Node is still registered in a state nobody knows.
            fail(slot, closed);
            error = slot.label + " was dropped: its " + describe_profiles(profile_bit(kind)) +
                    " could not be unregistered. " + slot.device->explain(closed);
            return 0U;
        }
    }
    const uint32_t opened = open_profiles(*slot.device, wanted, error);
    {
        const std::lock_guard lock(mutex_);
        slot.setup = wanted;
    }
    set_surfaces(slot);
    slot.profiles.store(slot.device->profile_mask(), std::memory_order_relaxed);
    refresh_mask();
    return opened;
}

void DeviceGroup::send_battery_levels(const size_t index) {
    flush();
    for (size_t at = 0; at < slots_.size(); ++at) {
        Slot& slot = *slots_[at];
        if ((index != SIZE_MAX && at != index) || !slot.active.load(std::memory_order_relaxed))
            continue;
        for (size_t profile = 0; profile < profile_count; ++profile) {
            const Profile kind = static_cast<Profile>(profile);
            const BatterySetup& battery = battery_of(slot.setup, kind);
            if (!slot.device->has(kind) || !battery.enabled || slot.battery_sent[profile] == battery.level)
                continue;
            aoahid_result result = slot.device->battery_update(kind, battery.level);
            // Android may still be registering a HID that was just opened; a
            // refused report stays pending in the Node, so it is sent again.
            for (int attempt = 0; result == AOAHID_OK; ++attempt) {
                result = slot.device->submit_blocking(kind, drain_deadline_ms);
                if (result != AOAHID_ERR_STALL || attempt == 19)
                    break;
                Timing::sleep_ms(10);
                result = AOAHID_OK;
            }
            if (result != AOAHID_OK) {
                fail(slot, result);
                break;
            }
            slot.battery_sent[profile] = battery.level;
            bump(slot.reports);
        }
    }
}

std::vector<DeviceStatus> DeviceGroup::snapshot() const {
    std::vector<DeviceStatus> list;
    const std::lock_guard lock(mutex_);
    list.reserve(slots_.size());
    for (const std::unique_ptr<Slot>& slot : slots_) {
        DeviceStatus status;
        status.label = slot->label;
        status.key = slot->key;
        status.skipped = slot->skipped.load(std::memory_order_relaxed);
        status.profiles = slot->profiles.load(std::memory_order_relaxed);
        status.setup = slot->setup;
        status.reports = slot->reports.load(std::memory_order_relaxed);
        status.errors = slot->errors.load(std::memory_order_relaxed);
        status.active = slot->active.load(std::memory_order_relaxed);
        status.last_error = slot->last_error;
        status.adb_port = slot->adb_port.load(std::memory_order_relaxed);
        status.link = slot->device->link();
        list.push_back(std::move(status));
    }
    return list;
}

int DeviceGroup::start_adb_bridge(const size_t index, const uint16_t port) {
    if (index >= slots_.size() || !slots_[index]->active.load(std::memory_order_relaxed))
        return -1;
    Slot& slot = *slots_[index];
    const int result = slot.device->start_adb_bridge(port);
    slot.adb_port.store(slot.device->adb_port(), std::memory_order_relaxed);
    return result;
}

void DeviceGroup::stop_adb_bridge(const size_t index) noexcept {
    if (index >= slots_.size())
        return;
    Slot& slot = *slots_[index];
    slot.device->stop_adb_bridge();
    slot.adb_port.store(0U, std::memory_order_relaxed);
}

} // namespace aoap
