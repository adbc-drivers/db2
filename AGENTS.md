# AGENTS.md

This file provides guidance to agents when working with code in this repository.

## Context

This repository contains the C++17 ADBC (Arrow Database Connectivity) driver for IBM Db2 and its companion Python package (`adbc_driver_ibm_db2`).
The native C++ driver implementation lives in `c/driver/db2/` and the Python package is in `python/`.

---

## Build Commands

All C/C++ source lives under `c/`. CMake minimum version is 3.18.

```bash
# Set IBM_DB_HOME from pip install ibm_db
eval "$(bash ci/scripts/ibm-db-env.sh)"

# Configure
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DADBC_BUILD_SHARED=ON \
  -DADBC_BUILD_TESTS=ON

# Build
cmake --build build

# Run all Db2 driver tests
ctest --test-dir build -L driver-db2 --output-on-failure

# Run a specific test by name
ctest --test-dir build -R <test_name_regex> --output-on-failure
```

**Or use the local runner script:**

```bash
bash ci/scripts/run-local-tests.sh unit      # C++ unit tests (no live Db2)
bash ci/scripts/run-local-tests.sh validate  # ADBC validation suite (needs Db2)
bash ci/scripts/run-local-tests.sh cpp       # Full ctest suite (needs Db2)
bash ci/scripts/run-local-tests.sh all       # unit + validate + cpp
bash ci/scripts/run-local-tests.sh build     # configure + build only
```

**Start a local Db2 instance (Docker):**

```bash
docker compose up --wait --detach db2-test
```

---

## C++ Driver Framework

New driver classes subclass the CRTP bases in `c/driver/framework/`:
- `adbc::driver::Database<Derived>` — override `InitImpl`, `ReleaseImpl`, `SetOptionImpl`
- `adbc::driver::Connection<Derived>` — see `c/driver/framework/connection.h`
- `adbc::driver::Statement<Derived>` — see `c/driver/framework/statement.h`

**The PostgreSQL driver is the PRIMARY pattern reference for all new files.**
Path: `~/Documents/Arrow_adbc/arrow-adbc/c/driver/postgresql/`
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

- Db2 CLI headers + `libdb2` come from `pip install ibm_db` → `clidriver/`
- Set environment: `eval "$(bash ci/scripts/ibm-db-env.sh)"`
- Test connection string env var: `ADBC_DB2_TEST_URI`
- Integration tests require a running Db2 instance — start with `docker compose up --wait --detach db2-test`
- CTest label for the Db2 driver: `driver-db2`

