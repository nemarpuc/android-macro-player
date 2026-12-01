# Changelog

All notable changes to android-macro-player are recorded here.

## [Unreleased]

- Docs: the README's licence list, download layout and intro, BUILDING, ARCHITECTURE and CROSS_REPO now cover libadbhid; CROSS_REPO uses the repository's current name and libaoahid's current file paths, and ARCHITECTURE names libaoahid 0.2 instead of 1.x.

## [0.1.4] - 2026-11-27

- Needs libadbhid 0.1.2 (`find_package(adbhid 0.1.2)`), whose control rules changed their names and numbers. Saved uhid rules are stored by name and load as before.
- The CI and release workflows fetch libaoahid v0.2.5 and libadbhid v0.1.2. Both report a phone that is already gone as such when a HID is registered, and libadbhid no longer ends the process on a failed allocation.
- **Not run against a phone.**

## [0.1.3] - 2026-11-23

- The project is now called android-macro-player: the repository, the CMake package and targets, the release archives (`android-macro-player-*`), the folder of the sources and the settings file (`android_macro_player_gui.ini`).
- A second way to reach a phone: [libadbhid](https://github.com/nemarpuc/libadbhid) makes the uhid devices through the adb server (USB debugging) with a small agent, instead of AOA over USB. It is off until the *adb link* switch on the new UHID tab is on. The playback code is the same for both libraries (`Device` has a libaoahid and a libadbhid form), and a phone listed by both ways appears twice, once per way.
- New **UHID** tab: for each device, the agent folder, the connect wait, the largest report, the phone's Linux HID parser limits, and for each HID its identity (name, bus, vendor, product, version, country, phys, uniq) and control rules (GET_REPORT and SET_REPORT answers). Changing a HID's identity or rules registers that HID again, like any other setting of it.
- Touchscreen settings: *Contact size* (Touch Major / Minor of every contact) and *Own descriptor*, which writes the touchscreen's HID report descriptor in the app (a libaoahid or libadbhid Raw Spec) and can add keys as `PAGE:USAGE` usages. What the phone's kernel makes of them, as measured on one tablet, is in docs/GUI.md.
- Needs libadbhid 0.1.1 (`find_package(adbhid 0.1.1)`); `make libadbhid` at the workspace root builds it with its agents.
- The CI and release workflows fetch libadbhid v0.1.1 next to libaoahid and bundle its notices.

## [0.1.1] - 2026-11-10

- Builds against libaoahid 0.2.0 (`find_package(aoahid 0.2.0)`; a 0.x minor change is not accepted by 0.1.0). The CI and release pins name the 0.2.0 archives.

## [0.1.0] - 2026-11-09

The first release of this line. Before 1.0.0 a change of the minor number may change the CSV
format, the control API or the settings file. Earlier version numbers (0.x to 3.x) are gone; the
git history is kept.

- Builds against libaoahid 0.1.0 and the vendored aoahid_adb_proxy 0.1.0. The CI and release pins
  name libaoahid v0.1.0.
- CSV-scripted HID playback and recording (GUI and CLIs), per-device HIDs and settings, ADB Bridge,
  and the local HTTP control API on port 47821.
- **Not run against a phone** since the version line restarted; the unit tests and CI cover the core.
