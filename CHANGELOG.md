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

# Changelog

All notable changes to the IBM Db2 ADBC Driver are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

---

## [0.1.0b1] - Unreleased

### Changed
- **Breaking:** Renamed custom option keys from `adbc.db2.*` to `db2.*`: `db2.ssl.security`, `db2.ssl.client_keystoredb`, `db2.ssl.client_keystash`, `db2.ssl.server_certificate`, and `db2.query.batch_rows`. The old spellings are no longer accepted. Python `DatabaseOptions` member names are unchanged and now resolve to the new keys.
- **Python package renamed** to avoid clashing with the existing `adbc-driver-db2` package on PyPI, which also installs the import name `adbc_driver_db2`:
  - PyPI name: `adbc-driver-ibm-db2`
  - Import name: `adbc_driver_ibm_db2`
  - Install with `pip install --pre adbc-driver-ibm-db2` (beta pre-release).
- The native library keeps its name (`libadbc_driver_db2`).
- The Db2 client libraries (`clidriver`) are provided by the `ibm_db` dependency and are not bundled.

### Removed
- **libiconv dependency** (LGPL): UTF-16LE to UTF-8 transcoding of `WCHAR`/`GRAPHIC` columns now uses vendored [simdutf](https://github.com/simdutf/simdutf) 9.3.2 (Apache-2.0). `find_package(Iconv)`, `Iconv::Iconv` and the Windows `vcpkg install libiconv` CI steps are gone, so the Windows wheel no longer needs `iconv-2.dll`.
- Behaviour note: characters outside the Basic Multilingual Plane (surrogate pairs) are now decoded correctly, and an unpaired surrogate returns an error instead of being passed through.

### Fixed
- Windows CI: static/shared library name collision, `/W4 /WX` warnings, and test linkage.
- Array ingest: DATE32 and BINARY columns are now bound with the correct C/SQL types, and `SQL_ATTR_PARAMSET_SIZE` is reset after ingest.

---

## [0.1.0] - 2026-10-11

### Added
- **Core ADBC Driver**: C++17 implementation of Apache Arrow ADBC driver for IBM Db2 using Db2 CLI (`libdb2`).
- **Database & Connection Lifecycle**:
  - `AdbcDatabase`: Connection string (`uri`) parsing, DSN assembly, environment allocation.
  - `AdbcConnection`: Connection management, `adbc.connection.autocommit` toggle, metadata catalog discovery (`GetObjects`, `GetTableTypes`).
- **Query Execution & Arrow Conversion**:
  - `AdbcStatement`: Query preparation, direct execution, parameter binding, rows affected tracking.
  - `Db2ResultReader`: Chunked batch fetching and direct conversion to `ArrowArrayStream`.
- **Comprehensive Type Mapping**:
  - Integers: `SMALLINT`, `INTEGER`, `BIGINT`.
  - Floating Point: `REAL`, `FLOAT`, `DOUBLE`.
  - Fixed-Point Decimals: `DECIMAL`, `NUMERIC`, `DECFLOAT` with `DECIMAL128` Arrow binding and DDL generation.
  - Strings & Binaries: `CHAR`, `VARCHAR`, `LONG VARCHAR`, `BINARY`, `VARBINARY`.
  - Graphic & Unicode: `GRAPHIC`, `VARGRAPHIC`, `WCHAR`, `WVARCHAR` with UTF-16LE to UTF-8 transcoding (originally via iconv, now simdutf).
  - Temporal: `DATE` (date32), `TIME` (time32 seconds), `TIMESTAMP` (timestamp microseconds with explicit UTC timezone).
  - Boolean: `BOOLEAN` mapped to `bool`.
- **Large Object (LOB) Streaming**:
  - Chunked streaming for `CLOB`, `BLOB`, `DBCLOB` using 64 KiB chunks via `SQLGetData`.
- **Bulk Ingestion**:
  - Automatic `CREATE TABLE` and multi-row parameterized `INSERT` for `ADBC_INGEST_OPTION_MODE_CREATE`, `ADBC_INGEST_OPTION_MODE_APPEND`, and `ADBC_INGEST_OPTION_MODE_REPLACE`.
- **Encrypted Connections (SSL / TLS)**:
  - First-class SSL options via `adbc.db2.ssl.security`, `adbc.db2.ssl.server_certificate`, `adbc.db2.ssl.client_keystoredb`, and `adbc.db2.ssl.client_keystash`.
- **Python Packaging & DBAPI 2.0**:
  - `adbc_driver_db2` Python wrapper package (renamed `adbc_driver_ibm_db2` in 0.1.0b1) and standalone binary wheel build support.
- **Testing & Benchmarks**:
  - 52/52 C++ unit tests in `adbc-driver-db2-test`.
  - Live ADBC compliance validation suite in `adbc-driver-db2-validation-test`.
  - Google Benchmark suite in `adbc-db2-benchmark` (`BM_Db2Execute`, `BM_Db2DecimalWrite`, `BM_Db2DecimalRead`).
