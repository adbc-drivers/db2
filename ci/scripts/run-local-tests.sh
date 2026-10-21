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

# Local build / unit / ADBC validation / full C++ test runner.
#
# Usage:
#   bash ci/scripts/run-local-tests.sh [mode]
#
# Modes:
#   unit         C++ unit tests only (no live Db2)  [default]
#   validate     ADBC validation suite (needs Db2)
#   cpp          Full C++ driver suite via ctest (needs Db2)
#   all          unit + validate + cpp
#   build        Configure + build only
#
# Environment:
#   BUILD_DIR            CMake build dir (default: build)
#   FORCE_BUILD=1        Always reconfigure/rebuild
#   ADBC_DB2_TEST_URI    Connection string (default: local testdb on 50000)
#   DB2_USE_SSL=1        Use SSL URI on port 50001 (requires DB2_SSL_CERT)
#   DB2_SSL_CERT         Path to server .arm certificate
#
# Examples:
#   bash ci/scripts/run-local-tests.sh unit
#   bash ci/scripts/run-local-tests.sh validate
#   bash ci/scripts/run-local-tests.sh cpp
#   bash ci/scripts/run-local-tests.sh all
#   DB2_USE_SSL=1 DB2_SSL_CERT=$HOME/ssl/db2server.arm bash ci/scripts/run-local-tests.sh validate

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "${ROOT}"

MODE="${1:-${MODE:-unit}}"
BUILD_DIR="${BUILD_DIR:-build}"
TEST_BIN="${ROOT}/${BUILD_DIR}/c/driver/db2/adbc-driver-db2-test"
DRIVER_DIR="${ROOT}/${BUILD_DIR}/c/driver/db2"

UNIT_FILTER='Db2TypeMappingTest.*:Db2DateUtilTest.*:Db2ConnectionStringTest.*:Db2IdentifierTest.*'
VALIDATE_FILTER='Db2DatabaseTest.*:Db2ConnectionTest.*:Db2StatementTest.*'

DEFAULT_URI='DATABASE=testdb;UID=db2inst1;PWD=password;HOSTNAME=localhost;PORT=50000;PROTOCOL=TCPIP'

log() { printf '==> %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

# Redact PWD / PASSWORD / SSLClientKeystash values before logging.
redact_uri() {
  local uri="$1"
  uri="$(printf '%s' "$uri" | sed -E \
    -e 's/(PWD|PASSWORD|SSLClientKeystash)=[^;]*/\1=***/Ig')"
  printf '%s' "$uri"
}

usage() {
  sed -n '20,44p' "$0" >&2
  exit 2
}

setup_env() {
  if ! python3 -c 'import ibm_db' >/dev/null 2>&1; then
    die "ibm_db is not installed (pip install ibm_db)"
  fi

  # ibm-db-env.sh also emits a multi-line LDFLAGS block that breaks zsh eval.
  # shellcheck disable=SC1090
  eval "$(bash "${ROOT}/ci/scripts/ibm-db-env.sh" | grep -E '^(export )?(IBM_DB_HOME|IBM_DB_LIBS|DYLD_LIBRARY_PATH|LD_LIBRARY_PATH)=')"

  if [[ "$(uname -s)" = "Darwin" ]]; then
    export DYLD_LIBRARY_PATH="${DRIVER_DIR}:${IBM_DB_HOME}/lib:${IBM_DB_LIBS:-}:${DYLD_LIBRARY_PATH:-}"
  else
    export LD_LIBRARY_PATH="${DRIVER_DIR}:${IBM_DB_HOME}/lib:${IBM_DB_LIBS:-}:${LD_LIBRARY_PATH:-}"
  fi

  export ADBC_DB2_TEST_URI="${ADBC_DB2_TEST_URI:-${DEFAULT_URI}}"

  if [[ "${DB2_USE_SSL:-0}" =~ ^(1|true|yes)$ ]]; then
    [[ -n "${DB2_SSL_CERT:-}" ]] || die "DB2_USE_SSL=1 requires DB2_SSL_CERT"
    [[ -f "${DB2_SSL_CERT}" ]] || die "DB2_SSL_CERT not found: ${DB2_SSL_CERT}"
    export ADBC_DB2_TEST_URI="DATABASE=testdb;UID=db2inst1;PWD=password;HOSTNAME=localhost;PORT=50001;PROTOCOL=TCPIP;SECURITY=SSL;SSLServerCertificate=${DB2_SSL_CERT}"
    log "SSL enabled (port 50001, cert=${DB2_SSL_CERT})"
  fi

  log "IBM_DB_HOME=${IBM_DB_HOME}"
  log "ADBC_DB2_TEST_URI=$(redact_uri "${ADBC_DB2_TEST_URI}")"
}

ensure_build() {
  if [[ "${FORCE_BUILD:-0}" =~ ^(1|true|yes)$ ]] || [[ ! -x "${TEST_BIN}" ]]; then
    log "Configuring CMake (${BUILD_DIR})..."
    cmake_args=(-S "${ROOT}" -B "${BUILD_DIR}"
      -DCMAKE_BUILD_TYPE=Debug
      -DADBC_BUILD_SHARED=ON
      -DADBC_BUILD_TESTS=ON)
    if [[ ! -f "${BUILD_DIR}/CMakeCache.txt" ]]; then
      cmake_args+=(-G Ninja)
    fi
    cmake "${cmake_args[@]}"
    log "Building..."
    cmake --build "${BUILD_DIR}"
  else
    log "Using existing test binary: ${TEST_BIN}"
  fi
  [[ -x "${TEST_BIN}" ]] || die "test binary missing: ${TEST_BIN}"
}

run_unit() {
  log "C++ unit tests (no Db2 required)"
  "${TEST_BIN}" --gtest_filter="${UNIT_FILTER}"
}

run_validate() {
  log "ADBC validation suite"
  "${TEST_BIN}" --gtest_filter="${VALIDATE_FILTER}"
}

run_cpp() {
  log "Full C++ driver suite (ctest -L driver-db2)"
  ctest --test-dir "${BUILD_DIR}" -L driver-db2 --output-on-failure
}

case "${MODE}" in
  -h|--help|help) usage ;;
  build)
    setup_env
    FORCE_BUILD=1 ensure_build
    log "Build complete."
    ;;
  unit)
    setup_env
    ensure_build
    run_unit
    ;;
  validate)
    setup_env
    ensure_build
    run_validate
    ;;
  cpp)
    setup_env
    ensure_build
    run_cpp
    ;;
  all)
    setup_env
    ensure_build
    run_unit
    run_validate
    run_cpp
    log "All modes completed."
    ;;
  *)
    die "unknown mode '${MODE}' (try: unit|validate|cpp|all|build)"
    ;;
esac
