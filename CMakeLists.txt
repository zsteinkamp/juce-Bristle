cmake_minimum_required(VERSION 3.22)

project(Bristle VERSION 2027.1.1)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

set(BR_JUCE_TAG "8.0.15" CACHE STRING "JUCE git tag to build against")

include(FetchContent)
FetchContent_Declare(
  JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG ${BR_JUCE_TAG}
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

file(GLOB BR_RESOURCES CONFIGURE_DEPENDS Resources/impulses/*.wav Resources/about/*)
juce_add_binary_data(BristleData SOURCES ${BR_RESOURCES})

juce_add_plugin(Bristle
  COMPANY_NAME "Zack Steinkamp"
  COMPANY_WEBSITE "https://plugins.steinkamp.us"
  BUNDLE_ID us.steinkamp.Bristle
  PLUGIN_MANUFACTURER_CODE Zstk
  PLUGIN_CODE Brsl
  PRODUCT_NAME "Bristle"
  FORMATS VST3 AU Standalone
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument Sampler
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
)

# https://bitbucket.org/jpommier/pffft (67a4a6a), unmodified
add_library(pffft STATIC ThirdParty/pffft/pffft.c)
target_include_directories(pffft PUBLIC ThirdParty/pffft)
set_target_properties(pffft PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(BR_SOURCES Source/Impulse.cpp Source/Engine.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp
  Source/AboutPanel.cpp Source/UpdateCheck.cpp)
set(BR_DEFS BR_VERSION="${PROJECT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

target_sources(Bristle PRIVATE ${BR_SOURCES})
target_compile_definitions(Bristle PUBLIC ${BR_DEFS})
target_link_libraries(Bristle
  PRIVATE BristleData pffft juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags
)

# JUCE signs the bundles, then writes moduleinfo.json into the VST3, which breaks
# the signature, and Live refuses to load it. So sign again as the last step.
if(APPLE)
  foreach(format VST3 AU)
    add_custom_command(TARGET Bristle_${format} POST_BUILD
      COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:Bristle_${format}>"
      COMMAND codesign --verify --strict "$<TARGET_BUNDLE_DIR:Bristle_${format}>"
      VERBATIM)
  endforeach()
endif()

# Offline checks: ./build/BristleTests_artefacts/Release/BristleTests [section]
juce_add_console_app(BristleTests PRODUCT_NAME "BristleTests")
target_sources(BristleTests PRIVATE Tests/Tests.cpp ${BR_SOURCES})
if(MSVC)
  target_link_options(BristleTests PRIVATE /STACK:67108864) # it keeps whole processors on the stack
endif()
target_compile_definitions(BristleTests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="Bristle" ${BR_DEFS})
target_link_libraries(BristleTests PRIVATE BristleData pffft juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
