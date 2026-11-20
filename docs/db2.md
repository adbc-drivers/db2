---
# Copyright (c) 2026 ADBC Drivers Contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#         http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

{}
---

{{ cross_reference|safe }}
# Db2 Driver {{ version }}

{{ heading|safe }}

This driver provides access to IBM Db2 through the Db2 CLI.

## Installing the Db2 CLI driver

The driver needs IBM's Db2 CLI driver (the "clidriver") at run time. Download it
from IBM, then tell your system where its libraries are.

### Download

1. Open IBM's download page:
   <https://public.dhe.ibm.com/ibmdl/export/pub/software/data/db2/drivers/odbc_cli/>
2. Open the folder for the version you want (for example `v12.1.0`) and download
   the file for your platform:

   | Platform       | File                        |
   | -------------- | --------------------------- |
   | Linux x86-64   | `linuxx64_odbc_cli.tar.gz`  |
   | macOS arm64    | `macarm64_odbc_cli.tar.gz`  |
   | Windows x86-64 | `ntx64_odbc_cli.zip`        |

3. Unpack the file. It contains a folder named `clidriver`. Keep the whole
   folder; do not copy only the `libdb2` library out of it.

To download from a terminal instead (Linux x86-64 shown; change the file name
for other platforms):

```bash
mkdir -p "$HOME/db2" && cd "$HOME/db2"
curl -fLO https://public.dhe.ibm.com/ibmdl/export/pub/software/data/db2/drivers/odbc_cli/v12.1.0/linuxx64_odbc_cli.tar.gz
tar xzf linuxx64_odbc_cli.tar.gz
```

On macOS, a file downloaded through a browser may be quarantined and the system
may refuse to load `libdb2.dylib`. Downloading with `curl`, or running
`xattr -dr com.apple.quarantine clidriver` on the unpacked folder, avoids this.

### Tell the system where the libraries are

Set the variable for your platform in the same shell that starts your program,
before it starts. Replace `$HOME/db2` with the folder you unpacked into.

| Platform | Variable            | Value                           |
| -------- | ------------------- | ------------------------------- |
| Linux    | `LD_LIBRARY_PATH`   | `$HOME/db2/clidriver/lib`       |
| macOS    | `DYLD_LIBRARY_PATH` | `$HOME/db2/clidriver/lib`       |
| Windows  | `PATH`              | `<unpack folder>\clidriver\bin` |

For example, on Linux:

```bash
export LD_LIBRARY_PATH="$HOME/db2/clidriver/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
```

## Connecting

Provide a Db2 CLI connection string as the `uri` database option. The driver
passes the string unchanged to the Db2 CLI function `SQLDriverConnect`, so it
uses Db2 CLI `KEYWORD=value;` syntax. It is not parsed as a URL.

```python
import os

from adbc_driver_manager import dbapi

with dbapi.connect(
    driver="db2",
    db_kwargs={
        "uri": "DATABASE=testdb;HOSTNAME=localhost;PORT=50000;PROTOCOL=TCPIP;"
        f"UID=db2inst1;PWD={os.environ['DB2_PASSWORD']}",
    },
) as connection:
    pass
```

Keep the password out of your source code, for example by reading it from an
environment variable as above.

| Keyword    | Meaning                                              |
| ---------- | ---------------------------------------------------- |
| `DATABASE` | Name of the database to connect to                   |
| `HOSTNAME` | Host name or IP address of the Db2 server            |
| `PORT`     | Port the Db2 server listens on                       |
| `PROTOCOL` | Communication protocol; use `TCPIP`                  |
| `UID`      | User name                                            |
| `PWD`      | Password                                             |

Any other Db2 CLI keyword can be added to the string in the same way.

### Connecting with SSL

SSL needs a port on which the server accepts SSL connections; ask your database
administrator for it. Add `SECURITY=SSL` to the connection string:

```text
DATABASE=testdb;HOSTNAME=db2.example.com;PORT=50001;PROTOCOL=TCPIP;UID=db2inst1;PWD=...;SECURITY=SSL
```

Which other settings you need depends on the server certificate:

- **Certificate signed by a widely used certificate authority.** Per IBM's
  documentation, the Db2 CLI driver ships a default set of root certificates, so
  `SECURITY=SSL` alone is normally enough.
- **Self-signed or private certificate.** Give the driver the server certificate
  file (`.arm`) with `SSLServerCertificate`:

  ```text
  ...;SECURITY=SSL;SSLServerCertificate=/path/to/server.arm
  ```

- **Your own client key database.** Use `SSLClientKeystoredb` (the `.kdb` file)
  and `SSLClientKeystash` (the `.sth` file that holds its password).

SSL uses IBM's GSKit libraries, which ship inside the `clidriver` folder, so keep
the folder intact.

You can set these in the connection string as shown, or as separate database
options. The driver adds an option's keyword to the connection string only when
that keyword (in the same capitalization) is not already in it, so use one method
per setting.

| Database option              | Connection string keyword | Meaning                           |
| ---------------------------- | ------------------------- | --------------------------------- |
| `db2.ssl.security`           | `SECURITY`                | `SSL` turns on SSL                |
| `db2.ssl.client_keystoredb`  | `SSLClientKeystoredb`     | Client key database (`.kdb`)      |
| `db2.ssl.client_keystash`    | `SSLClientKeystash`       | Stash file (`.sth`) with password |
| `db2.ssl.server_certificate` | `SSLServerCertificate`    | Server certificate (`.arm`)       |

```python
import os

from adbc_driver_manager import dbapi

with dbapi.connect(
    driver="db2",
    db_kwargs={
        "uri": "DATABASE=testdb;HOSTNAME=db2.example.com;PORT=50001;PROTOCOL=TCPIP;"
        f"UID=db2inst1;PWD={os.environ['DB2_PASSWORD']}",
        "db2.ssl.security": "SSL",
        "db2.ssl.server_certificate": "/path/to/server.arm",
    },
) as connection:
    pass
```

## Feature & Type Support

{{ features|safe }}

### Types

{{ types|safe }}

## Compatibility

{{ compatibility_info|safe }}

{{ footnotes|safe }}
