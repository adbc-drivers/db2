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

# Acquire clidriver — fall back to ibm_db pip package when the IBM CDN
# (public.dhe.ibm.com) is unreachable (e.g. hdm / iawanish org runners).
if cli_home="$("${repo_root}/ci/scripts/acquire-clidriver.sh" "$2" "$3" 2>/dev/null)"; then
  echo "clidriver acquired from CDN: ${cli_home}"
else
  echo "CDN unreachable — falling back to pip install ibm_db for clidriver"
  pip install --quiet ibm_db
  cli_home="$(python -c "import ibm_db, os; print(os.path.dirname(os.path.dirname(ibm_db.__file__)) + '/clidriver')" 2>/dev/null || \
              python -c "import ibm_db; import importlib.resources as r; print(str(r.files('clidriverd')))" 2>/dev/null || \
              find "$(python -c 'import site; print(site.getsitepackages()[0])')" -name 'clidriver' -type d | head -1)"
  echo "clidriver from ibm_db: ${cli_home}"
fi

IBM_DB_HOME="$cli_home" "${repo_root}/ci/scripts/ibm-db-env.sh" > "${repo_root}/.env.build"

if [[ "$2" == linux && "${GITHUB_ACTIONS:-false}" == true ]]; then
  # The Compose service and its clients run in separate steps of the same job.
  if [[ "$1" == test && -z "${DB2INST1_PASSWORD:-}" ]]; then
    test_password="$(openssl rand -hex 16)"
    printf '::add-mask::%s\n' "$test_password"
    printf 'DB2INST1_PASSWORD=%s\n' "$test_password" >> "$GITHUB_ENV"
  fi
  sudo apt-get update
  # libxml2 was renamed to libxml2-16 in Ubuntu 26.04 (Resolute).
  # libpam0g is unchanged across Ubuntu 24 and 26.
  if apt-cache show libxml2-16 >/dev/null 2>&1; then
    XML_PKG="libxml2-16"
  else
    XML_PKG="libxml2"
  fi
  echo "Installing runtime dependencies: libpam0g ${XML_PKG}"
  sudo apt-get install -y libpam0g "${XML_PKG}"

  # The Db2 clidriver was built against libxml2.so.2 (old soname).
  # On Ubuntu 26 the library ships as libxml2-16.so.2 and the old name
  # libxml2.so.2 no longer exists.  Fix in two places:
  #   1. System path (/usr/lib/x86_64-linux-gnu/) for compiled binaries
  #      that use the system linker cache (CTest, adbc-driver-db2-test).
  #   2. clidriver/lib/ for Python adbc_driver_manager dlopen via
  #      LD_LIBRARY_PATH (pixi validation suite).
  # The Db2 clidriver needs libxml2.so.2.  On Ubuntu 26, libxml2 was
  # re-versioned: the package is now libxml2-16 and the soname shipped is
  # libxml2.so.16 (not libxml2.so.2).  We create a libxml2.so.2 compat
  # symlink pointing at whatever real versioned .so the installed package
  # provides — in two locations so both compiled binaries and Python dlopen
  # can find it.
  #
  # Strategy: ask dpkg for all files in the libxml2 runtime package, then
  # pick the first real shared library file (any soname).
  # Find the real versioned .so — search anywhere under /usr/lib, not just
  # the standard multi-arch dir, because Ubuntu 26 may place it differently.
  LIBXML2_SO=$(find /usr/lib -name 'libxml2*.so.*' ! -name 'libxml2.so.2' ! -type l \
    2>/dev/null | head -1 || true)
  echo "Real libxml2 shared library: ${LIBXML2_SO:-not found}"
  if [[ -n "$LIBXML2_SO" && -f "$LIBXML2_SO" ]]; then
    # 1. System symlink — needed by compiled binaries / CTest
    if [[ ! -e /usr/lib/x86_64-linux-gnu/libxml2.so.2 ]]; then
      sudo ln -sf "$LIBXML2_SO" /usr/lib/x86_64-linux-gnu/libxml2.so.2
      sudo ldconfig
      echo "Created system compat symlink: libxml2.so.2 -> $LIBXML2_SO"
    fi
    # 2. clidriver/lib symlink — needed by pixi adbc_driver_manager dlopen
    CLI_LIB="${cli_home}/lib"
    if [[ -d "$CLI_LIB" && ! -e "${CLI_LIB}/libxml2.so.2" ]]; then
      ln -sf "$LIBXML2_SO" "${CLI_LIB}/libxml2.so.2"
      echo "Created clidriver compat symlink: ${CLI_LIB}/libxml2.so.2 -> $LIBXML2_SO"
    fi
  else
    echo "Warning: could not locate real libxml2 .so — listing /usr/lib for diagnosis:"
    find /usr/lib/x86_64-linux-gnu -name 'libxml2*' 2>/dev/null || true
  fi
fi
