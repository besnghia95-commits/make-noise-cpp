cmake_minimum_required(VERSION 3.24)
project(MakeNoiseStage1 VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  message(WARNING "Stage1 targets Windows/MSVC x64; configure only for source inspection on other OS")
endif()
include(FetchContent)
# JUCE 9.0.4 per Stage0 proposal; verify latest security patch + licence before release build.
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_gui_app(MakeNoiseStage1 PRODUCT_NAME "Make Noise Stage 1" COMPANY_NAME "Make Noise")
target_sources(MakeNoiseStage1 PRIVATE
  Source/Main.cpp Source/MainComponent.cpp Source/AudioEngine.cpp
  Source/WinMmBackend.cpp Source/WasapiBackend.cpp Source/AsioBackend.cpp
  Source/LoopbackAnalyzer.cpp) # PinkNoise header-only
target_compile_definitions(MakeNoiseStage1 PRIVATE
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ASIO=1 JUCE_WASAPI=0 JUCE_DIRECTSOUND=0
  JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(MakeNoiseStage1 PRIVATE
  juce::juce_gui_basics juce::juce_audio_devices juce::juce_audio_formats juce::juce_dsp
  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags
  winmm ole32 ksuser avrt)
if(MSVC)
  target_compile_options(MakeNoiseStage1 PRIVATE /W4 /permissive- /utf-8)
  set_property(TARGET MakeNoiseStage1 PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
