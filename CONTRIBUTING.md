# Contributing to the IBM Db2 ADBC Driver

Thank you for your interest in contributing to the IBM Db2 ADBC driver! This project adheres to both the [Apache Arrow ADBC](https://arrow.apache.org/adbc/) driver standards and IBM Db2 CLI best practices.

---

## Code of Conduct

Contributors are expected to adhere to the [Contributor Covenant Code of Conduct](CODE_OF_CONDUCT.md).

---

## Development Workflow

### 1. Prerequisites

- C++17 compliant compiler (Clang or GCC)
- CMake 3.18+
- Ninja build tool
- IBM Db2 CLI (`clidriver`) — installable via `pip install ibm_db`
- Python 3.9+ with `pyarrow` and `adbc-driver-manager`

### 2. Environment Setup

```bash
# Clone the repository
git clone https://github.com/iawanish/adbc.git
cd adbc

# Optional: Set environment explicitly for C++ CLI builds (or let CMake auto-discover from ibm_db)
eval "$(bash ci/scripts/ibm-db-env.sh)"
```

### 3. Building

#### C++ Driver & Tests

```bash
# Configure with tests and benchmarks enabled
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DADBC_BUILD_SHARED=ON \
  -DADBC_BUILD_TESTS=ON \
  -DADBC_BUILD_BENCHMARKS=ON

# Compile all targets
cmake --build build
```

#### Python Wheel / Development Mode

```bash
# Install in editable mode for Python development
pip install --no-build-isolation -e python/
```

---

## Coding Standards

Code in `c/driver/db2/` follows the **IBM Db2 C++ Coding Standards**:

1. **Header Guards**: Use `#ifndef FILENAME_INCLUDED` / `#define FILENAME_INCLUDED` (not `#pragma once`).
2. **Brace Placement**: Allman brace style (opening and closing braces on their own line).
3. **Control Statements**: Spaces inside parentheses `if( condition )`, `for( ... )`, `while( ... )`.
4. **Variable Declarations**: Declare local variables at the top of the function before execution logic.
5. **Memory & Error Safety**:
   - Never throw C++ exceptions across driver boundaries; return `adbc::driver::Status` or `adbc::driver::Result<T>`.
   - Propagate errors with `UNWRAP_STATUS` / `UNWRAP_RESULT` / `RAISE_STATUS`.
   - Retrieve full Db2 CLI diagnostic records (`SQLGetDiagRec`) for all non-success return codes.
6. **No Raw String Literals for Errors**: Define error messages as constants in `db2_errmsg.h`.

---

## Testing & Validation

Before submitting a pull request, ensure all tests pass:

```bash
# 1. Run offline C++ unit tests (52 tests)
build/c/driver/db2/adbc-driver-db2-test

# 2. Run live ADBC validation suite (requires ADBC_DB2_TEST_URI)
export ADBC_DB2_TEST_URI="DATABASE=testdb;HOSTNAME=localhost;PORT=50000;PROTOCOL=TCPIP;UID=db2user;PWD=password"
build/c/driver/db2/adbc-driver-db2-validation-test

# 3. Run benchmarks
build/c/driver/db2/adbc-db2-benchmark
```
