# Changelog

All notable changes to the IBM Db2 ADBC Driver are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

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
  - Graphic & Unicode: `GRAPHIC`, `VARGRAPHIC`, `WCHAR`, `WVARCHAR` with iconv UCS-2LE to UTF-8 transcoding.
  - Temporal: `DATE` (date32), `TIME` (time32 seconds), `TIMESTAMP` (timestamp microseconds with explicit UTC timezone).
  - Boolean: `BOOLEAN` mapped to `bool`.
- **Large Object (LOB) Streaming**:
  - Chunked streaming for `CLOB`, `BLOB`, `DBCLOB` using 64 KiB chunks via `SQLGetData`.
- **Bulk Ingestion**:
  - Automatic `CREATE TABLE` and multi-row parameterized `INSERT` for `ADBC_INGEST_OPTION_MODE_CREATE`, `ADBC_INGEST_OPTION_MODE_APPEND`, and `ADBC_INGEST_OPTION_MODE_REPLACE`.
- **Encrypted Connections (SSL / TLS)**:
  - First-class SSL options via `adbc.db2.ssl.security`, `adbc.db2.ssl.server_certificate`, `adbc.db2.ssl.client_keystoredb`, and `adbc.db2.ssl.client_keystash`.
- **Python Packaging & DBAPI 2.0**:
  - `adbc_driver_db2` Python wrapper package and standalone binary wheel build support.
- **Testing & Benchmarks**:
  - 52/52 C++ unit tests in `adbc-driver-db2-test`.
  - Live ADBC compliance validation suite in `adbc-driver-db2-validation-test`.
  - Google Benchmark suite in `adbc-db2-benchmark` (`BM_Db2Execute`, `BM_Db2DecimalWrite`, `BM_Db2DecimalRead`).
