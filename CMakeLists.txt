cmake_minimum_required(VERSION 3.22)
project(LyricPad VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
  add_compile_options(/utf-8)
endif()
include(FetchContent)
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(juce)
juce_add_plugin(LyricPad
  PRODUCT_NAME "LyricPad"
  COMPANY_NAME "LyricPad"
  PLUGIN_MANUFACTURER_CODE Lyrc
  PLUGIN_CODE Lpad
  FORMATS VST3
  NEEDS_WEBVIEW2 TRUE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE)
target_sources(LyricPad PRIVATE Source/Plugin.cpp)
target_compile_definitions(LyricPad PUBLIC
  JUCE_WEB_BROWSER=1 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
target_link_libraries(LyricPad PRIVATE juce::juce_audio_utils juce::juce_gui_extra
  PUBLIC juce::juce_recommended_config_flags)
