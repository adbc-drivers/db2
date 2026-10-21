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

cmake_minimum_required(VERSION 3.18)
project(ibm-db2-adbc LANGUAGES C CXX)

# Option to enable debug logging (disabled by default for production)
option(ADBC_DB2_ENABLE_DEBUG_LOGGING
       "Enable detailed debug logging in DB2 driver" OFF)

if(ADBC_DB2_ENABLE_DEBUG_LOGGING)
  message(STATUS "ADBC DB2 Debug Logging: ENABLED")
  add_compile_definitions(ADBC_DB2_DEBUG)
else()
  message(STATUS "ADBC DB2 Debug Logging: DISABLED "
                 "(use -DADBC_DB2_ENABLE_DEBUG_LOGGING=ON to enable)")
endif()

include(CTest)
enable_testing()
add_subdirectory(c)
