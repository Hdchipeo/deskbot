cmake_minimum_required(VERSION 3.24)
project(nemo_voice_dsp LANGUAGES CXX)

include(FetchContent)
# Match the portable FFT backend used for the P1A benchmark.
set(SIGNALSMITH_USE_ACCELERATE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG de55e6a50ffcf6f8f43f649692d94691c7025151)
FetchContent_MakeAvailable(linear)
FetchContent_Declare(stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG a670068d9aeb64913331d5cc29337b19a457a7df)
FetchContent_MakeAvailable(stretch)

add_executable(nemo-voice-dsp voice_dsp_worker.cpp)
target_compile_features(nemo-voice-dsp PRIVATE cxx_std_17)
target_link_libraries(nemo-voice-dsp PRIVATE signalsmith-stretch)
install(TARGETS nemo-voice-dsp RUNTIME DESTINATION bin)
install(FILES "${linear_SOURCE_DIR}/LICENSE.txt"
    DESTINATION share/nemo-voice-dsp RENAME signalsmith-linear-LICENSE.txt)
install(FILES "${stretch_SOURCE_DIR}/LICENSE.txt"
    DESTINATION share/nemo-voice-dsp RENAME signalsmith-stretch-LICENSE.txt)
