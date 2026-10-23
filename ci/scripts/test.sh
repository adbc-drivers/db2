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

if [[ $# -ne 2 ]]; then
  printf 'usage: %s <linux|macos|windows> <amd64|arm64>\n' "$0" >&2
  exit 2
fi
platform="$1"
arch="$2"
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cli_home="$("${repo_root}/ci/scripts/acquire-clidriver.sh" "$platform" "$arch")"
export IBM_DB_HOME="$cli_home"
cli_env="$("${repo_root}/ci/scripts/ibm-db-env.sh")"
eval "$cli_env"
build_dir="${repo_root}/build/ci-test-${platform}-${arch}"
ctest --test-dir "$build_dir" --build-config Debug -L '^driver-db2$' --output-on-failure --no-tests=error

# CI starts the service on Linux only. Local users opt in with a URI.
if [[ "$platform" == linux && "${GITHUB_ACTIONS:-false}" == true ]]; then
  export ADBC_DB2_TEST_URI="${ADBC_DB2_TEST_URI:-DATABASE=testdb;UID=db2inst1;PWD=password;HOSTNAME=127.0.0.1;PORT=50000;PROTOCOL=TCPIP}"
fi
if [[ -n "${ADBC_DB2_TEST_URI:-}" ]]; then
  export PYTHONPATH="${repo_root}/python${PYTHONPATH:+:${PYTHONPATH}}"
  case "$platform" in
    linux) extension=so ;;
    macos) extension=dylib ;;
    windows) extension=dll ;;
  esac
  export ADBC_DB2_DRIVER="${repo_root}/build/libadbc_driver_db2.${extension}"
  if [[ "$platform" == linux && "${GITHUB_ACTIONS:-false}" == true ]]; then
    pixi run python "${repo_root}/ci/wait_for_db2.py"
  fi
  ctest --test-dir "$build_dir" --build-config Debug \
    -L '^driver-db2-(integration|validation)$' --output-on-failure --no-tests=error
  pixi run python "${repo_root}/ci/test_dbapi.py"
fi
