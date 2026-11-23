// SPDX-License-Identifier: MIT
// The uhid settings (libadbhid): defaults, validation, what makes a HID
// register again, and that the same profile settings build a Spec with either
// library.
#include "doctest.h"

#include "android_macro_player/spec_builder.hpp"
#include "android_macro_player/uhid_setup.hpp"

#include "uhid_settings.hpp"

#include <sstream>

namespace {

aoap::ProfileSetup touch_setup() {
    aoap::ProfileSetup setup;
    setup.touch.enabled = true;
    setup.touch.width = 1440;
    setup.touch.height = 2560;
    setup.touch.max_contacts = 10;
    return setup;
}

} // namespace

TEST_CASE("the default uhid settings are valid and name each HID") {
    const aoap::UhidSetup setup;
    CHECK(aoap::uhid_problem(setup).empty());
    CHECK(setup.device.agent_directory == "/data/local/tmp");
    CHECK(setup.device.maximum_report_bytes == 1024U);
    CHECK(setup.profiles[static_cast<size_t>(aoap::Profile::touch)].identity.name ==
          "android-macro-player touch");
    // BUS_USB: Android treats the device as external.
    CHECK(setup.profiles[0].identity.bus == 3U);
}

TEST_CASE("uhid identity limits are the library's") {
    aoap::UhidProfile profile;
    profile.identity.name = "pad";
    CHECK(aoap::uhid_profile_problem(profile).empty());
    profile.identity.name.clear();
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());
    profile.identity.name = std::string(128, 'x');
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());
    profile.identity.name = std::string(127, 'x');
    CHECK(aoap::uhid_profile_problem(profile).empty());
    profile.identity.phys = std::string(64, 'x');
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());
    profile.identity.phys.clear();
    profile.identity.bus = 0;
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());
    profile.identity.bus = 65536;
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());
    profile.identity.bus = 5;
    CHECK(aoap::uhid_profile_problem(profile).empty());
}

TEST_CASE("control rules are checked like libadbhid checks them") {
    aoap::UhidProfile profile;
    profile.identity.name = "pad";
    aoap::UhidRule answer;
    answer.direction = aoap::uhid_rule::get_report;
    answer.action = aoap::uhid_rule::answer;
    answer.bytes = {1, 2, 3};
    profile.rules = {answer};
    CHECK(aoap::uhid_profile_problem(profile).empty());

    aoap::UhidRule bad = answer;
    bad.bytes.clear(); // Answer needs bytes
    profile.rules = {bad};
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());

    bad = answer;
    bad.direction = aoap::uhid_rule::set_report; // Answer is for GET_REPORT
    profile.rules = {bad};
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());

    aoap::UhidRule ask;
    ask.direction = aoap::uhid_rule::get_report;
    ask.action = aoap::uhid_rule::ask;
    ask.timeout_ms = 100;
    ask.when_late = aoap::uhid_rule::late_stall;
    profile.rules = {ask};
    CHECK(aoap::uhid_profile_problem(profile).empty());
    ask.timeout_ms = 5001;
    profile.rules = {ask};
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());
    ask.timeout_ms = 100;
    ask.when_late = 0;
    profile.rules = {ask};
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());

    profile.rules.assign(17, answer);
    CHECK_FALSE(aoap::uhid_profile_problem(profile).empty());
}

TEST_CASE("a changed uhid identity registers the HID again; the other HIDs stay") {
    const aoap::ProfileSetup before = touch_setup();
    aoap::ProfileSetup after = before;
    CHECK(aoap::same_node(before, after, aoap::Profile::touch));
    after.uhid.profiles[static_cast<size_t>(aoap::Profile::touch)].identity.vendor = 0x1234;
    CHECK_FALSE(aoap::same_node(before, after, aoap::Profile::touch));
    CHECK(aoap::same_node(before, after, aoap::Profile::mouse));
    // The device-level settings are read at connect, so they never re-register.
    aoap::ProfileSetup device_level = before;
    device_level.uhid.device.maximum_report_bytes = 512;
    CHECK(aoap::same_node(before, device_level, aoap::Profile::touch));
}

TEST_CASE("every profile builds a Spec with both libraries") {
    aoap::ProfileSetup setup = touch_setup();
    setup.mouse = {true, 5, {}};
    setup.key.enabled = true;
    setup.gamepad.enabled = true;
    setup.gamepad.buttons = 16;
    setup.gamepad.axis_bits = 16;
    setup.gamepad.dpad = AOAHID_DPAD_HAT;
    setup.gamepad.axes = {AOAHID_AXIS_X, AOAHID_AXIS_Y};
    setup.pen.enabled = true;
    setup.pen.width = setup.pen.height = 32768;
    setup.digitizer.enabled = true;
    setup.digitizer.width = setup.digitizer.height = 32768;
    setup.toggle.enabled = true;
    for (size_t index = 0; index < aoap::profile_count; ++index) {
        const aoap::Profile profile = static_cast<aoap::Profile>(index);
        std::string error;
        aoahid_spec* aoa = nullptr;
        CHECK_MESSAGE(aoap::build_spec<aoap::AoaApi>(profile, setup, aoa, error), error);
        adbhid_spec* adb = nullptr;
        CHECK_MESSAGE(aoap::build_spec<aoap::AdbApi>(profile, setup, adb, error), error);
        aoahid_spec_release(aoa);
        adbhid_spec_release(adb);
    }
}

TEST_CASE("uhid settings survive the settings file") {
    aoap::UhidSetup setup;
    setup.device.agent_directory = "/data/local/tmp/x";
    setup.device.maximum_report_bytes = 777;
    setup.device.validate_reports = true;
    setup.device.usages = 99;
    auto& touch = setup.profiles[static_cast<size_t>(aoap::Profile::touch)];
    touch.identity.name = "My Touch = screen";
    touch.identity.phys = "usb-1/input0";
    touch.identity.bus = 5;
    touch.identity.vendor = 0x04E8;
    touch.identity.product = 0x1234;
    touch.identity.version = 7;
    touch.identity.country = 33;
    aoap::UhidRule answer;
    answer.action = aoap::uhid_rule::answer;
    answer.match_report_type = true;
    answer.report_type = aoap::uhid_rule::report_feature;
    answer.match_report_id = true;
    answer.report_id = 3;
    answer.bytes = {0x03, 0xAA, 0x0F};
    aoap::UhidRule ask;
    ask.direction = aoap::uhid_rule::set_report;
    ask.action = aoap::uhid_rule::ask;
    ask.timeout_ms = 250;
    ask.when_late = aoap::uhid_rule::late_drop;
    touch.rules = {answer, ask};

    std::ostringstream out;
    gui::write_uhid(out, setup);

    aoap::UhidSetup read;
    std::istringstream in(out.str());
    std::string line;
    while (std::getline(in, line)) {
        const size_t equals = line.find(" = ");
        REQUIRE(equals != std::string::npos);
        CHECK_MESSAGE(gui::read_uhid_key(line.substr(0, equals), line.substr(equals + 3), read),
                      line);
    }
    CHECK(read == setup);
}

TEST_CASE("a bad uhid value leaves the setting as it was") {
    aoap::UhidSetup setup;
    const aoap::UhidSetup original = setup;
    CHECK(gui::read_uhid_key("touch.uhid.bus", "70000", setup));
    CHECK(gui::read_uhid_key("touch.uhid.rule.0", "get,answer,feature,any,0,none,zz", setup));
    CHECK(gui::read_uhid_key("uhid.maximum_report_bytes", "9999", setup));
    CHECK(gui::read_uhid_key("uhid.agent_directory", "relative", setup));
    CHECK(setup == original);
    CHECK_FALSE(gui::read_uhid_key("touch.width", "100", setup));
}
