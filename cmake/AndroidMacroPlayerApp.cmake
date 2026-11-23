# Shared setup for the three executables and the runtime files they need.

# The runtime files of one imported library (and the libusb runtime libaoahid's
# package bundles) that sit next to it: `target` is aoahid::aoahid or
# adbhid::adbhid and the rest the shared object file patterns.
function(_android_macro_player_library_files out_var target)
  set(files "")
  get_target_property(type ${target} TYPE)
  if(type STREQUAL "SHARED_LIBRARY")
    set(location "")
    foreach(property IMPORTED_LOCATION_RELEASE IMPORTED_LOCATION_RELWITHDEBINFO
                     IMPORTED_LOCATION_MINSIZEREL IMPORTED_LOCATION_NOCONFIG
                     IMPORTED_LOCATION IMPORTED_LOCATION_DEBUG)
      get_target_property(location ${target} ${property})
      if(location)
        break()
      endif()
    endforeach()
    if(location)
      get_filename_component(directory "${location}" DIRECTORY)
      if(WIN32)
        file(GLOB files "${directory}/*.dll")
      else()
        foreach(pattern ${ARGN})
          file(GLOB found "${directory}/${pattern}")
          list(APPEND files ${found})
        endforeach()
      endif()
    endif()
  endif()
  set(${out_var} "${files}" PARENT_SCOPE)
endfunction()

function(_android_macro_player_runtime_files out_var)
  _android_macro_player_library_files(aoa_files aoahid::aoahid "libaoahid.so.*" "libusb-1.0.so.*")
  _android_macro_player_library_files(adb_files adbhid::adbhid "libadbhid.so.*")
  set(${out_var} ${aoa_files} ${adb_files} PARENT_SCOPE)
endfunction()

_android_macro_player_runtime_files(ANDROID_MACRO_PLAYER_RUNTIME_FILES)

# Build tree: example scripts, and on Windows the DLLs, next to the programs,
# so they run straight from out/<config>.
file(GLOB ANDROID_MACRO_PLAYER_CSV_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/csv/*.csv")
set(_stage_commands
  COMMAND ${CMAKE_COMMAND} -E make_directory "${ANDROID_MACRO_PLAYER_OUTPUT_DIR}/csv")
if(ANDROID_MACRO_PLAYER_CSV_FILES)
  list(APPEND _stage_commands
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ANDROID_MACRO_PLAYER_CSV_FILES}
            "${ANDROID_MACRO_PLAYER_OUTPUT_DIR}/csv")
endif()
if(WIN32 AND ANDROID_MACRO_PLAYER_RUNTIME_FILES)
  list(APPEND _stage_commands
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ANDROID_MACRO_PLAYER_RUNTIME_FILES}
            "${ANDROID_MACRO_PLAYER_OUTPUT_DIR}")
endif()
add_custom_target(android_macro_player_stage ${_stage_commands} VERBATIM)

function(android_macro_player_add_app target)
  if(MSVC)
    target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/cmake/utf8.manifest")
  endif()
  if(UNIX AND NOT APPLE)
    # Installed programs find libaoahid, libadbhid and libusb in their own folder.
    set_target_properties(${target} PROPERTIES INSTALL_RPATH "$ORIGIN")
  endif()
  add_dependencies(${target} android_macro_player_stage)
  install(TARGETS ${target} RUNTIME DESTINATION . COMPONENT runtime)
endfunction()

function(android_macro_player_install_runtime)
  if(NOT ANDROID_MACRO_PLAYER_BUNDLE_RUNTIME)
    return()
  endif()
  if(ANDROID_MACRO_PLAYER_RUNTIME_FILES)
    # file(INSTALL) keeps the .so version symlinks as symlinks.
    install(FILES ${ANDROID_MACRO_PLAYER_RUNTIME_FILES} DESTINATION . COMPONENT runtime)
  else()
    message(STATUS "android-macro-player: no shared libaoahid runtime found to bundle")
  endif()

  # libaoahid's own notices, including libusb's LGPL text and source archive,
  # kept in their own folder so the paths THIRD_PARTY_NOTICES.md names hold.
  get_filename_component(_notices "${aoahid_DIR}/../../../share/doc/libaoahid" ABSOLUTE)
  if(EXISTS "${_notices}")
    install(DIRECTORY "${_notices}/" DESTINATION third-party/libaoahid COMPONENT runtime
      PATTERN "examples" EXCLUDE
      PATTERN "CHANGELOG.md" EXCLUDE)
  endif()

  # libadbhid's notices, in their own folder the same way.
  get_filename_component(_adb_notices "${adbhid_DIR}/../../../share/doc/libadbhid" ABSOLUTE)
  if(EXISTS "${_adb_notices}")
    install(DIRECTORY "${_adb_notices}/" DESTINATION third-party/libadbhid COMPONENT runtime
      PATTERN "examples" EXCLUDE
      PATTERN "CHANGELOG.md" EXCLUDE)
  endif()

  if(MSVC)
    # libaoahid.dll is built against the dynamic MSVC runtime, so its DLLs
    # are deployed app-locally instead of requiring the redistributable.
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT runtime)
    set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    include(InstallRequiredSystemLibraries)
    # vcruntime140_1.dll only serves x64's exception handling; the copy in the
    # ARM64 redist is an x64 image, and native ARM64 code never imports it.
    if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "ARM64")
      list(FILTER CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS EXCLUDE REGEX "/vcruntime140_1\\.dll$")
    endif()
    install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION . COMPONENT runtime)
  endif()
endfunction()
