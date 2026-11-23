# Unit tests for the parsing-, bit-math- and state-heavy pieces of the core:
# CSV scripts and laps, HID descriptor bit widths, `adb shell getevent`
# parsing, and the input-state transitions used for stop, pause, and seek.
#
# doctest is vendored as a single header (third_party/doctest.h) rather than
# fetched, so the tests build offline once libaoahid itself is available.
add_executable(android_macro_player_tests
  test_main.cpp
  test_event_script.cpp
  test_laps.cpp
  test_recorder.cpp
  test_spec_builder.cpp
  test_getevent_parser.cpp
  test_input_state.cpp
  test_adb_bridge.cpp
  test_uhid_setup.cpp
  test_raw_touch.cpp
  # The GUI's settings reader is plain code over the core's types.
  "${PROJECT_SOURCE_DIR}/apps/android_macro_player_gui/uhid_settings.cpp"
)
target_include_directories(android_macro_player_tests PRIVATE third_party
  "${PROJECT_SOURCE_DIR}/apps/android_macro_player_gui"
  "${PROJECT_SOURCE_DIR}/third_party/aoahid_adb_proxy")
target_link_libraries(android_macro_player_tests PRIVATE android_macro_player_core)
target_compile_definitions(android_macro_player_tests PRIVATE
  ANDROID_MACRO_PLAYER_CSV_DIR="${PROJECT_SOURCE_DIR}/csv")
target_compile_features(android_macro_player_tests PRIVATE cxx_std_20)

add_test(NAME android_macro_player_tests COMMAND android_macro_player_tests)
if(WIN32)
  # The tests run from out/<config>, where the stage target puts the DLLs.
  add_dependencies(android_macro_player_tests android_macro_player_stage)
endif()

# The adb link against libadbhid's fake adb server. Needs libadbhid's sources for
# fake_adbd.py: -DANDROID_MACRO_PLAYER_FAKE_ADBD=<libs/libadbhid/tests/fake_adbd/fake_adbd.py>.
set(ANDROID_MACRO_PLAYER_FAKE_ADBD "" CACHE FILEPATH "libadbhid's fake_adbd.py, to run the adb link test")
if(ANDROID_MACRO_PLAYER_FAKE_ADBD)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_executable(adb_link_check adb_link_check.cpp)
  target_link_libraries(adb_link_check PRIVATE android_macro_player_core)
  target_compile_features(adb_link_check PRIVATE cxx_std_20)
  add_test(NAME adb_link_check
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/run_adb_link_check.py"
            "${ANDROID_MACRO_PLAYER_FAKE_ADBD}" $<TARGET_FILE:adb_link_check>)
endif()
