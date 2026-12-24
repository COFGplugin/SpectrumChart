cmake_minimum_required(VERSION 3.22)
project(SpectrumChart VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(DEFINED JUCE_DIR_LOCAL)
  add_subdirectory(${JUCE_DIR_LOCAL} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(SpectrumChart
  COMPANY_NAME "Nivel Audio"
  PLUGIN_MANUFACTURER_CODE Nvla
  PLUGIN_CODE Spch
  FORMATS VST3
  PRODUCT_NAME "Spectrum Chart"
  VST3_CATEGORIES Analyzer Fx
  NEEDS_WEBVIEW2 TRUE
  NEEDS_WEB_BROWSER TRUE)

juce_add_binary_data(Assets SOURCES web/spectrum_chart.html web/html2canvas.min.js Source/bridge.js)
set_target_properties(Assets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_sources(SpectrumChart PRIVATE Source/Plugin.cpp)
target_compile_definitions(SpectrumChart PUBLIC
  JUCE_WEB_BROWSER=1 JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1 JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(SpectrumChart
  PRIVATE Assets juce::juce_audio_utils juce::juce_gui_extra
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
