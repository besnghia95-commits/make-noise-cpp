cmake_minimum_required(VERSION 3.24)
project(MakeNoiseStage1 VERSION 0.9.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT WIN32)
  message(WARNING "Stage1 targets Windows/MSVC x64; configure only for source inspection on other OS")
elseif(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Make Noise is Windows x64 only; this configure is not 64-bit (CMAKE_SIZEOF_VOID_P=${CMAKE_SIZEOF_VOID_P}). Re-configure with -A x64.")
elseif(CMAKE_SYSTEM_PROCESSOR AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|X86_64)$")
  message(FATAL_ERROR "Make Noise is Windows x64 only; CMAKE_SYSTEM_PROCESSOR=${CMAKE_SYSTEM_PROCESSOR} is not x64.")
endif()
include(FetchContent)
# JUCE 9.0.7 (latest release 2026-12-07). Dual licence: AGPLv3 OR JUCE Licence.
# Not yet purchased and not yet commercially released: before any commercial
# release choose AGPLv3 (with its source obligations) or the free JUCE Licence
# Starter tier while revenue stays under its threshold (check current EULA,
# splash/branding and threshold at release time); above it, buy Indie/Pro.
# Assertions left at JUCE defaults: Debug keeps jassert, Release NDEBUG
# disables it (JUCE/MSVC default); do not rely on jassert in Release.
# Pinned by immutable commit, not the mutable 9.0.7 tag name: commit below
# is the 9.0.7 tag target (raw files at tag and commit verified identical
# 2026-12-29: CMakeLists.txt, juce_core.h/.cpp, juce_gui_basics.h, CHANGE_LIST.md).
# No GIT_SHALLOW: shallow clone is only reliable for a branch/tag tip, so
# pairing it with a commit-hash GIT_TAG is not an immutable pin (configure
# can fail, or silently depend on the 9.0.7 tag). Full clone of the pinned
# commit is slower on first configure; the vòng B workflow successor should
# raise the Configure step timeout above the vòng A 8 minutes (e.g. 15)
# instead of re-adding GIT_SHALLOW. Do not edit the vòng A workflow for this.
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a)
FetchContent_MakeAvailable(JUCE)
# Giai doan 9: ten san pham/version khop Main.cpp (Make Noise 0.9.0),
# icon exe = logo V song bien da chot (Assets/MakeNoise-icon.png).
juce_add_gui_app(MakeNoiseStage1 PRODUCT_NAME "Make Noise" COMPANY_NAME "Make Noise"
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/MakeNoise-icon.png"
  ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/MakeNoise-icon.png")
juce_generate_juce_header(MakeNoiseStage1)
target_sources(MakeNoiseStage1 PRIVATE
  Source/Main.cpp Source/MainComponent.cpp Source/CommandBar.cpp Source/UiTheme.cpp Source/MenuBuilder.cpp Source/GraphPaint.cpp Source/Stage5.cpp Source/Stage6.cpp Source/Stage7.cpp Source/Stage8.cpp Source/Stage9.cpp Source/SettingsStore.cpp Source/CaptureStore.cpp Source/ConfigSnapshot.cpp Source/SplCalibrator.cpp Source/LiveIR.cpp Source/AudioEngine.cpp
  Source/WinMmBackend.cpp Source/WasapiBackend.cpp Source/AsioBackend.cpp
  Source/LoopbackAnalyzer.cpp Source/SpectrumEngine.cpp Source/TFEngine.cpp) # PinkNoise header-only
# ASIO SDK (Steinberg, downloaded separately - not redistributed in this repo).
# Pass -DASIO_SDK_PATH=<sdk root containing common/iasiodrv.h> (CI does this).
set(ASIO_SDK_PATH "" CACHE PATH "Root of Steinberg ASIO SDK (contains common/iasiodrv.h)")
if(ASIO_SDK_PATH)
  if(NOT EXISTS "${ASIO_SDK_PATH}/common/iasiodrv.h")
    message(FATAL_ERROR "ASIO_SDK_PATH=${ASIO_SDK_PATH} but common/iasiodrv.h not found there")
  endif()
  # JUCE module sources compile into this target, so the ASIO include path
  # stays scoped to it instead of leaking to every later target.
  target_include_directories(MakeNoiseStage1 PRIVATE "${ASIO_SDK_PATH}/common")
else()
  message(WARNING "ASIO_SDK_PATH not set: JUCE_ASIO=1 build will fail on missing iasiodrv.h; download ASIO SDK from Steinberg and pass -DASIO_SDK_PATH=<sdk root>")
endif()
target_compile_definitions(MakeNoiseStage1 PRIVATE
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ASIO=1 JUCE_WASAPI=0 JUCE_DIRECTSOUND=0
  # LICENCE DEBT: splash off is only valid under a licence tier that allows
  # it; chốt AGPLv3 vs JUCE Licence (splash/branding/threshold) before sale.
  JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(MakeNoiseStage1 PRIVATE
  juce::juce_gui_basics juce::juce_gui_extra juce::juce_audio_devices juce::juce_audio_formats juce::juce_dsp
  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags
  winmm ole32 ksuser avrt psapi)
if(MSVC)
  target_compile_options(MakeNoiseStage1 PRIVATE /W4 /permissive- /utf-8)
  set_property(TARGET MakeNoiseStage1 PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
