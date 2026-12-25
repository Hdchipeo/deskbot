if(ESP_PLATFORM)
    idf_component_register(
        SRCS "src/deskbot_eyes.cpp"
             "src/deskbot_eye_sdf.cpp"
             "src/deskbot_touch_gesture.cpp"
        INCLUDE_DIRS "include"
        REQUIRES lvgl__lvgl
    )
    # Rev.12.2: IEEE-754 bit-exact -O3 + -fno-math-errno (NO -ffast-math) lets Xtensa LX7 emit hardware sqrt.
    set_source_files_properties(src/deskbot_eye_sdf.cpp PROPERTIES COMPILE_OPTIONS "-O3;-fno-math-errno")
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
