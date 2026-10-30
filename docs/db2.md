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

## Connecting

Provide a Db2 CLI connection string as the `uri` database option:

```python
from adbc_driver_manager import dbapi

with dbapi.connect(
    driver="db2",
    db_kwargs={
        "uri": "DATABASE=testdb;HOSTNAME=localhost;PORT=50000;PROTOCOL=TCPIP;UID=db2inst1;PWD=password",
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
