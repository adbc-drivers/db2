# Copyright (c) 2026 ADBC Drivers Contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

add_compile_definitions(ADBC_FRAMEWORK_USE_FMT)

# ---------------------------------------------------------------------------
# Db2 CLI discovery via IBM_DB_HOME (from pip install ibm_db)
# ---------------------------------------------------------------------------
set(DB2_HOME_HINTS "")
if(DEFINED ENV{DB2_HOME})
  list(APPEND DB2_HOME_HINTS "$ENV{DB2_HOME}")
endif()
if(DEFINED ENV{IBM_DB_HOME})
  list(APPEND DB2_HOME_HINTS "$ENV{IBM_DB_HOME}")
endif()

# Auto-discover Db2 CLI from the active Python's ibm_db package if not set in ENV
if(NOT DB2_HOME_HINTS)
  set(_PYTHON_CANDIDATES "")
  if(DEFINED Python3_EXECUTABLE)
    list(APPEND _PYTHON_CANDIDATES "${Python3_EXECUTABLE}")
  endif()
  if(DEFINED PYTHON_EXECUTABLE)
    list(APPEND _PYTHON_CANDIDATES "${PYTHON_EXECUTABLE}")
  endif()
  if(DEFINED ENV{VIRTUAL_ENV})
    list(APPEND _PYTHON_CANDIDATES "$ENV{VIRTUAL_ENV}/bin/python3"
         "$ENV{VIRTUAL_ENV}/bin/python")
  endif()
  if(DEFINED ENV{CONDA_PREFIX})
    list(APPEND _PYTHON_CANDIDATES "$ENV{CONDA_PREFIX}/bin/python3"
         "$ENV{CONDA_PREFIX}/bin/python")
  endif()

  find_package(Python3
               COMPONENTS Interpreter
               QUIET)
  if(Python3_FOUND AND Python3_EXECUTABLE)
    list(APPEND _PYTHON_CANDIDATES "${Python3_EXECUTABLE}")
  endif()
  list(APPEND _PYTHON_CANDIDATES "python3" "python")

  set(_PY_DISCOVERY_SCRIPT
      "import importlib, pathlib, site
try:
    ibm = pathlib.Path(importlib.import_module('ibm_db').__file__).resolve().parent
    cands = [ibm / 'clidriver', ibm.parent / 'clidriver']
    for sp in site.getsitepackages():
        cands.append(pathlib.Path(sp) / 'clidriver')
    for c in cands:
        if c.is_dir() and ((c / 'include' / 'sqlcli1.h').is_file() or (c / 'lib').is_dir()):
            print(c)
            break
except Exception:
    pass")

  foreach(_py_exe ${_PYTHON_CANDIDATES})
    if(EXISTS "${_py_exe}"
       OR _py_exe STREQUAL "python3"
       OR _py_exe STREQUAL "python")
      execute_process(COMMAND ${_py_exe} -c "${_PY_DISCOVERY_SCRIPT}"
                      OUTPUT_VARIABLE _AUTO_DB2_HOME
                      OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
      if(_AUTO_DB2_HOME AND EXISTS "${_AUTO_DB2_HOME}")
        list(APPEND DB2_HOME_HINTS "${_AUTO_DB2_HOME}")
        break()
      endif()
    endif()
  endforeach()
endif()

find_path(DB2_INCLUDE_DIR
          NAMES sqlcli1.h sql.h
          HINTS ${DB2_HOME_HINTS}
          PATH_SUFFIXES include
          DOC "IBM Db2 CLI header directory")

if(WIN32)
  set(_db2_lib_names db2cli db2cli64)
else()
  set(_db2_lib_names db2)
endif()

find_library(DB2_LIBRARY
             NAMES ${_db2_lib_names}
             HINTS ${DB2_HOME_HINTS}
             PATH_SUFFIXES lib lib64
             DOC "IBM Db2 CLI library")

if(NOT DB2_INCLUDE_DIR OR NOT DB2_LIBRARY)
  message(FATAL_ERROR "IBM Db2 CLI headers or library not found. "
                      "Install ibm_db (pip install ibm_db) and set IBM_DB_HOME, "
                      "or pass -DIBM_DB_HOME=<path> to cmake.")
endif()

message(STATUS "Db2 CLI include: ${DB2_INCLUDE_DIR}")
message(STATUS "Db2 CLI library: ${DB2_LIBRARY}")
get_filename_component(DB2_LIBRARY_DIR "${DB2_LIBRARY}" DIRECTORY)
get_filename_component(DB2_LIBRARY_NAME "${DB2_LIBRARY}" NAME)

# Accumulate RPATH and link directories including clidriver/lib and ibm_db.libs
set(DB2_RPATH_DIRS "${DB2_LIBRARY_DIR}")
if(DEFINED ENV{IBM_DB_LIBS} AND EXISTS "$ENV{IBM_DB_LIBS}")
  list(APPEND DB2_RPATH_DIRS "$ENV{IBM_DB_LIBS}")
endif()
get_filename_component(_ibm_db_libs_rel "${DB2_LIBRARY_DIR}/../../ibm_db.libs" ABSOLUTE)
if(EXISTS "${_ibm_db_libs_rel}")
  list(APPEND DB2_RPATH_DIRS "${_ibm_db_libs_rel}")
endif()
get_filename_component(_ibm_db_libs_rel2 "${DB2_LIBRARY_DIR}/../ibm_db.libs" ABSOLUTE)
if(EXISTS "${_ibm_db_libs_rel2}")
  list(APPEND DB2_RPATH_DIRS "${_ibm_db_libs_rel2}")
endif()
list(REMOVE_DUPLICATES DB2_RPATH_DIRS)
link_directories(${DB2_RPATH_DIRS})

# ---------------------------------------------------------------------------
# Driver library
# ---------------------------------------------------------------------------
add_arrow_lib(adbc_driver_db2
              SOURCES
              db2.cpp
              database.cc
              connection.cc
              get_objects.cc
              statement.cc
              param_binder.cc
              result_reader.cc
              type_mapping.cc
              error.cc
              OUTPUTS
              ADBC_LIBRARIES
              CMAKE_PACKAGE_NAME
              AdbcDriverDb2
              PKG_CONFIG_NAME
              adbc-driver-db2
              SHARED_LINK_FLAGS
              ${ADBC_LINK_FLAGS}
              SHARED_LINK_LIBS
              ${DB2_LIBRARY}
              adbc_driver_common
              adbc_driver_framework
              simdutf::simdutf
              STATIC_LINK_LIBS
              ${DB2_LIBRARY}
              adbc_driver_common
              adbc_driver_framework
              simdutf::simdutf)

foreach(LIB_TARGET ${ADBC_LIBRARIES})
  get_target_property(LIB_TARGET_TYPE ${LIB_TARGET} TYPE)
  set(LIB_TARGET_IS_DYNAMIC FALSE)
  if(LIB_TARGET_TYPE STREQUAL "SHARED_LIBRARY" OR LIB_TARGET_TYPE STREQUAL
                                                  "MODULE_LIBRARY")
    set(LIB_TARGET_IS_DYNAMIC TRUE)
  endif()
  target_compile_definitions(${LIB_TARGET} PRIVATE ADBC_EXPORTING)
  target_include_directories(${LIB_TARGET} SYSTEM
                             PRIVATE ${REPOSITORY_ROOT}/c/ ${REPOSITORY_ROOT}/c/include/
                                     ${REPOSITORY_ROOT}/c/driver ${DB2_INCLUDE_DIR})
  if(DB2_LIBRARY_DIR AND LIB_TARGET_IS_DYNAMIC)
    set_property(TARGET ${LIB_TARGET}
                 APPEND
                 PROPERTY BUILD_RPATH "${DB2_RPATH_DIRS}")
    if(APPLE)
      set_property(TARGET ${LIB_TARGET}
                   APPEND
                   PROPERTY INSTALL_RPATH "@loader_path/../clidriver/lib"
                            "@loader_path/../ibm_db.libs" "${DB2_RPATH_DIRS}")
    else()
      set_property(TARGET ${LIB_TARGET}
                   APPEND
                   PROPERTY INSTALL_RPATH "$ORIGIN/../clidriver/lib"
                            "$ORIGIN/../ibm_db.libs" "${DB2_RPATH_DIRS}")
      if(NOT WIN32)
        foreach(_dir ${DB2_RPATH_DIRS})
          target_link_options(${LIB_TARGET} PRIVATE "-Wl,-rpath-link,${_dir}")
        endforeach()
      endif()
    endif()
  endif()
  if(APPLE
     AND DB2_LIBRARY_NAME
     AND LIB_TARGET_IS_DYNAMIC)
    add_custom_command(TARGET ${LIB_TARGET}
                       POST_BUILD
                       COMMAND ${CMAKE_INSTALL_NAME_TOOL} -change "${DB2_LIBRARY_NAME}"
                               "@rpath/${DB2_LIBRARY_NAME}" "$<TARGET_FILE:${LIB_TARGET}>"
                       VERBATIM)
  endif()
  if(NOT ADBC_DEFINE_COMMON_ENTRYPOINTS)
    target_compile_definitions(${LIB_TARGET} PRIVATE ${ADBC_TARGET_COMPILE_DEFINITIONS})
  endif()
endforeach()

# ---------------------------------------------------------------------------
# Install shared library (consumed by the Python wheel via scikit-build-core)
# ---------------------------------------------------------------------------
if(ADBC_BUILD_SHARED)
  install(TARGETS adbc_driver_db2_shared
          LIBRARY DESTINATION adbc_driver_ibm_db2
          RUNTIME DESTINATION adbc_driver_ibm_db2 OPTIONAL)
  add_custom_command(TARGET adbc_driver_db2_shared
                     POST_BUILD
                     COMMAND ${CMAKE_COMMAND} -E copy
                             $<TARGET_FILE:adbc_driver_db2_shared>
                             ${REPOSITORY_ROOT}/python/adbc_driver_ibm_db2/libadbc_driver_db2${CMAKE_SHARED_LIBRARY_SUFFIX}
                     VERBATIM)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ADBC_BUILD_TESTS)
  # On Windows, adbc.h declares the Adbc* entry points as dllimport, so tests
  # that call them must link the DLL's import library, not the static library.
  # The unit test only uses internal helpers (not exported from the DLL), so
  # it keeps linking the static library.
  if(ADBC_TEST_LINKAGE STREQUAL "shared" OR WIN32)
    set(TEST_LINK_LIBS adbc_driver_db2_shared)
  else()
    set(TEST_LINK_LIBS adbc_driver_db2_static)
  endif()
  if(ADBC_TEST_LINKAGE STREQUAL "shared" AND NOT WIN32)
    set(UNIT_TEST_LINK_LIBS adbc_driver_db2_shared)
  else()
    set(UNIT_TEST_LINK_LIBS adbc_driver_db2_static)
  endif()

  # Unit tests — no live Db2 required.
  # Sources: db2_unit_test.cc (type mapping, date/time arithmetic).
  add_test_case(driver_db2_test
                PREFIX
                adbc
                EXTRA_LABELS
                driver-db2
                SOURCES
                db2_unit_test.cc
                EXTRA_LINK_LIBS
                ${UNIT_TEST_LINK_LIBS}
                simdutf::simdutf)
  target_compile_features(adbc-driver-db2-test PRIVATE cxx_std_17)
  target_include_directories(adbc-driver-db2-test SYSTEM
                             PRIVATE ${REPOSITORY_ROOT}/c/
                                     ${REPOSITORY_ROOT}/c/include/
                                     ${REPOSITORY_ROOT}/c/driver
                                     ${REPOSITORY_ROOT}/c/vendor
                                     ${REPOSITORY_ROOT}/c/vendor/fmt/include
                                     ${REPOSITORY_ROOT}/c/vendor/nanoarrow
                                     ${DB2_INCLUDE_DIR})
  if(DB2_RPATH_DIRS)
    set_property(TARGET adbc-driver-db2-test
                 APPEND
                 PROPERTY BUILD_RPATH "${DB2_RPATH_DIRS}")
    if(NOT APPLE AND NOT WIN32)
      foreach(_dir ${DB2_RPATH_DIRS})
        target_link_options(adbc-driver-db2-test PRIVATE "-Wl,-rpath-link,${_dir}")
      endforeach()
    endif()
  endif()
  adbc_configure_target(adbc-driver-db2-test)

  # Integration tests — require a live Db2 instance (ADBC_DB2_TEST_URI).
  # Label: driver-db2-integration  — excluded from the default ctest run.
  add_test_case(driver_db2_integration_test
                PREFIX
                adbc
                EXTRA_LABELS
                driver-db2-integration
                SOURCES
                db2_test.cc
                EXTRA_LINK_LIBS
                ${TEST_LINK_LIBS})
  target_compile_features(adbc-driver-db2-integration-test PRIVATE cxx_std_17)
  target_include_directories(adbc-driver-db2-integration-test SYSTEM
                             PRIVATE ${REPOSITORY_ROOT}/c/
                                     ${REPOSITORY_ROOT}/c/include/
                                     ${REPOSITORY_ROOT}/c/driver
                                     ${REPOSITORY_ROOT}/c/vendor
                                     ${REPOSITORY_ROOT}/c/vendor/fmt/include
                                     ${REPOSITORY_ROOT}/c/vendor/nanoarrow
                                     ${DB2_INCLUDE_DIR})
  if(DB2_RPATH_DIRS)
    set_property(TARGET adbc-driver-db2-integration-test
                 APPEND
                 PROPERTY BUILD_RPATH "${DB2_RPATH_DIRS}")
    if(NOT APPLE AND NOT WIN32)
      foreach(_dir ${DB2_RPATH_DIRS})
        target_link_options(adbc-driver-db2-integration-test PRIVATE
                            "-Wl,-rpath-link,${_dir}")
      endforeach()
    endif()
  endif()
  adbc_configure_target(adbc-driver-db2-integration-test)

  # ADBC validation suite — requires a live Db2 instance (ADBC_DB2_TEST_URI).
  # Label: driver-db2-validation — excluded from the default ctest run.
  add_test_case(driver_db2_validation_test
                PREFIX
                adbc
                EXTRA_LABELS
                driver-db2-validation
                SOURCES
                db2_validation_test.cc
                EXTRA_LINK_LIBS
                ${TEST_LINK_LIBS}
                adbc_validation
                adbc_validation_util)
  target_compile_features(adbc-driver-db2-validation-test PRIVATE cxx_std_17)
  target_include_directories(adbc-driver-db2-validation-test SYSTEM
                             PRIVATE ${REPOSITORY_ROOT}/c/
                                     ${REPOSITORY_ROOT}/c/include/
                                     ${REPOSITORY_ROOT}/c/driver
                                     ${REPOSITORY_ROOT}/c/vendor
                                     ${REPOSITORY_ROOT}/c/vendor/fmt/include
                                     ${REPOSITORY_ROOT}/c/vendor/nanoarrow
                                     ${DB2_INCLUDE_DIR})
  if(DB2_RPATH_DIRS)
    set_property(TARGET adbc-driver-db2-validation-test
                 APPEND
                 PROPERTY BUILD_RPATH "${DB2_RPATH_DIRS}")
    if(NOT APPLE AND NOT WIN32)
      foreach(_dir ${DB2_RPATH_DIRS})
        target_link_options(adbc-driver-db2-validation-test PRIVATE
                            "-Wl,-rpath-link,${_dir}")
      endforeach()
    endif()
  endif()
  adbc_configure_target(adbc-driver-db2-validation-test)
endif()

# ---------------------------------------------------------------------------
# Benchmarks
# ---------------------------------------------------------------------------
if(ADBC_BUILD_BENCHMARKS)
  if(ADBC_TEST_LINKAGE STREQUAL "shared" OR WIN32)
    set(BENCH_LINK_LIBS adbc_driver_db2_shared)
  else()
    set(BENCH_LINK_LIBS adbc_driver_db2_static)
  endif()

  add_benchmark(db2_benchmark
                PREFIX
                adbc
                EXTRA_LINK_LIBS
                ${BENCH_LINK_LIBS}
                adbc_validation_util
                ${DB2_LIBRARY})
  target_compile_features(adbc-db2-benchmark PRIVATE cxx_std_17)
  target_include_directories(adbc-db2-benchmark SYSTEM
                             PRIVATE ${REPOSITORY_ROOT}/c/
                                     ${REPOSITORY_ROOT}/c/include/
                                     ${REPOSITORY_ROOT}/c/driver
                                     ${REPOSITORY_ROOT}/c/vendor
                                     ${REPOSITORY_ROOT}/c/vendor/fmt/include
                                     ${REPOSITORY_ROOT}/c/vendor/nanoarrow
                                     ${DB2_INCLUDE_DIR})
  if(DB2_RPATH_DIRS)
    set_property(TARGET adbc-db2-benchmark
                 APPEND
                 PROPERTY BUILD_RPATH "${DB2_RPATH_DIRS}")
    if(NOT APPLE AND NOT WIN32)
      foreach(_dir ${DB2_RPATH_DIRS})
        target_link_options(adbc-db2-benchmark PRIVATE "-Wl,-rpath-link,${_dir}")
      endforeach()
    endif()
  endif()
  adbc_configure_target(adbc-db2-benchmark)
endif()
