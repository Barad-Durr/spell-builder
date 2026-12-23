cmake_minimum_required(VERSION 3.22)

# Mac: one build that works on both Apple Silicon and Intel Macs
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()
# Windows: link the C++ runtime statically, so users do not need to install anything extra
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(SpellBuilder VERSION 1.2.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
if(DEFINED SPB_JUCE_DIR)
    add_subdirectory(${SPB_JUCE_DIR} juce)
else()
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# On a Mac, copy the finished plugin into the plugin folders automatically (not on build servers).
if(APPLE)
    option(SPB_COPY "Copy plugin to the system plugin folders after build" ON)
else()
    option(SPB_COPY "Copy plugin to the system plugin folders after build" OFF)
endif()

if(APPLE)
    set(SPB_FORMATS AU VST3)
else()
    set(SPB_FORMATS VST3)
endif()

juce_add_plugin(SpellBuilder
    COMPANY_NAME "Alien Audio"
    BUNDLE_ID com.alienaudio.spellbuilder
    PLUGIN_MANUFACTURER_CODE Alna
    PLUGIN_CODE Spb1
    FORMATS ${SPB_FORMATS}
    PRODUCT_NAME "Spell Builder"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD ${SPB_COPY})

juce_add_binary_data(SpellAssets SOURCES
    assets/Cinzel-Bold.ttf
    assets/static_FIRE.jpg
    assets/static_LIGHTNING.jpg
    assets/static_ARCANE.jpg
    assets/static_HOLY.jpg
    assets/static_ICE.jpg
    assets/static_EARTH.jpg
    assets/static_DARK.jpg
    assets/static_NATURE.jpg
    assets/static_COMBO.jpg)

target_sources(SpellBuilder PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(SpellBuilder PRIVATE Source)

target_compile_definitions(SpellBuilder PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SpellBuilder
    PRIVATE
        SpellAssets
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
