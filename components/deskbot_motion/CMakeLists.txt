if(ESP_PLATFORM)
    idf_component_register(
        SRCS "src/deskbot_motion.cpp"
        INCLUDE_DIRS "include"
        REQUIRES deskbot_eyes
    )
else()
    add_library(deskbot_motion STATIC
        src/deskbot_motion.cpp
    )
    target_include_directories(deskbot_motion PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(deskbot_motion PUBLIC deskbot_eyes)
    target_compile_features(deskbot_motion PUBLIC cxx_std_17)
endif()
