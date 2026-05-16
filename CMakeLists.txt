cmake_minimum_required(VERSION 3.15.0)

project(MeterTalk VERSION 1.0.0)

# Path to the Steinberg VST3 SDK checkout. When this project lives next to the
# SDK folders, the default "../" value is enough. Otherwise pass:
# -DVST3_SDK_ROOT=C:/path/to/vst3sdk
set(VST3_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "Path to Steinberg VST3 SDK root")

# CTRLSpeech static library. The repository includes the Windows library under
# lib/ by default, but this can be overridden when needed.
set(CTRLSPEECH_LIB "${CMAKE_CURRENT_SOURCE_DIR}/lib/CTRLSpeech.lib" CACHE FILEPATH "Path to CTRLSpeech.lib")

# All SMTG settings must be set before adding the SDK.
set(SMTG_CREATE_VST3_SYMBOLIC_LINK OFF CACHE BOOL "Disable symlink" FORCE)
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "Disable plugin symlink" FORCE)
set(SMTG_PLUGIN_TARGET_PATH "${CMAKE_BINARY_DIR}/VST3_Local" CACHE PATH "Local path" FORCE)
set(SMTG_USE_STATIC_CRT ON CACHE BOOL "Use static CRT" FORCE)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)

# CTRLSpeech is built with the static MSVC runtime, so keep this project aligned.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT EXISTS "${VST3_SDK_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "VST3_SDK_ROOT does not point to a Steinberg VST3 SDK checkout: ${VST3_SDK_ROOT}")
endif()

add_subdirectory(${VST3_SDK_ROOT} ${CMAKE_BINARY_DIR}/vst3sdk_build)

set(target MeterTalk)

set(vst3_sources
    source/version.h
    source/cids.h
    source/MeterTalkEntry.cpp
    source/MeterTalkController.h
    source/MeterTalkController.cpp
    source/MeterTalkProcessor.h
    source/MeterTalkProcessor.cpp
    source/EbuR128Lufs.h
    source/EbuR128Lufs.cpp
    source/IntegratedLufs.h
    source/IntegratedLufs.cpp
    source/PeakMeter.h
    source/SpeechManager.h
    source/SpeechManager.cpp
)

smtg_add_vst3plugin(${target} ${vst3_sources})

target_include_directories(${target} PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/fft
    ${VST3_SDK_ROOT}
)

target_link_libraries(${target} PRIVATE sdk)

if(MSVC)
    if(NOT CTRLSPEECH_LIB OR NOT EXISTS "${CTRLSPEECH_LIB}")
        message(FATAL_ERROR "CTRLSpeech.lib was not found. Expected ${CMAKE_CURRENT_SOURCE_DIR}/lib/CTRLSpeech.lib or pass -DCTRLSPEECH_LIB=C:/path/to/CTRLSpeech.lib.")
    endif()

    target_link_libraries(${target} PUBLIC "${CTRLSPEECH_LIB}")
    target_link_libraries(${target} PRIVATE winhttp)
endif()

add_executable(MeterTalkLufsCheck
    tools/lufs_reference_check.cpp
    source/EbuR128Lufs.cpp
    source/IntegratedLufs.cpp
)

target_compile_features(MeterTalkLufsCheck PRIVATE cxx_std_17)

target_include_directories(MeterTalkLufsCheck PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/source
)
