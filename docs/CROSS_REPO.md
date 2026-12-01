# The repositories

android-macro-player is the top of a stack of four repositories. This page records
what crosses each boundary, which values have to be kept in step by hand, and
the order a change travels in. hid_share sits beside android-macro-player on the
same two libraries and keeps its own copy of the proxy; it is not covered
here.

## Stack

```text
libaoahid          C++20 library, stable C ABI (aoahid.h): AOA 2.0 HID over libusb
  └─ aoahid_adb_proxy     C++11: serves the phone's ADB bulk interface on a local TCP port
       └─ android-macro-player   C++20: scripted playback, recording, live control (GUI and CLIs)
libadbhid          C++20 library, stable C ABI (adbhid.h): the same profiles as uhid
                   devices, through the adb server and an agent on the phone
  └─ android-macro-player
```

| Repository | Owns | Does not own |
| --- | --- | --- |
| libaoahid | USB access, AOA requests, HID descriptors, report state machines, the bulk Channel | Any product value: usages, ranges, widths, and target limits are caller inputs. |
| libadbhid | The adb client, the agent and its frames, uhid devices, report state machines | The uhid identity and control rules: caller inputs (`UhidSetup`). |
| aoahid_adb_proxy | ADB packet framing between TCP and the Channel | Device lifetime. It borrows the caller's `aoahid_device`. |
| android-macro-player | Profile settings, the CSV format, timing, the adb tooling around a connection | USB or HID details. It calls the C API and the proxy's two functions. |

## How a script row becomes a USB transfer

| Step | Where | Data |
| --- | --- | --- |
| Parse | `android-macro-player/src/event_script.cpp` | CSV text to an `EventPayload` variant plus `wait_ns`. |
| Schedule | `android-macro-player/src/player.cpp` | The row's absolute deadline on the playback thread. |
| Apply | `android-macro-player/src/device_group.cpp` | One `aoahid::` call per device, for example `touch(node, id, state, x, y, nullptr)`. |
| State | libaoahid `src/profiles/state.cpp` | The Node's state changes; nothing is sent. |
| Submit | `android-macro-player/src/device_group.cpp` | `aoahid_node_submit`, then `aoahid_node_submit_blocking` for each dirty Node. |
| Serialize | `libaoahid/src/profiles/state.cpp` | The input report, straight into a transfer pool slot. |
| Transfer | `libaoahid/src/transport/transport.cpp` | AOA request 57 on endpoint 0. |

The ADB path is separate: adb's TCP connection to the tx and rx loops of
`aoahid_adb_proxy/src/aoahid_adb_proxy.cpp`, then
`aoahid_channel_write` and `aoahid_channel_read` on the same USB handle.

## What each boundary uses

android-macro-player calls these libaoahid functions: `aoahid_context_create`,
`aoahid_context_destroy_blocking`, `aoahid_discover`,
`aoahid_discovery_count`, `aoahid_discovery_get`, `aoahid_discovery_destroy`,
`aoahid_accessory_start`, `aoahid_device_open`, `aoahid_device_close`,
`aoahid_spec_create_touchscreen`, `_mouse`, `_keyboard`, `_gamepad`, `_pen`,
`_digitizer`, `_toggle`, `aoahid_spec_release`, `aoahid_node_open`,
`aoahid_node_close`, `aoahid_node_submit`, `aoahid_node_submit_blocking`,
`aoahid_battery_update`, `aoahid_last_error`, `aoahid_result_name`, and the
profile calls through the `aoahid::` forwarders in `aoahid.hpp`.

For a phone on the adb link it calls `adbhid_context_create`,
`adbhid_context_destroy_blocking`, `adbhid_discover`, `adbhid_discovery_count`,
`adbhid_discovery_get`, `adbhid_discovery_destroy`, `adbhid_device_open`,
`adbhid_last_error`, `adbhid_result_name`, and the Spec, Node and profile calls
of the same shape as libaoahid's (`BasicDevice<Api>` in `src/device.cpp`).

aoahid_adb_proxy calls four: `aoahid_channel_open`, `aoahid_channel_read`,
`aoahid_channel_write`, `aoahid_channel_close`.

android-macro-player calls two proxy functions: `aoahid_adb_proxy_start` and
`aoahid_adb_proxy_stop`.

## Assumptions that cross a boundary

Each of these is true today and is not enforced by a compiler. A change on
one side has to be made on the other.

| Assumption | Relied on in | Provided by |
| --- | --- | --- |
| Every call on one Context comes from one thread at a time. | The whole core; the GUI funnels calls through one worker (`android-macro-player/apps/android_macro_player_gui/engine.cpp`). | libaoahid's header contract. |
| The Context is in internal-thread mode. | The proxy reads and writes the Channel from two threads. | `android-macro-player/src/context.cpp` |
| The proxy is stopped before the Device is closed. | The proxy's Channel must not be closed while its threads run. | `android-macro-player/src/device.cpp` |
| Input starts no sooner than about 100 ms after `aoahid_node_open`. | Android registers the HID device asynchronously; an earlier report is refused. | `android-macro-player/src/session.cpp` |
| `aoahid_device_close` consumes the Device and its Nodes even when it returns `AOAHID_CLOSE_PENDING`. | The player drops its pointers after one call. | libaoahid's header contract for `aoahid_device_close`. |
| After `AOAHID_ADB_PROXY_ERR_INTERFACE`, the calling thread's `aoahid_last_error()` is the failed `aoahid_channel_open`. | `android-macro-player/src/device.cpp` reads `transport_status` to tell a driver problem (-12, `LIBUSB_ERROR_NOT_SUPPORTED`) from an adb server holding the interface. | The proxy makes no libaoahid call after a failed open. |
| A context destroy that timed out and kept ownership reports the field name `context.destroy`. | `android-macro-player/src/context.cpp` compares that string to decide whether to retry. | `libaoahid/src/api/c_api_context.cpp`. Renaming the string in libaoahid breaks the retry without a build error. |
| The Linux HID parser limits the player passes are the ones in libaoahid's `docs/LIMITS.md`. | `android-macro-player/src/device.cpp` | libaoahid has no default for them. |
| The media-key Usages, their semantics, and their expected Linux codes are parallel arrays in one order. | `android-macro-player/include/android_macro_player/spec_builder.hpp` and the CSV parser share `media_usages`. | A `static_assert` checks the lengths, not the order. |
| An ADB packet is at most 1 MiB and its header is 24 bytes. | The proxy's buffers and Channel options. | AOSP `adb.h` (`MAX_PAYLOAD`). |

## Copies that must match

| Copy | Original | Check |
| --- | --- | --- |
| `android-macro-player/third_party/aoahid_adb_proxy/` | `aoahid_adb_proxy/src/aoahid_adb_proxy.cpp` and `include/aoahid_adb_proxy.h` | `diff -r`. The version and commit are named in `android-macro-player/src/CMakeLists.txt`. |
| `android-macro-player/udev/51-aoahid.rules` | `libaoahid/udev/51-aoahid.rules` | The rules are the same; the comments differ. |
| Python, C#, and Rust struct definitions under `libaoahid/bindings/` | `libaoahid/include/aoahid.h` | `tools/check_bindings.py` and `tests/abi` in libaoahid's CI. |

## Version pins

| Pin | Where | Meaning |
| --- | --- | --- |
| libaoahid minimum for the player | `android-macro-player/CMakeLists.txt` | The oldest libaoahid the source builds and runs against. The comment above it explains each raise. |
| libaoahid release the player's binaries link | `android-macro-player/.github/workflows/ci.yml` and `android-macro-player/.github/workflows/release.yml` | A tag whose release assets CI downloads. It must already be published. |
| libadbhid minimum for the player | `android-macro-player/CMakeLists.txt` | `find_package(adbhid 0.1.2)`; the comment says why. |
| libadbhid release the player's binaries link | `ADBHID_TAG` in both workflows | Must already be published. |
| libaoahid minimum for the proxy | `aoahid_adb_proxy/CMakeLists.txt` | 0.1.0. |
| libaoahid release the proxy's CI builds against | `aoahid_adb_proxy/.github/workflows/ci.yml` | The oldest supported release, on purpose. |
| libaoahid source fallback for the proxy | `aoahid_adb_proxy/CMakeLists.txt` | A commit, used only when no installed package is found. |
| libusb | libaoahid requires 1.0.30 at build time and at run time (`libaoahid/src/transport/libusb_include.hpp`) | The player's release archives ship a matching libusb next to libaoahid. |

## Release order

A change travels down the stack. Each step must be finished, tag included,
before the next one starts, because the next one's CI downloads the previous
one's release.

1. **libaoahid.** Write the version into every site, add the changelog
   section, push, wait for CI on that commit, then tag. The tag starts the
   release workflow, which publishes the assets.

   ```sh
   python3 tools/release/sync_version.py X.Y.Z
   # CHANGELOG.md: add "## [X.Y.Z] - YYYY-MM-DD" with the hardware-verification status
   cmake --preset dev && cmake --build --preset dev && ctest --preset dev
   git status --short            # list anything untracked or unintended
   git add <each file by name>
   git commit -m "Release X.Y.Z: <summary>"
   git push origin main
   gh run watch --exit-status "$(gh run list --commit "$(git rev-parse HEAD)" --workflow CI --json databaseId --jq '.[0].databaseId')"
   git tag vX.Y.Z && git push origin vX.Y.Z
   gh release view vX.Y.Z        # the assets the other two download
   ```

2. **aoahid_adb_proxy**, only if it changed. The version is in
   `CMakeLists.txt` and the three macros in `include/aoahid_adb_proxy.h`; the
   changelog needs a `## X.Y.Z` section, which becomes the release notes.

   ```sh
   cmake -S . -B build -DCMAKE_PREFIX_PATH=<libaoahid prefix> && cmake --build build && ctest --test-dir build
   git status --short
   git add <each file by name>
   git commit -m "Release X.Y.Z: <summary>"
   git push origin main          # wait for CI as above
   git tag vX.Y.Z && git push origin vX.Y.Z
   ```

   **libadbhid** follows libaoahid (it shares `src/hid` and `src/profiles`;
   see its `tools/check_shared_sources.py`) and is released the same way.

3. **android-macro-player.** Copy the proxy's two files over the vendored ones and
   update the comment that names their version and commit. Set `AOAHID_TAG`
   and `ADBHID_TAG` in both workflows to the releases. Raise the version in
   `CMakeLists.txt`, add the changelog section, and update the proxy version
   in the README's license list.

   ```sh
   cp ../aoahid_adb_proxy/src/aoahid_adb_proxy.cpp ../aoahid_adb_proxy/include/aoahid_adb_proxy.h third_party/aoahid_adb_proxy/
   make AOAHID_PREFIX=<libaoahid prefix> && make test
   git status --short
   git add <each file by name>
   git commit -m "Release X.Y.Z: <summary>"
   git push origin main          # wait for CI as above
   git tag vX.Y.Z && git push origin vX.Y.Z
   ```

A libaoahid release that changes no API needs no change to the player's
`find_package` minimum, only to `AOAHID_TAG`.

Which version number to raise:

| Change | libaoahid | proxy | player |
| --- | --- | --- | --- |
| Behavior fix, no API change | patch | patch | patch |
| New function, option, or CSV feature that old inputs do not see | minor | minor | minor |
| A struct layout, a function signature, a removed symbol, or a CSV change that alters how an existing file plays | major | major | major |

A libaoahid major release changes the ABI: the bindings, the layout oracle,
and the golden ABI data change with it, and both downstream repositories must
raise their minimum.
