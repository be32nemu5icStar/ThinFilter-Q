cmake_minimum_required(VERSION 3.22)

project(ThingEQ VERSION 1.0.2)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(DEFAULT_JUCE_DIR "$ENV{JUCE_DIR}")
if (DEFAULT_JUCE_DIR STREQUAL "")
    set(DEFAULT_JUCE_DIR "/Users/bestunemusic/Documents/JUCE")
endif()

set(JUCE_DIR "${DEFAULT_JUCE_DIR}" CACHE PATH "Path to JUCE framework root directory")

add_subdirectory("${JUCE_DIR}" JUCE)

juce_add_plugin(ThingEQ
    COMPANY_NAME "Bestune Music"
    BUNDLE_ID "com.bestunemusic.thingeq"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    PLUGIN_MANUFACTURER_CODE Btmu
    PLUGIN_CODE ThEQ
    FORMATS VST3
    PRODUCT_NAME "ThingEQ")

target_sources(ThingEQ
    PRIVATE
        Source/EQParameters.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h)

target_compile_definitions(ThingEQ
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_include_directories(ThingEQ PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/JuceLibraryCode")

target_link_libraries(ThingEQ
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
