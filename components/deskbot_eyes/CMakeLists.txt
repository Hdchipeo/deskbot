if(ESP_PLATFORM)
    idf_component_register(
        SRCS "src/deskbot_eyes.cpp"
             "src/deskbot_eye_sdf.cpp"
             "src/deskbot_touch_gesture.cpp"
        INCLUDE_DIRS "include"
        REQUIRES lvgl__lvgl
    )
else()
    add_library(deskbot_eyes STATIC
        src/deskbot_eyes.cpp
        src/deskbot_eye_sdf.cpp
        src/deskbot_touch_gesture.cpp
    )
    target_include_directories(deskbot_eyes PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(deskbot_eyes PUBLIC lvgl)
    target_compile_features(deskbot_eyes PUBLIC cxx_std_17)
endif()
