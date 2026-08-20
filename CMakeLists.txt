# This file is part of the FidelityFX SDK.
#
# Copyright (C) 2024 Advanced Micro Devices, Inc.
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files(the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions :
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
# THE SOFTWARE.

cmake_minimum_required(VERSION 3.23)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(FFX_FSR3 ON)
set(FFX_FSR2 ON)
set(FFX_API_BACKEND VK_X64 CACHE STRING "FidelityFX backend to build")

if(POLICY CMP0147)
    # parallel custom command builds (used for shader compilation)
    cmake_policy(SET CMP0147 NEW)
endif()

if(NOT FFX_API_BACKEND STREQUAL VK_X64)
    message(FATAL_ERROR "Only VK_X64 is supported in this GLSL-only build")
endif()

message(STATUS "FFX_API_BACKEND is ${FFX_API_BACKEND}")
message(STATUS "Building FidelityFX SDK with VK backend")

# Pull in VK-only toolchain definitions.
include(toolchain.cmake)

project(FidelityFX-SDK_VK_x64)

# Set platform. Non-Visual Studio generators do not expose a platform, so VK defaults to x64.
if(DEFINED CMAKE_VS_PLATFORM_NAME AND NOT CMAKE_VS_PLATFORM_NAME STREQUAL "")
    set(_FFX_DETECTED_PLATFORM ${CMAKE_VS_PLATFORM_NAME})
elseif(DEFINED CMAKE_GENERATOR_PLATFORM AND NOT CMAKE_GENERATOR_PLATFORM STREQUAL "")
    set(_FFX_DETECTED_PLATFORM ${CMAKE_GENERATOR_PLATFORM})
else()
    set(_FFX_DETECTED_PLATFORM "x64")
endif()

if(_FFX_DETECTED_PLATFORM STREQUAL "x64" OR CMAKE_EXE_LINKER_FLAGS STREQUAL "/machine:x64")
    set(FFX_PLATFORM_NAME x64)
else()
    message(FATAL_ERROR "Unsupported target platform \"${_FFX_DETECTED_PLATFORM}\"; this GLSL-only build supports VK_X64 only")
endif()

set(FFX_API_VK ON)

# Pre-compile shaders.
set(FFX_AUTO_COMPILE_SHADERS ON CACHE BOOL "Compile shaders automatically as a prebuild step.")

if(CMAKE_GENERATOR STREQUAL "Ninja")
    set(USE_DEPFILE TRUE)
else()
    set(USE_DEPFILE FALSE)
endif()

if(MSVC)
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} /Z7 /Od")
endif()

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_DEBUG ${CMAKE_HOME_DIRECTORY}/bin/ffx_sdk/)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELEASE ${CMAKE_HOME_DIRECTORY}/bin/ffx_sdk/)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELWITHDEBINFO ${CMAKE_HOME_DIRECTORY}/bin/ffx_sdk/)

if(FFX_BUILD_AS_DLL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_HOME_DIRECTORY}/bin/ffx_sdk/)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_HOME_DIRECTORY}/bin/ffx_sdk/)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO ${CMAKE_HOME_DIRECTORY}/bin/ffx_sdk/)
    set_property(DIRECTORY APPEND PROPERTY COMPILE_DEFINITIONS FFX_BUILD_AS_DLL)
endif()

if(FFX_FSR3)
    option(FFX_FSR3UPSCALER "Build FFX FSR3 Upscaler API" ON)
endif()

if(FFX_SSSR)
    option(FFX_DENOISER "Build FFX Denoiser API" ON)
endif()

# Add required compile definitions.
if(WIN32)
    add_compile_definitions(_UNICODE)
    add_compile_definitions(UNICODE)
endif()
if(MSVC)
    add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
endif()

# Setup common variables.
set(FFX_INCLUDE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(FFX_LIB_PATH ${CMAKE_CURRENT_SOURCE_DIR}/libs)
set(FFX_BIN_PATH ${CMAKE_CURRENT_SOURCE_DIR}/bin/ffx_sdk)
set(FFX_SHARED_PATH ${CMAKE_CURRENT_SOURCE_DIR}/src/shared)
set(FFX_HOST_PATH ${CMAKE_CURRENT_SOURCE_DIR}/include/FidelityFX/host)
set(FFX_GPU_PATH ${CMAKE_CURRENT_SOURCE_DIR}/include/FidelityFX/gpu)
set(FFX_COMPONENTS_PATH ${CMAKE_CURRENT_SOURCE_DIR}/src/components)
set(FFX_HOST_BACKENDS_PATH ${FFX_HOST_PATH}/backends)
set(FFX_SRC_BACKENDS_PATH ${CMAKE_CURRENT_SOURCE_DIR}/src/backends)

set(FFX_SC_EXECUTABLE_OVERRIDE "" CACHE FILEPATH "Optional external FidelityFX shader compiler executable")
set(GLSLANG_VALIDATOR "" CACHE FILEPATH "Path to glslangValidator")

if(NOT GLSLANG_VALIDATOR)
    find_program(FFX_FOUND_GLSLANG_VALIDATOR
        NAMES glslangValidator glslangValidator.exe
        HINTS
            "$ENV{VULKAN_SDK}/Bin"
            "$ENV{VULKAN_SDK}/Bin32"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/ffx_shader_compiler/libs/glslangValidator/bin/x64")
    if(FFX_FOUND_GLSLANG_VALIDATOR)
        set(GLSLANG_VALIDATOR "${FFX_FOUND_GLSLANG_VALIDATOR}" CACHE FILEPATH "Path to glslangValidator" FORCE)
    endif()
endif()

if(NOT GLSLANG_VALIDATOR OR NOT EXISTS "${GLSLANG_VALIDATOR}")
    message(FATAL_ERROR "Could not find glslangValidator. Install the Vulkan SDK or pass -DGLSLANG_VALIDATOR=/path/to/glslangValidator")
endif()

# FidelityFX_SC resolution.
#
# Building the shader compiler inside this configure makes it a hard serial barrier:
# ffx_shader_permutations_vk depends on the FidelityFX_SC target, so not one of the
# thousands of shader permutations can start until it has compiled and linked. Windows
# has always avoided that by shipping a prebuilt binary in tools/binary_store; every
# other platform rebuilt it on each configure, which costs the most on build scripts
# that wipe the build directory. All platforms now look in the same store first and only
# fall back to building from source when it is missing.
if(CMAKE_SYSTEM_NAME MATCHES "Windows")
    set(FFX_SC_BINARY_STORE_NAME "FidelityFX_SC.exe")
else()
    set(FFX_SC_BINARY_STORE_NAME "FidelityFX_SC")
endif()
set(FFX_SC_BINARY_STORE
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/binary_store/${FFX_SC_BINARY_STORE_NAME}")

if(FFX_SC_EXECUTABLE_OVERRIDE)
    set(FFX_SC_EXECUTABLE "${FFX_SC_EXECUTABLE_OVERRIDE}")
    set(FFX_SC_TARGET_DEPENDENCY "")
    message(STATUS "[FFX] Using shader compiler override: ${FFX_SC_EXECUTABLE}")
elseif(EXISTS "${FFX_SC_BINARY_STORE}")
    # Resolved fresh on every configure rather than cached, so deleting the binary
    # cleanly falls back to a source build instead of leaving a stale path behind.
    set(FFX_SC_EXECUTABLE "${FFX_SC_BINARY_STORE}")
    set(FFX_SC_TARGET_DEPENDENCY "")
    message(STATUS "[FFX] Using prebuilt shader compiler: ${FFX_SC_EXECUTABLE}")
else()
    message(STATUS
        "[FFX] No prebuilt shader compiler at ${FFX_SC_BINARY_STORE}; building from source. "
        "Populate that path (build_linux.sh does this once) to keep it out of the build graph.")
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/tools/ffx_shader_compiler)
    set(FFX_SC_EXECUTABLE "$<TARGET_FILE:FidelityFX_SC>")
    set(FFX_SC_TARGET_DEPENDENCY FidelityFX_SC)
endif()

# Shader-compile concurrency.
#
# FidelityFX_SC defaults to std::thread::hardware_concurrency() internally, and CMake
# already emits one custom command per shader file *per wave/precision variant*, which
# the generator runs at its own -j. Those two layers multiply, so the defaults spawn up
# to (jobs x cores) concurrent glslangValidator processes and thrash. Setting one thread
# per invocation makes each custom command a single process, which lets the generator's
# -j be the one true throttle; the job pool keeps the product bounded if it is raised.
#
# Both default to the historical behaviour so that a bare configure is unchanged - the
# platform build scripts own the budget and opt in.
set(FFX_SC_NUM_THREADS "0" CACHE STRING
    "Threads per FidelityFX_SC invocation (0 = hardware_concurrency)")
set(FFX_SC_JOB_POOL_SIZE "0" CACHE STRING
    "Max concurrent FidelityFX_SC processes; 0 uses the generator's -j (Ninja only)")

if(FFX_SC_JOB_POOL_SIZE GREATER 0)
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS
        ffx_shader_compile=${FFX_SC_JOB_POOL_SIZE})
    message(STATUS
        "[FFX] Shader compile concurrency: ${FFX_SC_JOB_POOL_SIZE} process(es) x "
        "${FFX_SC_NUM_THREADS} thread(s)")
endif()

# Define common source groupings used by all effects.
file(GLOB FFX_SHARED_SOURCES
    "${FFX_SHARED_PATH}/*.cpp"
    "${FFX_SHARED_PATH}/*.h")

set(FFX_PUBLIC_SOURCES
    "${FFX_HOST_PATH}/ffx_assert.h"
    "${FFX_HOST_PATH}/ffx_message.h"
    "${FFX_HOST_PATH}/ffx_error.h"
    "${FFX_HOST_PATH}/ffx_fx.h"
    "${FFX_HOST_PATH}/ffx_interface.h"
    "${FFX_HOST_PATH}/ffx_types.h"
    "${FFX_HOST_PATH}/ffx_util.h")

set(FFX_PUBLIC_SHADER_SOURCES
    "${FFX_GPU_PATH}/ffx_common_types.h"
    "${FFX_GPU_PATH}/ffx_core.h"
    "${FFX_GPU_PATH}/ffx_core_cpu.h"
    "${FFX_GPU_PATH}/ffx_core_glsl.h"
    "${FFX_GPU_PATH}/ffx_core_gpu_common.h"
    "${FFX_GPU_PATH}/ffx_core_gpu_common_half.h"
    "${FFX_GPU_PATH}/ffx_core_hlsl.h"
    "${FFX_GPU_PATH}/ffx_core_portability.h")

# Components.
#add_subdirectory(${FFX_COMPONENTS_PATH}/opticalflow)
#add_subdirectory(${FFX_COMPONENTS_PATH}/frameinterpolation)
add_subdirectory(${FFX_COMPONENTS_PATH}/fsr3)
add_subdirectory(${FFX_COMPONENTS_PATH}/fsr3upscaler)
add_subdirectory(${FFX_COMPONENTS_PATH}/fsr2)
add_subdirectory(${FFX_COMPONENTS_PATH}/fsr1)
add_subdirectory(${FFX_COMPONENTS_PATH}/spd)
#add_subdirectory(${FFX_COMPONENTS_PATH}/cacao)
#add_subdirectory(${FFX_COMPONENTS_PATH}/lpm)
#add_subdirectory(${FFX_COMPONENTS_PATH}/blur)
#add_subdirectory(${FFX_COMPONENTS_PATH}/vrs)
#add_subdirectory(${FFX_COMPONENTS_PATH}/cas)
#add_subdirectory(${FFX_COMPONENTS_PATH}/dof)
#add_subdirectory(${FFX_COMPONENTS_PATH}/lens)
#add_subdirectory(${FFX_COMPONENTS_PATH}/parallelsort)
#add_subdirectory(${FFX_COMPONENTS_PATH}/denoiser)
#add_subdirectory(${FFX_COMPONENTS_PATH}/sssr)
#add_subdirectory(${FFX_COMPONENTS_PATH}/brixelizer)
#add_subdirectory(${FFX_COMPONENTS_PATH}/brixelizergi)
#add_subdirectory(${FFX_COMPONENTS_PATH}/classifier)
#add_subdirectory(${FFX_COMPONENTS_PATH}/breadcrumbs)

add_subdirectory(${FFX_SRC_BACKENDS_PATH}/vk)
