// SPDX-License-Identifier: MIT
#pragma once

#include "android_macro_player/uhid_setup.hpp"

#include <iosfwd>
#include <string>

// How one device's uhid settings (aoap::UhidSetup) are written to and read from
// the settings file. Keys sit in the device's section:
//   uhid.agent_directory, uhid.connect_timeout_ms, uhid.maximum_report_bytes,
//   uhid.validate_reports, uhid.linux.<limit>
//   <hid>.uhid.name|phys|uniq|bus|vendor|product|version|country
//   <hid>.uhid.rules = <count>, <hid>.uhid.rule.<n> = <rule>
// where <hid> is the HID's name in the file (touch, mouse, keyboard, ...).

namespace gui {

// Reads one `key = value` line. Returns false when `key` is not a uhid key, so
// the caller can try its own; a uhid key whose value cannot be read is
// consumed and leaves the setting as it was.
bool read_uhid_key(const std::string& key, const std::string& value, aoap::UhidSetup& setup);

void write_uhid(std::ostream& out, const aoap::UhidSetup& setup);

// One rule as text and back, as the file and the rule editor's "copy" use it:
// "<get|set>,<answer|accept|ask|stall>,<any|feature|output|input>,<any|id>,
// <timeout>,<none|stall|drop>,<hex bytes or ->". False when `text` is not one.
std::string rule_to_text(const aoap::UhidRule& rule);
bool rule_from_text(const std::string& text, aoap::UhidRule& rule);

// Hex digits (spaces allowed) to bytes and back; false for anything else.
bool bytes_from_hex(const std::string& text, std::vector<uint8_t>& bytes);
std::string bytes_to_hex(const std::vector<uint8_t>& bytes);

// The name of each HID in the file, indexed by aoap::Profile.
const char* hid_file_name(aoap::Profile profile) noexcept;

} // namespace gui
