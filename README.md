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

# IBM Db2 ADBC Driver

Query **IBM Db2** from Python, R, Go, C++, and any other language with an [ADBC](https://arrow.apache.org/adbc/) driver manager. Query results arrive as **Apache Arrow**, landing straight into PyArrow, Pandas, or Polars with zero row-by-row conversion overhead.

The driver is a C++17 native shared library leveraging the IBM Db2 Call Level Interface (`libdb2` / `clidriver`).

---

## Supported today

| | |
|---|---|
| **Connections** | TCP/IP (`PROTOCOL=TCPIP`) and Encrypted TLS/SSL (`SECURITY=SSL`) |
| **Authentication** | Standard Db2 credentials (`UID` / `PWD`), Kerberos, and Client SSL Certificates / Key Database (`.kdb`, `.arm`, `.sth`) |
| **Target Databases** | IBM Db2 on Linux, UNIX, and Windows (LUW) 11.5 / 12.1+, Db2 for z/OS, and Db2 on Cloud |
| **Published Python wheels** | Linux x86_64, macOS 15+ on Apple Silicon, and Windows x64 |
| **ADBC Standard** | ADBC 1.0.0 / 1.1.0 C API (see [Feature & Type Support](#feature--type-support)) |

---

## Quickstart

### 1. Prerequisites & Installation

Install the stable release on Python 3.11 or newer. The `dbapi` extra includes PyArrow and pandas. The `ibm_db` dependency supplies the Db2 CLI runtime.

```bash
python -m pip install "adbc-driver-ibm-db2[dbapi]"
```

### 2. Run a Query

Set `DB2_URI` to your Db2 CLI connection string. It should include the database, host, port, user and password for your instance.

```python
import os

import adbc_driver_ibm_db2
import pyarrow as pa

uri = os.environ["DB2_URI"]

with adbc_driver_ibm_db2.connect(uri) as conn:
    with conn.cursor() as cur:
        cur.execute("SELECT 1 AS ID, 'Hello Db2' AS GREETING FROM SYSIBM.SYSDUMMY1")
        table: pa.Table = cur.fetch_arrow_table()
        print(table)
```

```text
pyarrow.Table
ID: int32
GREETING: string
----
ID: [[1]]
GREETING: [["Hello Db2"]]
```

---

## Common tasks

### Fetch results

```python
cur.execute("SELECT * FROM CUSTOMER_DATA")

# Read entire result set into PyArrow Table or Pandas DataFrame
table = cur.fetch_arrow_table()  # pyarrow.Table
df = cur.fetch_df()  # pandas.DataFrame

# Large query result? Stream it batch-by-batch without loading all into memory:
cur.execute("SELECT * FROM LARGE_FACT_TABLE")
for batch in cur.fetch_record_batch():
    process(batch)
```

### Load Arrow data into a table (Bulk Ingestion)

`adbc_ingest` uploads an entire Arrow Table directly into Db2 using parameterized array bindings:

```python
import pyarrow as pa

table = pa.table(
    {
        "ID": pa.array([1, 2, 3], pa.int32()),
        "NAME": pa.array(["Alice", "Bob", "Charlie"], pa.string()),
        "BALANCE": pa.array(["1000.50", "2500.00", "750.25"], pa.string()),
    }
)

with adbc_driver_ibm_db2.connect(uri) as conn:
    with conn.cursor() as cur:
        # Modes: "create", "append", "create_append", or "replace"
        cur.adbc_ingest("CUSTOMERS", table, mode="replace")
        conn.commit()
```

### Query parameters & Prepared statements

Use standard SQL positional placeholders (`?`). Values and types are bound natively without string interpolation:

```python
cur.execute("SELECT * FROM CUSTOMERS WHERE ID = ? AND BALANCE > ?", (1, "500.00"))
print(cur.fetch_arrow_table())
```

### Transactions

`adbc_driver_ibm_db2.connect()` has autocommit disabled by default (as required by PEP 249):

```python
cur.execute("INSERT INTO CUSTOMERS (ID, NAME) VALUES (?, ?)", (4, "Diana"))
conn.commit()  # or conn.rollback()
```

To run statements in autocommit mode, pass `autocommit=True` or configure the connection options:

```python
with adbc_driver_ibm_db2.connect(
    uri, conn_kwargs={"adbc.connection.autocommit": "true"}
) as conn:
    ...
```

### SSL / TLS Encrypted Connections

Connect securely to SSL-enabled Db2 instances using server certificates (`.arm`) or IBM GSKit key databases (`.kdb`):

```python
import os

import adbc_driver_ibm_db2

ssl_uri = os.environ["DB2_URI"]  # Use the server's TLS listener port.

conn = adbc_driver_ibm_db2.connect(
    ssl_uri,
    db_kwargs={
        adbc_driver_ibm_db2.DatabaseOptions.SSL_SECURITY: "SSL",
        adbc_driver_ibm_db2.DatabaseOptions.SSL_SERVER_CERT: "/etc/db2/server.arm",
    },
)
```

### Explore metadata

```python
conn.adbc_get_table_schema("CUSTOMERS")  # pyarrow.Schema
conn.adbc_get_objects(depth="columns")  # catalogs -> schemas -> tables -> columns
conn.adbc_get_table_types()  # TABLE, VIEW, MATERIALIZED QUERY TABLE, ...
conn.adbc_get_info()  # Driver and Db2 server properties
```

---

## Options

Pass these options in `db_kwargs` or `conn_kwargs`:

| Key | Constant | Description |
|-----|----------|-------------|
| `uri` | `DatabaseOptions.URI` | **Required.** Db2 CLI DSN connection string (`DATABASE=...;HOSTNAME=...;PORT=...`) |
| `adbc.connection.autocommit` | `Option.AUTOCOMMIT` | Set autocommit mode (`"true"` or `"false"`) |
| `db2.ssl.security` | `DatabaseOptions.SSL_SECURITY` | Set to `"SSL"` for TLS/SSL connections |
| `db2.ssl.server_certificate` | `DatabaseOptions.SSL_SERVER_CERT` | Path to server ARM certificate (`.arm`) |
| `db2.ssl.client_keystoredb` | `DatabaseOptions.SSL_CLIENT_KEYSTOREDB` | Path to GSKit client keystore (`.kdb`) |
| `db2.ssl.client_keystash` | `DatabaseOptions.SSL_CLIENT_KEYSTASH` | Path to GSKit keystore password stash file (`.sth`) |

---

## Feature & Type Support

### Features

| Feature | IBM Db2 ADBC Driver |
|---|---|
| Bulk Ingestion: Create | ✅ |
| Bulk Ingestion: Append | ✅ |
| Bulk Ingestion: Create/Append | ✅ |
| Bulk Ingestion: Replace | ✅ (via `DROP TABLE IF EXISTS`) |
| Bulk Ingestion: Target Schema | ✅ (`"schema"."table"`) |
| Catalog (GetObjects): depth=catalogs | ✅ |
| Catalog (GetObjects): depth=db_schemas | ✅ |
| Catalog (GetObjects): depth=tables | ✅ |
| Catalog (GetObjects): depth=columns (all) | ✅ |
| Get Table Schema | ✅ |
| Prepared Statements & Parameter Binding | ✅ |
| Transactions (`commit` / `rollback`) | ✅ |
| Streaming results as Arrow RecordBatches | ✅ |
| Large Object (LOB) chunked streaming (`CLOB`, `BLOB`, `DBCLOB`) | ✅ (64 KiB chunks) |
| Graphic / WCHAR UCS-2LE to UTF-8 transcoding | ✅ (Automatic) |
| SSL / TLS Encryption (GSKit / Server ARM) | ✅ |
| Row count after DML (`rowcount`) | ✅ (via `SQLRowCount`) |

### Types

#### Database to Arrow

| Db2 SQL Type | Apache Arrow Type | Notes |
|---|---|---|
| `SMALLINT` | `int16` | Fixed-width zero copy |
| `INTEGER` / `INT` | `int32` | Fixed-width zero copy |
| `BIGINT` | `int64` | Fixed-width zero copy |
| `REAL` / `FLOAT` | `float` | 32-bit floating point |
| `DOUBLE` | `double` | 64-bit floating point |
| `DECIMAL(p, s)` / `NUMERIC(p, s)` | `string` / `decimal128(p, s)` | Stored with exact precision |
| `DECFLOAT` | `string` | Decimal floating point |
| `CHAR(n)` / `VARCHAR(n)` / `LONG VARCHAR` | `string` | UTF-8 encoded |
| `GRAPHIC(n)` / `VARGRAPHIC(n)` / `LONG VARGRAPHIC` | `string` | Auto-transcoded from UCS-2LE to UTF-8 |
| `CLOB` / `DBCLOB` | `string` | Streamed via `SQLGetData` (64 KiB chunks) |
| `BINARY(n)` / `VARBINARY(n)` / `LONG VARBINARY` | `binary` | Raw binary |
| `BLOB` | `binary` | Streamed via `SQLGetData` (64 KiB chunks) |
| `DATE` | `date32[day]` | Days since Unix epoch |
| `TIME` | `time32[s]` | Seconds since midnight |
| `TIMESTAMP(p)` | `timestamp[us, tz=UTC]` | Microsecond precision |
| `BOOLEAN` | `bool` | 1-bit boolean |
| `XML` | `string` | Serialized XML text |

#### Arrow to Database (Ingest & Bind)

| Arrow Type | Db2 Ingest DDL Type | Parameter Bind Support |
|---|---|---|
| `bool` | `BOOLEAN` | ✅ |
| `int8`, `int16` | `SMALLINT` | ✅ |
| `int32`, `uint8`, `uint16` | `INTEGER` | ✅ |
| `int64`, `uint32`, `uint64` | `BIGINT` | ✅ |
| `float` | `REAL` | ✅ |
| `double` | `DOUBLE` | ✅ |
| `string`, `large_string` | `VARCHAR(32672)` | ✅ |
| `binary`, `large_binary` | `VARBINARY(32672)` | ✅ |
| `date32`, `date64` | `DATE` | ✅ |
| `time32`, `time64` | `TIME` | ✅ |
| `timestamp` (all units) | `TIMESTAMP` | ✅ |
| `decimal128(p, s)` | `DECIMAL(p, s)` | ✅ |
| `null` | (type-inferred) | ✅ as `NULL` |

---

## Troubleshooting

| Error | Cause & Fix |
|-------|-------------|
| `SQL30081N / Communication link failure` | Verify Db2 is running and hostname/port are reachable. |
| `SQL0204N / Table not found` | Check schema qualification or exact case (Db2 identifiers default to uppercase unless quoted). |
| `Cannot locate libadbc_driver_db2` | Install the driver wheel or set `export ADBC_DB2_DRIVER=/path/to/libadbc_driver_db2.dylib`. |
| `IBM Db2 CLI headers or library not found` | Install `pip install ibm_db` to supply `clidriver` or set `IBM_DB_HOME`. |
| `SSL Handshake / Certificate failed` | Set `db2.ssl.server_certificate` pointing to your `.arm` file or provide `client_keystoredb`. |

---

## Build from source

### 1. Build C++ Native Driver

Install [Pixi](https://pixi.sh), a C++17 compiler, and Docker (for live tests
and manylinux release builds). On Linux, install `libxml2` and `libpam0g`;
on Windows, install Visual Studio C++ tools. CMake uses an installed simdutf
library or builds the pinned version from source.

```bash
pixi run make
bash ci/scripts/run-local-tests.sh unit

# Start Db2, then run all C++ tests against it.
export DB2INST1_PASSWORD="$(openssl rand -hex 16)"
docker compose up --detach --wait db2-test
bash ci/scripts/run-local-tests.sh all
docker compose down --volumes
```

The build acquires IBM clidriver v12.1.0 and caches it under `build/clidriver/`.
Set `IBM_DB_HOME` to use an existing SDK, or `CLIDRIVER_VERSION` to select another
versioned IBM download. Supported targets are Linux x64, macOS ARM64, and
Windows x64; IBM does not provide a matching Linux ARM64 clidriver archive.
Clidriver is required at runtime and is not bundled in native driver packages.

The shared library is placed in `build/libadbc_driver_db2.so` (`.dylib` on
macOS, `.dll` on Windows). CMake trees are separated by build mode and target.
The local runner supports `unit`, `validate` (C++ ADBC validation), `cpp`/`all`
(all C++ suites), and `build`. Keep `DB2INST1_PASSWORD` in the same shell for
the lifetime of the Compose instance. Its port is bound to `127.0.0.1`.
Set `ADBC_DB2_TEST_URI` to use another database. For a local TLS keystore,
set `DB2_SSL_KEYDB_PW` when creating it and reuse that value when reopening it.
The local runner accepts `DB2_USE_SSL` and `DB2_SSL_CERT` for the Compose instance.

For native package builds and checks on Linux:

```bash
pixi run adbc-make run --always-execute check CI=true
```

This runs the release build in the manylinux container. To initialize the SDK
runtime environment in a Bash shell:

```bash
export IBM_DB_HOME="$(ci/scripts/acquire-clidriver.sh linux amd64)"
eval "$(ci/scripts/ibm-db-env.sh)"
```

#### Build directly with CMake

You can also build without Pixi. Install CMake 3.18 or newer, Ninja, a C++17
compiler, and the platform dependencies listed above. Run these commands from
the repository root in Bash (Linux x64 shown; use `macos arm64` for Apple Silicon):

```bash
# Alternatively, set IBM_DB_HOME to an existing clidriver installation.
export IBM_DB_HOME="$(ci/scripts/acquire-clidriver.sh linux amd64)"
eval "$(ci/scripts/ibm-db-env.sh)"

cmake -S . -B build/cmake -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DADBC_BUILD_SHARED=ON \
  -DADBC_BUILD_STATIC=ON \
  -DADBC_BUILD_TESTS=ON \
  -DADBC_TEST_LINKAGE=static \
  -DADBC_BUILD_BENCHMARKS=OFF
cmake --build build/cmake --parallel 2

# Offline unit tests only; the anchored label excludes live tests.
ctest --test-dir build/cmake -L '^driver-db2$' --output-on-failure
```

Tests link the static library so they can access internal driver helpers.
CMake downloads GoogleTest if it is not already installed. The shared driver
is in `build/cmake/c/driver/db2/`; this build does not copy it to `build/`.
For a release build without tests, use `-DCMAKE_BUILD_TYPE=Release`,
`-DADBC_BUILD_TESTS=OFF`, and `-DADBC_BUILD_STATIC=OFF`, and omit
`-DADBC_TEST_LINKAGE=static`.

On Windows, use Git Bash and acquire `windows amd64`. Replace `-G Ninja`
with `-A x64`; Visual Studio 2026 requires CMake 4.2 or newer.
Pass `--config Debug` to the build command and `--build-config Debug` to CTest;
the DLL is under `build/cmake/c/driver/db2/Debug/`.

To run the integration and C++ validation suites on Linux:

```bash
export DB2INST1_PASSWORD="$(openssl rand -hex 16)"
docker compose up --detach --wait db2-test
export ADBC_DB2_TEST_URI="$(ci/scripts/db2-test-uri.sh)"
ctest --test-dir build/cmake -L '^driver-db2-(integration|validation)$' --output-on-failure
docker compose down --volumes
```

### Workflow maintenance

Edit `.github/workflows/generate.toml` and `adbc-make.toml`, then regenerate:

```bash
uvx --from git+https://github.com/adbc-drivers/dev adbc-gen-workflow generate "$(pwd)"
```

Check in the generated workflows, `pixi.toml`, and `pixi.lock`. Generated tests
run offline on all supported platforms and live tests on Linux. The shared
Python validation suite runs on Linux; see [validation setup](validation/README.md).
Python wheel Packaging and Release remain separate workflows.

### 2. Build Python Wheel

From the repository root, build the shared driver first. CMake stages the
library in `python/adbc_driver_ibm_db2/` on Linux, macOS and Windows. The
`pixi run make` command above does this, as does building the
`adbc_driver_db2_shared` target in a configured CMake build.

```bash
python -m pip wheel --no-deps ./python --wheel-dir dist/
python -m pip install dist/adbc_driver_ibm_db2-*.whl
```

---

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for development setup, bug reports,
feature requests and private security reporting.

## License

Licensed under the [Apache License, Version 2.0](LICENSE.txt).
See [NOTICE.txt](NOTICE.txt) for details and third-party notices.
