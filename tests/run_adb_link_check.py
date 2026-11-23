#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Starts libadbhid's fake adb server, runs adb_link_check against it and checks
what the fake agent saw: the custom identity of the touch HID, its reports, and
that renaming one HID re-registers only that one.

    run_adb_link_check.py <fake_adbd.py> <adb_link_check>
"""
import subprocess
import sys


def main():
    fake, checker = sys.argv[1], sys.argv[2]
    server = subprocess.Popen([sys.executable, "-I", fake], stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True)
    try:
        port = server.stdout.readline().split()
        if len(port) != 2 or port[0] != "PORT":
            print("the fake server did not print its port")
            return 1
        run = subprocess.run([checker, port[1]], capture_output=True, text=True, timeout=60)
        sys.stdout.write(run.stdout)
        sys.stderr.write(run.stderr)
        server.stdin.close()
        events = server.stdout.read().splitlines()
    finally:
        server.kill()
    if run.returncode != 0 or "OK" not in run.stdout:
        return 1
    creates = [line.split(None, 4) for line in events if line.startswith("CREATE ")]
    # fields: CREATE <node> <bus> <name> <descriptor>
    # (bus, name) as the fake prints them: it writes a space in a name as "_".
    names = [(c[2], c[3].replace("_", " ")) for c in creates]
    problems = []
    if not any(name == "Custom Touch" and int(bus) == 5 for bus, name in names):
        problems.append(f"no CREATE with the custom touch identity: {names}")
    if not any(name == "Renamed Keys" for _, name in names):
        problems.append(f"the renamed key HID was not created again: {names}")
    if sum(1 for _, name in names if name == "Custom Touch") != 1:
        problems.append(f"the touch HID was registered more than once: {names}")
    inputs = [line for line in events if line.startswith("INPUT ")]
    if len(inputs) < 4:
        problems.append(f"expected at least 4 reports, saw {len(inputs)}")
    if not any(line.startswith("DESTROY ") for line in events):
        problems.append("no DESTROY at disconnect")
    for problem in problems:
        print("FAIL:", problem)
    print("\n".join(line[:100] for line in events))
    return 1 if problems else 0


sys.exit(main())
