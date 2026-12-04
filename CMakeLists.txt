cmake_minimum_required(VERSION 3.22)
project(Sound VERSION 0.5.0 LANGUAGES C CXX)

include(CTest)
option(SOUND_ENABLE_JACK "Build JACK support on Linux (requires JACK headers)" ON)
set(SOUND_JUCE_SOURCE "" CACHE PATH "Use an existing JUCE 8.0.12 checkout")

if(SOUND_JUCE_SOURCE)
    add_subdirectory("${SOUND_JUCE_SOURCE}" juce)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                             GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_gui_app(Sound PRODUCT_NAME "Sound"
    COMPANY_NAME "Sound" BUNDLE_ID "app.sound.workspace"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Sound использует микрофон для мониторинга и записи.")
target_sources(Sound PRIVATE src/Main.cpp src/Workspace.cpp src/Plots.cpp src/AudioEngine.cpp src/Timeline.cpp src/Clips.cpp src/Processing.cpp src/Pitch.cpp src/NoiseReduction.cpp src/EffectsPanel.cpp src/LiveSpectrum.cpp src/SpectralTools.cpp src/AdvancedPanels.cpp)
target_compile_features(Sound PRIVATE cxx_std_20)
juce_add_binary_data(SoundManual HEADER_NAME SoundManual.h NAMESPACE SoundManual SOURCES MANUAL.txt)
target_compile_definitions(Sound PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 SOUND_VERSION="${PROJECT_VERSION}")
target_link_libraries(Sound PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags SoundManual)
if(WIN32)
    target_compile_definitions(Sound PRIVATE JUCE_ASIO=1)
    if(MSVC)
        target_compile_options(Sound PRIVATE /utf-8)
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND SOUND_ENABLE_JACK)
    target_compile_definitions(Sound PRIVATE JUCE_JACK=1 JUCE_JACK_CLIENT_NAME="Sound")
endif()

if(BUILD_TESTING)
    add_executable(sound_dsp_tests tests/DspTests.cpp)
    target_compile_features(sound_dsp_tests PRIVATE cxx_std_20)
    target_include_directories(sound_dsp_tests PRIVATE src)
    add_test(NAME sound_dsp COMMAND sound_dsp_tests)
endif()
