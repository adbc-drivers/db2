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
  printf 'usage: %s <test|release> <linux|macos|windows> <amd64|arm64>\n' "$0" >&2
  exit 2
fi
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cli_home="$("${repo_root}/ci/scripts/acquire-clidriver.sh" "$2" "$3")"
IBM_DB_HOME="$cli_home" "${repo_root}/ci/scripts/ibm-db-env.sh" > "${repo_root}/.env.build"

if [[ "$2" == linux && "${GITHUB_ACTIONS:-false}" == true ]]; then
  sudo apt-get update
  sudo apt-get install -y libxml2 libpam0g
fi
