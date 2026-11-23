// SPDX-License-Identifier: MIT
// Drives a Session through the adb link against a fake adb server (libadbhid's
// tests/fake_adbd/fake_adbd.py, started by run_adb_link_check.py, which also
// reads what the fake agent saw). Prints "OK" and exits 0 when every step
// worked. Usage: adb_link_check <port>
#include "android_macro_player/device_group.hpp"
#include "android_macro_player/session.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

int fail(const char* what, const std::string& detail = {}) {
    std::fprintf(stderr, "FAIL: %s %s\n", what, detail.c_str());
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2)
        return fail("usage: adb_link_check <port>");
    aoap::Session session;
    session.set_adb_enabled(true);
    session.set_adb_server({"127.0.0.1", static_cast<uint16_t>(std::atoi(argv[1]))});

    std::vector<aoap::DeviceEntry> devices;
    std::string error;
    if (!session.refresh(devices, error))
        return fail("refresh", error);
    size_t chosen = SIZE_MAX;
    for (size_t index = 0; index < devices.size(); ++index) {
        if (devices[index].link == aoap::Link::adb)
            chosen = index;
    }
    if (chosen == SIZE_MAX)
        return fail("the fake phone was not listed through adb");
    if (devices[chosen].key.rfind("adb:", 0) != 0)
        return fail("the adb entry's key", devices[chosen].key);

    aoap::ProfileSetup setup;
    setup.touch = {true, 1440, 2560, 10, {}};
    setup.key.enabled = true;
    auto& touch = setup.uhid.profiles[static_cast<size_t>(aoap::Profile::touch)];
    touch.identity.name = "Custom Touch";
    touch.identity.bus = 5;
    touch.identity.vendor = 0x04E8;
    touch.identity.product = 0x1234;
    aoap::UhidRule rule;
    rule.direction = aoap::uhid_rule::get_report;
    rule.action = aoap::uhid_rule::answer;
    rule.bytes = {1, 2, 3};
    touch.rules.push_back(rule);

    if (!session.connect({chosen}, {setup}, error))
        return fail("connect", error);
    const std::vector<aoap::DeviceStatus> status = session.group().snapshot();
    if (status.size() != 1U || status[0].link != aoap::Link::adb || !status[0].active)
        return fail("the connected device is not an active adb device");
    if (status[0].profiles != (aoap::profile_bit(aoap::Profile::touch) |
                               aoap::profile_bit(aoap::Profile::key)))
        return fail("profiles", aoap::describe_profiles(status[0].profiles));

    // One touch down and up, one key.
    if (session.group().apply(aoap::TouchEvent{0, true, 100, 200}, {1440, 2560}) != AOAHID_OK)
        return fail("apply touch down");
    session.group().flush();
    if (session.group().apply(aoap::TouchEvent{0, false, 100, 200}, {1440, 2560}) != AOAHID_OK)
        return fail("apply touch up");
    session.group().flush();
    if (session.group().apply(aoap::KeyEvent{0x04, true}, {}) != AOAHID_OK)
        return fail("apply key");
    session.group().flush();

    // Changing only the key's identity re-registers the key and leaves touch.
    aoap::ProfileSetup changed = setup;
    changed.uhid.profiles[static_cast<size_t>(aoap::Profile::key)].identity.name = "Renamed Keys";
    if (!session.reconfigure(0, changed, error))
        return fail("reconfigure", error);
    if (session.group().apply(aoap::KeyEvent{0x05, true}, {}) != AOAHID_OK)
        return fail("apply key after reconfigure");
    session.group().flush();

    session.disconnect();
    std::puts("OK");
    return 0;
}
