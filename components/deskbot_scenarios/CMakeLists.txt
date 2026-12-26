if(ESP_PLATFORM)
    idf_component_register(
        SRCS
            "src/deskbot_pixel_sprites.cpp"
            "src/deskbot_icon_atlas.cpp"
            "src/deskbot_builtin_scenarios.cpp"
            "src/deskbot_scenario_codec.cpp"
            "src/deskbot_scenario_engine.cpp"
            "src/deskbot_acting.cpp"
            "src/deskbot_servo_plan.cpp"
            "src/deskbot_rig_registry.cpp"
            "src/deskbot_idle_director.cpp"
            "src/deskbot_autoplay.cpp"
            "src/deskbot_graphics_v2_director.cpp"
            "src/deskbot_nga1_reader.cpp"
            "src/deskbot_nga1_streamer.cpp"
            "src/deskbot_graphics_v2_compositor.cpp"
        INCLUDE_DIRS "include"
        REQUIRES deskbot_eyes deskbot_motion deskbot_audio deskbot_music lvgl__lvgl
    )
else()
    add_library(deskbot_scenarios STATIC
        src/deskbot_pixel_sprites.cpp
        src/deskbot_icon_atlas.cpp
        src/deskbot_builtin_scenarios.cpp
        src/deskbot_scenario_codec.cpp
        src/deskbot_scenario_engine.cpp
        src/deskbot_acting.cpp
        src/deskbot_servo_plan.cpp
        src/deskbot_rig_registry.cpp
        src/deskbot_idle_director.cpp
        src/deskbot_autoplay.cpp
        src/deskbot_graphics_v2_director.cpp
        src/deskbot_nga1_reader.cpp
        src/deskbot_nga1_streamer.cpp
        src/deskbot_graphics_v2_compositor.cpp
    )
    target_include_directories(deskbot_scenarios PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(deskbot_scenarios PUBLIC
        deskbot_eyes
        deskbot_motion
        deskbot_audio
        deskbot_music
        lvgl
    )
    target_compile_features(deskbot_scenarios PUBLIC cxx_std_17)
    target_compile_options(deskbot_scenarios PRIVATE -Wall -Wextra -Wpedantic)
endif()
