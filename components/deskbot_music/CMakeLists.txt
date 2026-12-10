if(ESP_PLATFORM)
    idf_component_register(
        SRCS
            "src/deskbot_fft256.cpp"
            "src/deskbot_onset.cpp"
            "src/deskbot_tempo_tracker.cpp"
            "src/deskbot_meter_analyzer.cpp"
            "src/deskbot_genre_classifier.cpp"
            "src/deskbot_music_analyzer.cpp"
            "src/deskbot_dance_engine.cpp"
        INCLUDE_DIRS "include"
        PRIV_REQUIRES heap
    )
else()
    add_library(deskbot_music STATIC
        src/deskbot_fft256.cpp
        src/deskbot_onset.cpp
        src/deskbot_tempo_tracker.cpp
        src/deskbot_meter_analyzer.cpp
        src/deskbot_genre_classifier.cpp
        src/deskbot_music_analyzer.cpp
        src/deskbot_dance_engine.cpp
    )
    target_include_directories(deskbot_music PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_compile_features(deskbot_music PUBLIC cxx_std_17)
    target_compile_options(deskbot_music PRIVATE -Wall -Wextra -Wpedantic)
endif()
