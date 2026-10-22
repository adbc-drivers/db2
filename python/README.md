# adbc-driver-ibm-db2

IBM Db2 driver for the [Arrow Database Connectivity (ADBC)](https://arrow.apache.org/adbc/) specification.

## Installation

### From prebuilt wheel

This is a beta (pre-release), so `--pre` is required. The Db2 client libraries (`clidriver`) come from the `ibm_db` package, which is installed automatically as a dependency.

```bash
pip install --pre "adbc-driver-ibm-db2[dbapi]"
```

### From source

```bash
# Build binary wheel from local source
pip wheel python/ -w dist/

# Install the built wheel
pip install dist/adbc_driver_ibm_db2-*.whl

# Or install directly from source directory
pip install python/
```

## Usage

```python
import adbc_driver_ibm_db2

# Plain TCP connection
conn = adbc_driver_ibm_db2.connect(
    "DATABASE=testdb;UID=db2user;PWD=secret;"
    "HOSTNAME=db2host;PORT=50000;PROTOCOL=TCPIP"
)
with conn.cursor() as cur:
    cur.execute("SELECT 1 FROM SYSIBM.SYSDUMMY1")
    print(cur.fetchone())
conn.close()

# SSL connection
conn = adbc_driver_ibm_db2.connect(
    "DATABASE=testdb;UID=db2user;PWD=secret;"
    "HOSTNAME=db2host;PORT=50001;PROTOCOL=TCPIP",
    db_kwargs={
        adbc_driver_ibm_db2.DatabaseOptions.SSL_SECURITY:    "SSL",
        adbc_driver_ibm_db2.DatabaseOptions.SSL_SERVER_CERT: "/path/to/server.arm",
    }
)
```

## Environment variables

| Variable | Purpose |
|---|---|
| `IBM_DB_HOME` | *(Optional)* Override path to Db2 `clidriver`. Auto-discovered from `ibm_db` if not set. |
| `ADBC_DB2_DRIVER` | *(Optional)* Override path to `libadbc_driver_db2.dylib` / `.so` at runtime. |

## License

Apache License 2.0. See [NOTICE.txt](../NOTICE.txt) for attribution.
