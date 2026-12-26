if(ESP_PLATFORM)
    idf_component_register(
        SRCS "src/deskbot_imu_engine.cpp"
        INCLUDE_DIRS "include"
    )
else()
    add_library(deskbot_imu STATIC
        src/deskbot_imu_engine.cpp
    )
    target_include_directories(deskbot_imu PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_compile_features(deskbot_imu PUBLIC cxx_std_17)
    target_compile_options(deskbot_imu PRIVATE -Wall -Wextra -Wpedantic)
endif()
