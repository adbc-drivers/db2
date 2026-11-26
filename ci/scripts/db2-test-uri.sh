#!/usr/bin/env bash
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

set -euo pipefail

# The Db2 CLI uses semicolons to separate connection string keywords.
: "${DB2INST1_PASSWORD:?Set DB2INST1_PASSWORD to the password for the Compose test instance}"
if [[ "$DB2INST1_PASSWORD" == *';'* ]]; then
  echo "Db2 CLI passwords cannot contain a semicolon" >&2
  exit 1
fi
printf 'DATABASE=testdb;UID=db2inst1;PWD=%s;HOSTNAME=127.0.0.1;PORT=%s;PROTOCOL=TCPIP\n' \
  "$DB2INST1_PASSWORD" "${1:-50000}"
