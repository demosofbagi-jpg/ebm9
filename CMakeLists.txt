cmake_minimum_required (VERSION 3.22)
set (CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
project (EBM9 VERSION 1.0.0 LANGUAGES C CXX)
set (CMAKE_CXX_STANDARD 17)

include (FetchContent)
FetchContent_Declare (JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable (JUCE)

juce_add_plugin (EBM9
    PRODUCT_NAME "EBM-9"
    COMPANY_NAME "EBM Instruments"
    BUNDLE_ID com.ebminstruments.ebm9
    PLUGIN_MANUFACTURER_CODE Ebmi
    PLUGIN_CODE Ebm9
    FORMATS AU VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    NEEDS_WEB_BROWSER TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    VST3_CATEGORIES Instrument Drum)

target_sources (EBM9 PRIVATE Source/Engine.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)

juce_add_binary_data (EBM9Assets SOURCES
    UI/index.html
    UI/fonts/Archivo.ttf
    UI/fonts/Archivo-Italic.ttf
    UI/fonts/VT323.ttf)

target_compile_definitions (EBM9 PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries (EBM9
    PRIVATE EBM9Assets juce::juce_audio_utils juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
