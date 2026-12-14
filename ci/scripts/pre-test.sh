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

if [[ $# -ne 3 ]]; then
  printf 'usage: %s <linux|macos|windows> <amd64|arm64|ppc64le> <service>\n' "$0" >&2
  exit 2
fi
platform="$1"
arch="$2"
service="$3"
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cli_home="$("${repo_root}/ci/scripts/acquire-clidriver.sh" "$platform" "$arch")"
export IBM_DB_HOME="$cli_home"
cli_env="$("${repo_root}/ci/scripts/ibm-db-env.sh")"
eval "$cli_env"

if [[ "$platform" == linux && "$service" == db2-test && "${GITHUB_ACTIONS:-false}" == true ]]; then
  export DB2_URI="${DB2_URI:-DATABASE=testdb;UID=db2inst1;PWD=password;HOSTNAME=127.0.0.1;PORT=50000;PROTOCOL=TCPIP}"
fi

{
  printf '%s\n' "$cli_env"
  if [[ -n "${DB2_URI:-}" ]]; then
    printf 'export DB2_URI=%q\n' "$DB2_URI"
  fi
} > "${repo_root}/.env.override"
