if(ESP_PLATFORM)
    idf_component_register(
        SRCS
            "src/deskbot_sound_bank.cpp"
            "src/deskbot_r2d2_synth.cpp"
            "src/deskbot_audio_engine.cpp"
        INCLUDE_DIRS "include"
        REQUIRES deskbot_eyes
    )
else()
    add_library(deskbot_audio STATIC
        src/deskbot_sound_bank.cpp
        src/deskbot_r2d2_synth.cpp
        src/deskbot_audio_engine.cpp
    )
    target_include_directories(deskbot_audio PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(deskbot_audio PUBLIC
        deskbot_eyes
    )
    target_compile_features(deskbot_audio PUBLIC cxx_std_17)
    target_compile_options(deskbot_audio PRIVATE -Wall -Wextra -Wpedantic)
endif()
