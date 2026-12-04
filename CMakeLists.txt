cmake_minimum_required(VERSION 3.22)
project(BarometerXL VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: a local checkout (-DJUCE_DIR=...) or fetched from GitHub (CI)
if(JUCE_DIR)
  add_subdirectory(${JUCE_DIR} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

option(BXL_WEB_UI "Build the WebView interface" ON)

juce_add_plugin(BarometerXL
  COMPANY_NAME "Days93"
  BUNDLE_ID "com.days93.barometerxl"
  PLUGIN_MANUFACTURER_CODE Dy93
  PLUGIN_CODE Bxl1
  PRODUCT_NAME "Barometer XL"
  FORMATS AU VST3 Standalone
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  NEEDS_WEB_BROWSER ${BXL_WEB_UI}
  COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(BarometerXLData SOURCES Source/ui/index.html)

target_sources(BarometerXL PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginEditor.cpp
  Source/dsp/TapeVoice.cpp
  Source/dsp/DelayEngine.cpp
  Source/ctl/Controller.cpp
  Source/State.cpp)

target_compile_definitions(BarometerXL PUBLIC
  JUCE_WEB_BROWSER=$<BOOL:${BXL_WEB_UI}>
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0
  $<$<PLATFORM_ID:Linux>:JUCE_JACK=1>   # Linux test builds only: a virtual sound card (jackd -d dummy)
  BXL_WEB_UI=$<BOOL:${BXL_WEB_UI}>)

target_link_libraries(BarometerXL PRIVATE
  BarometerXLData
  juce::juce_audio_utils
  juce::juce_gui_extra
  juce::juce_dsp
  juce::juce_osc
  PUBLIC
  juce::juce_recommended_config_flags
  juce::juce_recommended_lto_flags)

# Linux smoke test (not built on macOS CI): runs the processor headless
if(BXL_SMOKE)
  juce_add_console_app(BxlSmoke PRODUCT_NAME "BxlSmoke")
  target_sources(BxlSmoke PRIVATE tests/smoke.cpp Source/State.cpp Source/PluginProcessor.cpp Source/dsp/TapeVoice.cpp Source/dsp/DelayEngine.cpp Source/ctl/Controller.cpp)
  target_compile_definitions(BxlSmoke PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 BXL_WEB_UI=0 BXL_NO_EDITOR=1 JucePlugin_Name="BarometerXL" JUCE_USE_CURL=0)
  target_link_libraries(BxlSmoke PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_utils juce::juce_dsp juce::juce_osc)
endif()
