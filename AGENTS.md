<!--
  Copyright (c) 2026 ADBC Drivers Contributors

  Licensed under the Apache License, Version 2.0 (the "License");
  you may not use this file except in compliance with the License.
  You may obtain a copy of the License at

          http://www.apache.org/licenses/LICENSE-2.0

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.
-->

# AGENTS.md

This file provides guidance to agents when working with code in this repository.

## Context

This repository contains the C++17 ADBC (Arrow Database Connectivity) driver for IBM Db2 and its companion Python package (`adbc_driver_ibm_db2`).
The native C++ driver implementation lives in `c/driver/db2/` and the Python package is in `python/`.

---

## Build Commands

All C/C++ source lives under `c/`. CMake minimum version is 3.18.

```bash
pixi run make
bash ci/scripts/run-local-tests.sh unit      # C++ unit tests (no live Db2)
bash ci/scripts/run-local-tests.sh validate  # C++ ADBC validation (needs Db2)
bash ci/scripts/run-local-tests.sh cpp       # Full C++ suite (needs Db2)
bash ci/scripts/run-local-tests.sh all       # Full C++ suite (needs Db2)
bash ci/scripts/run-local-tests.sh build     # Configure + build tests only
```

The runner builds through `adbc-make` before testing. Clidriver is downloaded
and cached under `build/clidriver/`, unless `IBM_DB_HOME` is already set.
CMake build directories are `build/ci-{test|release}-{platform}-{arch}`.

**Plain CMake build (without Pixi, Linux x64):**

```bash
export IBM_DB_HOME="$(ci/scripts/acquire-clidriver.sh linux amd64)"
eval "$(ci/scripts/ibm-db-env.sh)"
cmake -S . -B build/cmake -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DADBC_BUILD_SHARED=ON -DADBC_BUILD_STATIC=ON \
  -DADBC_BUILD_TESTS=ON -DADBC_TEST_LINKAGE=static \
  -DADBC_BUILD_BENCHMARKS=OFF
cmake --build build/cmake --parallel 2
ctest --test-dir build/cmake -L '^driver-db2$' --output-on-failure
```

See README.md for macOS/Windows adjustments and live CTest commands.

**Start a local Db2 instance (Docker):**

```bash
export DB2INST1_PASSWORD="$(openssl rand -hex 16)"
docker compose up --wait --detach db2-test
```

---

## C++ Driver Framework

New driver classes subclass the CRTP bases in `c/driver/framework/`:
- `adbc::driver::Database<Derived>` — override `InitImpl`, `ReleaseImpl`, `SetOptionImpl`
- `adbc::driver::Connection<Derived>` — see `c/driver/framework/connection.h`
- `adbc::driver::Statement<Derived>` — see `c/driver/framework/statement.h`

**The PostgreSQL driver is the PRIMARY pattern reference for all new files.**
Use the [PostgreSQL driver in Apache Arrow ADBC](https://github.com/apache/arrow-adbc/tree/main/c/driver/postgresql).
- Read it first for class structure, framework wiring, and lifecycle patterns
- Do NOT copy its code — write Db2-specific code from scratch using the pattern
- No other reference source should be consulted unless the user explicitly instructs it

**Error handling — never throw; use `Status`/`Result<T>` and these macros:**
- `UNWRAP_STATUS(expr)` — propagates `Status` in functions returning `Status`
- `UNWRAP_RESULT(lhs, expr)` — unpacks `Result<T>` in functions returning `Status`/`Result`
- `RAISE_STATUS(error, expr)` — propagates `Status` in C ABI functions returning `AdbcStatusCode`
- `RAISE_RESULT(error, lhs, expr)` — unpacks `Result<T>` in C ABI functions
- Factory helpers: `Status::InvalidArgument(...)`, `Status::IO(...)`, `status::fmt::IO("{}", msg)`

**Never include `sqlcli1.h` directly** — use `db2_odbc.h` as the single include for Db2 CLI.

---

## IBM Db2 Coding Standards

Key standards for C++ code in `c/driver/db2/`:
- **Header Guards**: Use `#ifndef FILENAME_INCLUDED` / `#define FILENAME_INCLUDED` guards — **NOT** `#pragma once`
- **Braces & Formatting**: Allman brace style, 4-space indent, `if( condition )` spacing, `return( value )`
- **Prologue Comments**: Every function has a prologue block comment
- **Error Propagation**: Use framework macros (`UNWRAP_STATUS`, `UNWRAP_RESULT`, `RAISE_STATUS`) and `Db2MakeStatus`

---

## Db2 Driver Specifics

- Db2 CLI headers and libraries come from `ci/scripts/acquire-clidriver.sh`; an existing `IBM_DB_HOME` or `ibm_db` installation is also supported.
- Set environment: `eval "$(bash ci/scripts/ibm-db-env.sh)"`
- Test connection string env var: `ADBC_DB2_TEST_URI`
- Integration tests require a running Db2 instance — start with `docker compose up --wait --detach db2-test`
- CTest label for the Db2 driver: `driver-db2`
