add_executable(aoa_touch
  main.cpp
  cli_options.cpp
)
target_link_libraries(aoa_touch PRIVATE android_macro_player_core)
android_macro_player_add_app(aoa_touch)
