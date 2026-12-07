cmake_minimum_required(VERSION 3.22)

project(CZ2027 VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment version")

# Optional: pass -DJUCE_PATH=/path/to/JUCE to use a local JUCE checkout
set(JUCE_PATH "" CACHE PATH "Optional path to local JUCE directory")

if(JUCE_PATH AND EXISTS "${JUCE_PATH}/CMakeLists.txt")
    add_subdirectory("${JUCE_PATH}" JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        9.0.6
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

include(FetchContent)
FetchContent_Declare(
    clap-juce-extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG        main
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(clap-juce-extensions)

juce_add_plugin(CZ2027
    COMPANY_NAME                "0eq00"
    COMPANY_WEBSITE             "https://github.com/0eq00"
    BUNDLE_ID                   "com.0eq00.cz2027"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    PLUGIN_MANUFACTURER_CODE    Manu
    PLUGIN_CODE                 Z27o
    FORMATS                     VST3 Standalone
    PRODUCT_NAME                "CZ-2027"
)

clap_juce_extensions_plugin(
    TARGET          CZ2027
    CLAP_ID         "com.0eq00.cz2027"
    CLAP_FEATURES   instrument synthesizer
)

juce_generate_juce_header(CZ2027)

target_sources(CZ2027
    PRIVATE
        Source/CZ1Engine.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
)

target_include_directories(CZ2027
    PRIVATE
        Source
)

target_compile_definitions(CZ2027
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_ASIO=1
)

if(MSVC)
    target_compile_options(CZ2027 PRIVATE /utf-8)
endif()

target_link_libraries(CZ2027
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_plugin_client
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
