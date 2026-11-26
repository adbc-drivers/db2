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

# Validation Suite Setup

Run these commands from the repository root:

1. Build the driver:

   ```shell
   pixi run make
   ```

2. Start the test database:

   ```shell
   docker compose up --detach --wait db2-test
   ```

3. Configure the connection and CLI library environment (Linux):

   ```shell
   export DB2_URI='DATABASE=testdb;UID=db2inst1;PWD=password;HOSTNAME=127.0.0.1;PORT=50000;PROTOCOL=TCPIP'
   export IBM_DB_HOME="$(ci/scripts/acquire-clidriver.sh linux amd64)"
   eval "$(ci/scripts/ibm-db-env.sh)"
   ```

   The suite uses the library in `build/` and the Compose database's `TESTDB`
   catalog and `DB2INST1` schema. `DB2_URI` can point to another instance with
   the same test setup. Without `DB2_URI`, connection-dependent tests skip.

4. Collect or run the tests:

   ```shell
   pixi run validate --collect-only
   pixi run validate
   ```

   Use `-k` to select a subset. `--vendor-version latest` is accepted for CI
   compatibility; the suite currently defines one Db2 configuration.

Generate documentation from `validation-report*.xml` with:

```shell
pixi run gendocs --output generated
```
