add_executable(aoa_record
  main.cpp
  cli_options.cpp
)
target_link_libraries(aoa_record PRIVATE android_macro_player_core)
android_macro_player_add_app(aoa_record)
