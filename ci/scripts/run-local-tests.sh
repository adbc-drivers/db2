#!/usr/bin/env bash
# Licensed to the Apache Software Foundation (ASF) under one
# or more contributor license agreements.  See the NOTICE file
# distributed with this work for additional information
# regarding copyright ownership.  The ASF licenses this file
# to you under the Apache License, Version 2.0 (the
# "License"); you may not use this file except in compliance
# with the License.  You may obtain a copy of the License at
#
#   http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing,
# software distributed under the License is distributed on an
# "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
# KIND, either express or implied.  See the License for the
# specific language governing permissions and limitations
# under the License.

# Local runner: unit (default), validate, cpp, all, or build.
set -euo pipefail
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$repo_root"
mode="${1:-unit}"
case "$mode" in
  unit|validate|cpp|all|build) ;;
  *) printf 'usage: %s [unit|validate|cpp|all|build]\n' "$0" >&2; exit 2 ;;
esac
case "$(uname -s)" in
  Linux) platform=linux ;;
  Darwin) platform=macos ;;
  MINGW*|MSYS*|CYGWIN*) platform=windows ;;
  *) printf 'unsupported platform\n' >&2; exit 2 ;;
esac
case "$(uname -m)" in
  x86_64|amd64) arch=amd64 ;;
  arm64|aarch64) arch=arm64 ;;
  *) printf 'unsupported architecture\n' >&2; exit 2 ;;
esac

pixi run adbc-make run --always-execute build DEBUG=true
if [[ "$mode" == build ]]; then
  exit 0
fi
cli_home="$(ci/scripts/acquire-clidriver.sh "$platform" "$arch")"
export IBM_DB_HOME="$cli_home"
cli_env="$(ci/scripts/ibm-db-env.sh)"
eval "$cli_env"
build_dir="${repo_root}/build/ci-test-${platform}-${arch}"

if [[ "$mode" != unit ]]; then
  export ADBC_DB2_TEST_URI="${ADBC_DB2_TEST_URI:-DATABASE=testdb;UID=db2inst1;PWD=password;HOSTNAME=localhost;PORT=50000;PROTOCOL=TCPIP}"
  if [[ "${DB2_USE_SSL:-0}" =~ ^(1|true|yes)$ ]]; then
    if [[ ! -f "${DB2_SSL_CERT:-}" ]]; then
      printf 'DB2_USE_SSL requires DB2_SSL_CERT pointing to the server certificate\n' >&2
      exit 1
    fi
    export ADBC_DB2_TEST_URI="DATABASE=testdb;UID=db2inst1;PWD=password;HOSTNAME=localhost;PORT=50001;PROTOCOL=TCPIP;SECURITY=SSL;SSLServerCertificate=${DB2_SSL_CERT}"
  fi
fi
case "$mode" in
  unit) label='^driver-db2$' ;;
  validate) label='^driver-db2-validation$' ;;
  cpp|all) label='^driver-db2($|-integration$|-validation$)' ;;
esac
pixi run ctest --test-dir "$build_dir" --build-config Debug -L "$label" --output-on-failure --no-tests=error
