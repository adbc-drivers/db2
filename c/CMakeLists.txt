# Copyright (c) 2026 ADBC Drivers Contributors
#
# This file has been modified from its original version, which is
# under the Apache License:
#
# Licensed to the Apache Software Foundation (ASF) under one
# or more contributor license agreements.  See the NOTICE file
# distributed with this work for additional information
# regarding copyright ownership.  The ASF licenses this file
# to you under the Apache License, Version 2.0 (the
# "License"); you may not use this file except in compliance
# with the License.  You may obtain a copy of the License at
#
#   http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing,
# software distributed under the License is distributed on an
# "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
# KIND, either express or implied.  See the License for the
# specific language governing permissions and limitations
# under the License.

cmake_minimum_required(VERSION 3.18)
get_filename_component(REPOSITORY_ROOT ".." ABSOLUTE)
list(APPEND CMAKE_MODULE_PATH "${REPOSITORY_ROOT}/c/cmake_modules/")
include(AdbcVersion)
project(ibm-db2-adbc
        VERSION "${ADBC_BASE_VERSION}"
        LANGUAGES C CXX)
set(CMAKE_C_STANDARD 99)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(AdbcDefines)
include(BuildUtils)

# ---------------------------------------------------------------------------
# When built from the repo root (add_subdirectory(c)), apply default options.
# ---------------------------------------------------------------------------
if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  if(NOT DEFINED ADBC_DEFINE_COMMON_ENTRYPOINTS)
    set(ADBC_DEFINE_COMMON_ENTRYPOINTS
        ON
        CACHE BOOL "Define the Adbc functions in static/shared driver libraries")
  endif()
endif()

# ---------------------------------------------------------------------------
# Always use vendored dependencies — no system fmt or nanoarrow required.
# ---------------------------------------------------------------------------
set(ADBC_WITH_VENDORED_FMT
    ON
    CACHE BOOL "" FORCE)
set(ADBC_WITH_VENDORED_NANOARROW
    ON
    CACHE BOOL "" FORCE)
# Default both ON, but allow callers (e.g. the Python wheel build) to
# override via -DADBC_BUILD_SHARED=OFF or -DADBC_BUILD_STATIC=OFF.
if(NOT DEFINED ADBC_BUILD_SHARED)
  set(ADBC_BUILD_SHARED
      ON
      CACHE BOOL "" FORCE)
endif()
if(NOT DEFINED ADBC_BUILD_STATIC)
  set(ADBC_BUILD_STATIC
      ON
      CACHE BOOL "" FORCE)
endif()

include(CTest)

set(ADBC_TARGET_COMPILE_DEFINITIONS)
if(NOT ADBC_DEFINE_COMMON_ENTRYPOINTS)
  message(STATUS "Defining ADBC_NO_COMMON_ENTRYPOINTS")
  set(ADBC_TARGET_COMPILE_DEFINITIONS "ADBC_NO_COMMON_ENTRYPOINTS")
endif()

# ---------------------------------------------------------------------------
# Vendored: fmt
# ---------------------------------------------------------------------------
if(ADBC_WITH_VENDORED_FMT)
  add_subdirectory(vendor/fmt EXCLUDE_FROM_ALL)
  set_target_properties(fmt PROPERTIES POSITION_INDEPENDENT_CODE ON)
else()
  find_package(fmt REQUIRED)
endif()

# ---------------------------------------------------------------------------
# Vendored: nanoarrow
# ---------------------------------------------------------------------------
if(ADBC_WITH_VENDORED_NANOARROW)
  add_subdirectory(vendor/nanoarrow)
else()
  find_package(nanoarrow REQUIRED)
endif()

# ---------------------------------------------------------------------------
# simdutf (UTF-16LE to UTF-8 transcoding; replaces libiconv)
# ---------------------------------------------------------------------------
find_package(simdutf)
if(NOT simdutf_FOUND)
  message(STATUS "Building simdutf from source via FetchContent")
  set(SIMDUTF_TESTS
      OFF
      CACHE BOOL "" FORCE)
  set(SIMDUTF_BENCHMARKS
      OFF
      CACHE BOOL "" FORCE)
  set(SIMDUTF_TOOLS
      OFF
      CACHE BOOL "" FORCE)
  set(SIMDUTF_FUZZERS
      OFF
      CACHE BOOL "" FORCE)
  include(FetchContent)
  fetchcontent_declare(simdutf
                       URL https://github.com/simdutf/simdutf/archive/refs/tags/v9.3.2.tar.gz
                       URL_HASH SHA256=d92a0a4ce216dcebf18af20fed7ea7279fa535683f790fdaeed39827a234f567
                       DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  fetchcontent_makeavailable(simdutf)
endif()

# ---------------------------------------------------------------------------
# Driver support libraries
# ---------------------------------------------------------------------------
add_subdirectory(driver/common)
add_subdirectory(driver/framework)

# ---------------------------------------------------------------------------
# Test / benchmark support
# ---------------------------------------------------------------------------
if(ADBC_BUILD_TESTS OR ADBC_BUILD_BENCHMARKS)
  add_subdirectory(validation)
endif()

if(ADBC_BUILD_BENCHMARKS)
  add_custom_target(all-benchmarks)
  add_custom_target(run-benchmarks COMMAND ctest -L benchmark)
  add_dependencies(run-benchmarks all-benchmarks)

  find_package(benchmark)
  if(NOT benchmark_FOUND)
    message(STATUS "Building google benchmark from source")
    set(BENCHMARK_ENABLE_TESTING
        OFF
        CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_GTEST_TESTS
        OFF
        CACHE BOOL "" FORCE)
    include(FetchContent)
    fetchcontent_declare(googlebenchmark
                         URL https://github.com/google/benchmark/archive/refs/tags/v1.8.3.zip
                             DOWNLOAD_EXTRACT_TIMESTAMP
                             TRUE)
    fetchcontent_makeavailable(googlebenchmark)
  endif()
  set(ADBC_BENCHMARK_LINK_LIBS benchmark::benchmark)
endif()

# ---------------------------------------------------------------------------
# Install headers
# ---------------------------------------------------------------------------
install(FILES "${REPOSITORY_ROOT}/c/include/arrow-adbc/adbc.h"
        DESTINATION include/arrow-adbc)

# ---------------------------------------------------------------------------
# Driver
# ---------------------------------------------------------------------------
add_subdirectory(driver/db2)
