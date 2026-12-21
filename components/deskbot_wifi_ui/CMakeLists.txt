if(ESP_PLATFORM)
    idf_component_register(
        SRCS "src/deskbot_round_keyboard.cpp"
             "src/deskbot_quick_drawer.cpp"
             "src/deskbot_wifi_ui.cpp"
             "src/deskbot_imu_monitor_ui.cpp"
        INCLUDE_DIRS "include"
        REQUIRES lvgl__lvgl
    )
else()
    add_library(deskbot_wifi_ui STATIC
        src/deskbot_round_keyboard.cpp
        src/deskbot_quick_drawer.cpp
        src/deskbot_wifi_ui.cpp
        src/deskbot_imu_monitor_ui.cpp
    )
    target_include_directories(deskbot_wifi_ui PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(deskbot_wifi_ui PUBLIC lvgl)
    target_compile_features(deskbot_wifi_ui PUBLIC cxx_std_17)
    target_compile_options(deskbot_wifi_ui PRIVATE -Wall -Wextra -Wpedantic)
endif()
