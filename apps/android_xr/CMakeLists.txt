cmake_minimum_required(VERSION 3.22)
project(dve_android_xr LANGUAGES C CXX)
if(NOT ANDROID OR NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Use the Android NDK toolchain with ANDROID_ABI=arm64-v8a")
endif()
set(OPENXR_SDK "" CACHE PATH "OpenXR-SDK checkout")
if(NOT EXISTS "${OPENXR_SDK}/include/openxr/openxr.h")
    message(FATAL_ERROR "Set OPENXR_SDK to an OpenXR-SDK checkout")
endif()
set(OPENXR_LOADER "" CACHE FILEPATH "Android arm64 libopenxr_loader.so")
if(NOT EXISTS "${OPENXR_LOADER}")
    message(FATAL_ERROR "Build the Android OpenXR loader and set OPENXR_LOADER")
endif()
add_library(openxr_loader SHARED IMPORTED)
set_target_properties(openxr_loader PROPERTIES IMPORTED_LOCATION "${OPENXR_LOADER}")
set(glue "${CMAKE_ANDROID_NDK}/sources/android/native_app_glue")
set(root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
add_library(dve_xr_smoke SHARED smoke.cpp "${glue}/android_native_app_glue.c"
    ${root}/src/xr/openxr_configuration.cpp
    ${root}/src/xr/openxr_driver.cpp
    ${root}/src/xr/openxr_events.cpp
    ${root}/src/xr/openxr_resources.cpp
    ${root}/src/xr/openxr_stereo_renderer.cpp
    ${root}/src/xr/openxr_views.cpp
    ${root}/src/xr/openxr_vulkan.cpp
    ${root}/src/xr/projection.cpp
    ${root}/src/xr/session_loop.cpp)
target_compile_features(dve_xr_smoke PRIVATE cxx_std_17)
target_include_directories(dve_xr_smoke PRIVATE "${root}/include" "${OPENXR_SDK}/include" "${glue}")
target_link_libraries(dve_xr_smoke PRIVATE openxr_loader android log vulkan)
target_link_options(dve_xr_smoke PRIVATE "-Wl,-u,ANativeActivity_onCreate")
