// SPDX-License-Identifier: MIT
// The raw touchscreen: its usage list, the descriptor and report it writes, the
// contact slots, and that both libraries accept the descriptor.
#include "doctest.h"

#include "android_macro_player/raw_touch.hpp"
#include "android_macro_player/spec_builder.hpp"

#include <algorithm>
#include <array>

namespace {

aoap::RawTouchLayout layout_of(const uint32_t contacts, const uint32_t size_maximum) {
    aoap::RawTouchLayout layout;
    layout.contacts = contacts;
    layout.x_maximum = 1599;
    layout.y_maximum = 2559;
    layout.size_maximum = size_maximum;
    layout.extras = {{0x01, 0x82}, {0x09, 0x36}};
    return layout;
}

} // namespace

TEST_CASE("raw usages are read as PAGE:USAGE in hex") {
    std::vector<aoap::RawUsage> usages;
    std::string error;
    REQUIRE(aoap::parse_raw_usages("09:36 01:82,0x0c:226;09:1AF", usages, error));
    REQUIRE(usages.size() == 4);
    CHECK(usages[0] == aoap::RawUsage{0x09, 0x36});
    CHECK(usages[2] == aoap::RawUsage{0x0C, 0x226});
    CHECK(aoap::format_raw_usages(usages) == "09:36 01:82 0C:226 09:1AF");
    CHECK(aoap::parse_raw_usages("", usages, error));
    CHECK(usages.empty());

    for (const char* bad : {"09", "00:01", "09:0", "zz:1", "09:12345", "09:36:1"}) {
        std::vector<aoap::RawUsage> out{{1, 1}};
        CHECK_FALSE_MESSAGE(aoap::parse_raw_usages(bad, out, error), bad);
        CHECK_FALSE(error.empty());
        CHECK(out.size() == 1); // a refused list changes nothing
    }
}

TEST_CASE("the raw touch layout is checked") {
    CHECK(aoap::raw_touch_problem(layout_of(10, 255)).empty());
    CHECK_FALSE(aoap::raw_touch_problem(layout_of(0, 255)).empty());
    CHECK_FALSE(aoap::raw_touch_problem(layout_of(17, 255)).empty());
    CHECK_FALSE(aoap::raw_touch_problem(layout_of(10, 70000)).empty());
    aoap::RawTouchLayout no_size = layout_of(10, 0);
    no_size.x_maximum = 0;
    CHECK_FALSE(aoap::raw_touch_problem(no_size).empty());
}

TEST_CASE("the raw descriptor is one Touch Screen application") {
    const std::vector<uint8_t> d = aoap::raw_touch_descriptor(layout_of(2, 255));
    const std::array<uint8_t, 8> head{0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01};
    REQUIRE(d.size() > head.size());
    CHECK(std::equal(head.begin(), head.end(), d.begin()));
    CHECK(d.back() == 0xC0);
    // 255 does not fit a signed byte, so Width and Height take two bytes each.
    CHECK(aoap::raw_touch_report_size(layout_of(2, 255)) == 1 + 2 * (2 + 2 + 2 + 2 + 2) + 1);
    CHECK(aoap::raw_touch_report_size(layout_of(2, 0)) == 1 + 2 * (2 + 2 + 2) + 1);
    // The extras have a report of their own: its ID, then one byte of bits
    // (two used, six padding).
    CHECK(aoap::raw_touch_extras_report_size(layout_of(2, 255)) == 2);
    aoap::RawTouchLayout none = layout_of(2, 255);
    none.extras.clear();
    CHECK(aoap::raw_touch_extras_report_size(none) == 0);
    // Report ID 2 follows the Contact Count and precedes the extra usages.
    const std::array<uint8_t, 2> id2{0x85, 0x02};
    CHECK(std::search(d.begin(), d.end(), id2.begin(), id2.end()) != d.end());
}

TEST_CASE("a raw report follows the contacts") {
    const aoap::RawTouchLayout layout = layout_of(3, 255);
    aoap::RawTouch touch(layout, 10);
    std::array<uint8_t, 64> report{};
    CHECK_FALSE(touch.pending());

    REQUIRE(touch.contact(3, true, 100, 200) == aoap::RawTouch::Status::ok);
    CHECK(touch.pending());
    size_t length = touch.build(report.data());
    CHECK(length == aoap::raw_touch_report_size(layout));
    CHECK(report[0] == aoap::raw_touch_report_id);
    // First slot: tip down, id 3, X 100, Y 200, Width 10, Height 10.
    CHECK(report[1] == 1);
    CHECK(report[2] == 3);
    CHECK(report[3] == 100);
    CHECK(report[4] == 0);
    CHECK(report[5] == 200);
    CHECK(report[6] == 0);
    CHECK(report[7] == 10);
    CHECK(report[8] == 0);
    CHECK(report[9] == 10);
    CHECK(report[10] == 0);
    // The other slots are lifted and use an id no live contact has.
    CHECK(report[11] == 0);
    CHECK(report[12] != 3);
    CHECK(report[length - 1] == 1); // Contact Count

    // The same contact moves in its slot.
    REQUIRE(touch.contact(3, true, 300, 400) == aoap::RawTouch::Status::ok);
    touch.build(report.data());
    CHECK(report[3] == (300 & 0xFF));
    CHECK(report[4] == (300 >> 8));

    // A lift is sent once, and the id cannot be placed until it has been.
    REQUIRE(touch.contact(3, false, 300, 400) == aoap::RawTouch::Status::ok);
    length = touch.build(report.data());
    CHECK(report[1] == 0);
    CHECK(report[2] == 3);
    CHECK(report[length - 1] == 1);
    CHECK(touch.contact(3, true, 1, 1) == aoap::RawTouch::Status::busy);
    touch.sent();
    CHECK_FALSE(touch.pending());
    touch.build(report.data());
    CHECK(report[length - 1] == 0);
    CHECK(touch.contact(3, true, 1, 1) == aoap::RawTouch::Status::ok);
}

TEST_CASE("raw contacts refuse what the descriptor cannot hold") {
    aoap::RawTouch touch(layout_of(1, 0), 0);
    CHECK(touch.contact(16, true, 0, 0) == aoap::RawTouch::Status::param);
    CHECK(touch.contact(2, false, 0, 0) == aoap::RawTouch::Status::param);
    REQUIRE(touch.contact(0, true, 0, 0) == aoap::RawTouch::Status::ok);
    CHECK(touch.contact(1, true, 0, 0) == aoap::RawTouch::Status::overflow);

    // Values beyond the range are held to it.
    std::array<uint8_t, 64> report{};
    REQUIRE(touch.contact(0, true, -5, 99999) == aoap::RawTouch::Status::ok);
    touch.build(report.data());
    CHECK(report[3] == 0);
    CHECK(report[4] == 0);
    CHECK(report[5] == (2559 & 0xFF));
    CHECK(report[6] == (2559 >> 8));
}

TEST_CASE("both libraries accept the raw touchscreen descriptor") {
    aoap::ProfileSetup setup;
    setup.touch.enabled = true;
    setup.touch.width = 1600;
    setup.touch.height = 2560;
    setup.touch.max_contacts = 10;
    setup.touch.raw = true;
    setup.touch.contact_size_maximum = 255;
    setup.touch.contact_size = 10;
    std::string error;
    REQUIRE(aoap::parse_raw_usages(
        "01:82 01:83 09:19 09:1A 09:46", setup.touch.raw_usages, error));
    std::string why;
    CHECK(aoap::validate_profile_fields(setup, aoap::Profile::touch, why));

    aoahid_spec* aoa = nullptr;
    CHECK_MESSAGE(aoap::build_spec<aoap::AoaApi>(aoap::Profile::touch, setup, aoa, error), error);
    adbhid_spec* adb = nullptr;
    CHECK_MESSAGE(aoap::build_spec<aoap::AdbApi>(aoap::Profile::touch, setup, adb, error), error);
    aoahid_spec_release(aoa);
    adbhid_spec_release(adb);

    // Without a size range the same descriptor has no Width or Height.
    setup.touch.contact_size_maximum = 0;
    CHECK_MESSAGE(aoap::build_spec<aoap::AdbApi>(aoap::Profile::touch, setup, adb, error), error);
    adbhid_spec_release(adb);

    setup.touch.raw_error = "bad";
    CHECK_FALSE(aoap::validate_profile_fields(setup, aoap::Profile::touch, why));
}
