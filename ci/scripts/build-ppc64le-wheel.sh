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
#
# Build the adbc-driver-ibm-db2 wheel for linux/ppc64le.
#
# PyPI has no ppc64le wheel of adbc-driver-manager, so this wheel bundles it:
#   1. build the manager from its hash-pinned PyPI sdist with -mcpu=power9
#   2. stage it, and the Db2 driver library, into python/
#   3. build the wheel and repair it with auditwheel
#
# -mcpu=power9 is the baseline for POWER9 and POWER10: POWER10 runs POWER9
# code, but POWER10-only instructions fault on POWER9.
#
# The manager's Cython extensions are CPython-version specific.  The manager is
# built once per interpreter (CPython 3.11 - 3.14, installed in the GitHub
# toolcache by IBM/setup-python-pz, never conda) and all the extension variants
# are put side by side in one package.  Python's import system picks the file whose
# suffix matches the running interpreter.  The wheel is tagged
# cp311.cp312.cp313.cp314-none-<plat> (see python/setup.py).
#
# ibm_db is bundled too, so the customer needs neither ibm_db nor the IBM Power
# index. Unlike the previous approach, ibm_db is built from its source
# distribution for each supported CPython version (3.11 - 3.14).
#
# The ibm_db source build downloads the Db2 CLI Driver itself, from
# .../odbc_cli/${CLIDRIVER_VERSION}/ (default v12.1.4) or from
# IBM_DB_INSTALLER_URL if that is set.  It does so only when IBM_DB_HOME is
# unset.  The first Python build therefore runs with IBM_DB_HOME unset and
# packages the CLI Driver as clidriver/ in its wheel; that copy is kept and
# staged for the final ADBC wheel.  The remaining Python builds point
# IBM_DB_HOME at it, and their wheels contain no CLI Driver.
#
# python/_ibm_db_stage/ contains:
#   - one ibm_db.cpython-3XX-*.so per supported Python version
#   - shared Python files (ibm_db_dbi.py, ibm_db_ctx.py, certs/)
#   - the Db2 CLI Driver
#
# The CLI Driver version is explicitly selected and checked before packaging.
# auditwheel must not graft another copy of libdb2/libDB2xml4c.

set -euo pipefail

if [[ $# -gt 1 ]]; then
  printf 'usage: %s [path/to/libadbc_driver_db2.so]\n' "$0" >&2
  exit 2
fi
if [[ "$(uname -s)" != Linux || "$(uname -m)" != ppc64le ]]; then
  printf 'this script builds the linux/ppc64le wheel and must run on ppc64le\n' >&2
  exit 2
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
driver="${1:-${repo_root}/build/libadbc_driver_db2.so}"
python="${PYTHON:-python3}"
toolcache="${PYTHON_TOOLCACHE:-${RUNNER_TOOL_CACHE:-/opt/hostedtoolcache}}/Python"
versions=(3.11 3.12 3.13 3.14)
# glibc 2.39 / libstdc++ GCC 14: the manager sources include <iostream>, which
# GCC 13+ compiles into a GLIBCXX_3.4.32 reference.  The wheel therefore
# installs on RHEL 10 (glibc 2.39) and newer only.
plat="${PLAT:-manylinux_2_39_ppc64le}"

ibm_db_version="${IBM_DB_VERSION:-3.4.0}"

# Directory name on IBM's download site (.../odbc_cli/<version>/).  It is the
# three-part "v12.1.4"; "v12.1.4.0" is a 404.
clidriver_version="${CLIDRIVER_VERSION:-v12.1.4}"

work="${repo_root}/build/ppc64le-wheel"
shared_clidriver="${work}/shared-clidriver"

manager_version=1.13.0
manager_sha256=72d616e43d03b735e4000b653307531a2d1820f1f7e0ce949656f0ab939bd53e

if [[ ! -f "$driver" ]]; then
  printf 'driver library not found: %s\n' "$driver" >&2
  exit 2
fi

py_dir="${repo_root}/python"
raw="${repo_root}/dist-raw"
out="${repo_root}/dist"
rm -rf "$work" "$raw" "$out" "${py_dir}/build" "${py_dir}"/*.egg-info
rm -rf "${py_dir}/adbc_driver_manager" "${py_dir}"/*-adbc-driver-manager.txt
rm -rf "${py_dir}/_ibm_db_stage" "${py_dir}/LICENSE-ibm_db.txt"
rm -f "${py_dir}"/adbc_driver_ibm_db2/*.so "${py_dir}"/adbc_driver_ibm_db2/*.dylib
mkdir -p "$work"

echo "=== build tool python: $("$python" --version), $(command -v "$python")"

# 1. Build the driver manager from the pinned sdist, once per interpreter, and
#    stage it and the Db2 driver library into python/.
printf 'adbc-driver-manager==%s --hash=sha256:%s\n' "$manager_version" "$manager_sha256" > "${work}/requirements.txt"
first=1
for short in "${versions[@]}"; do
  # Newest patch release of this minor version in the GitHub toolcache.
  py="$(ls -d "${toolcache}/${short}".*/ppc64le/bin/python"${short}" 2>/dev/null | sort -V | tail -1 || true)"
  if [[ -z "$py" || ! -x "$py" ]]; then
    printf 'missing python %s in %s\n' "$short" "$toolcache" >&2
    printf 'install it with IBM/setup-python-pz\n' >&2
    exit 1
  fi
  echo "=== python ${short}: ${py}"
  log="${work}/manager-build-${short}.log"
  echo "=== building adbc-driver-manager ${manager_version} for python ${short} with -mcpu=power9"
  CFLAGS="-mcpu=power9" CXXFLAGS="-mcpu=power9" \
    LDSHARED="gcc -shared" LDCXXSHARED="g++ -shared" PIP_ROOT_USER_ACTION=ignore \
    "$py" -m pip wheel -v --no-cache-dir --no-deps --no-binary adbc-driver-manager --require-hashes \
    -r "${work}/requirements.txt" -w "${work}/manager-${short}" > "$log" 2>&1 \
    || { tail -30 "$log" >&2; exit 1; }

  # Every compile line must have -mcpu=power9 as its LAST -mcpu flag (the last
  # one wins); a line with no -mcpu at all counts as bad too.
  read -r total bad < <(grep -E ' -c .*\.(cc|cpp) ' "$log" \
    | awk '{ m = "none"; for (i = 1; i <= NF; i++) if ($i ~ /^-mcpu=/) m = $i
             t++; if (m != "-mcpu=power9") b++ }
           END { print t + 0, b + 0 }')
  echo "python ${short}: compile lines: ${total}, not ending in -mcpu=power9: ${bad}"
  if [[ "$total" -eq 0 || "$bad" -ne 0 ]]; then
    printf 'manager was not built with -mcpu=power9; see %s\n' "$log" >&2
    exit 1
  fi

  unpacked="${work}/unpacked-${short}"
  mkdir -p "$unpacked"
  "$python" -m zipfile -e "${work}/manager-${short}"/adbc_driver_manager-*.whl "$unpacked"
  if [[ "$first" -eq 1 ]]; then
    # The pure-Python files are identical for every interpreter: stage them once.
    cp -R "${unpacked}/adbc_driver_manager" "${py_dir}/adbc_driver_manager"
    licdir="$(echo "${unpacked}"/adbc_driver_manager-*.dist-info)"
    cp "$(find "$licdir" -name 'LICENSE*' | head -1)" "${py_dir}/LICENSE-adbc-driver-manager.txt"
    cp "$(find "$licdir" -name 'NOTICE*' | head -1)" "${py_dir}/NOTICE-adbc-driver-manager.txt"
    first=0
  else
    cp "${unpacked}"/adbc_driver_manager/*.so "${py_dir}/adbc_driver_manager/"
  fi

  # ibm_db for this interpreter: build it from the source distribution.  The
  # first build lets ibm_db acquire the Db2 CLI Driver itself (honouring
  # IBM_DB_INSTALLER_URL); that CLI Driver is preserved in ${shared_clidriver}
  # and the remaining builds reuse it through IBM_DB_HOME.
  echo "=== ibm_db ${ibm_db_version} (source build) for python ${short}"
  ibm_log="${work}/ibm_db-build-${short}.log"
  ibm_wheel_dir="${work}/ibm_db-wheel-${short}"
  mkdir -p "$ibm_wheel_dir"
  # LDSHARED="gcc -shared" keeps the interpreter's own -Wl,--rpath (the
  # toolcache lib directory) out of the extension, as for the manager.
  if [[ -d "${shared_clidriver}/clidriver" ]]; then
    # Later builds: reuse the CLI Driver.  With IBM_DB_HOME set ibm_db does not
    # download or package a CLI Driver; it only compiles against this one.
    IBM_DB_HOME="${shared_clidriver}/clidriver" \
      CLIDRIVER_VERSION="$clidriver_version" \
      CFLAGS="-mcpu=power9" CXXFLAGS="-mcpu=power9" \
      LDSHARED="gcc -shared" PIP_ROOT_USER_ACTION=ignore \
      "$py" -m pip wheel -v --no-cache-dir --no-deps --no-binary ibm_db \
      "ibm_db==${ibm_db_version}" -w "$ibm_wheel_dir" > "$ibm_log" 2>&1 \
      || { tail -30 "$ibm_log" >&2; exit 1; }
  else
    # First Python build: IBM_DB_HOME must be unset so that ibm_db downloads
    # the CLI Driver and packages it as clidriver/ in the wheel.
    env -u IBM_DB_HOME -u IBM_DB_DIR -u IBM_DB_LIB \
      CLIDRIVER_VERSION="$clidriver_version" \
      CFLAGS="-mcpu=power9" CXXFLAGS="-mcpu=power9" \
      LDSHARED="gcc -shared" PIP_ROOT_USER_ACTION=ignore \
      "$py" -m pip wheel -v --no-cache-dir --no-deps --no-binary ibm_db \
      "ibm_db==${ibm_db_version}" -w "$ibm_wheel_dir" > "$ibm_log" 2>&1 \
      || { tail -30 "$ibm_log" >&2; exit 1; }
  fi

  # Unpack with unzip (keeps the executable bits that python -m zipfile drops).
  ibm="${work}/ibm_db-${short}"
  mkdir -p "$ibm"
  unzip -q "$ibm_wheel_dir"/ibm_db-*.whl -d "$ibm"
  stage="${py_dir}/_ibm_db_stage"
  mkdir -p "$stage"
  cp "$ibm"/ibm_db.cpython-*.so "$stage/"
  # Only the first build has a RUNPATH ($ORIGIN/clidriver/lib); a build with
  # IBM_DB_HOME set has none.  Give every staged extension the same one.
  patchelf --set-rpath '$ORIGIN/clidriver/lib' "$stage"/ibm_db.cpython-"${short/./}"-*.so
  if [[ ! -d "${shared_clidriver}/clidriver" ]]; then
    # First build: keep the CLI Driver that ibm_db acquired, and take the
    # files shared by every interpreter.
    if [[ ! -d "$ibm/clidriver" ]]; then
      printf 'ibm_db source build did not acquire a CLI Driver; see %s\n' "$ibm_log" >&2
      exit 1
    fi
    mkdir -p "$shared_clidriver"
    cp -R "$ibm/clidriver" "${shared_clidriver}/clidriver"
    cp "$ibm"/ibm_db_dbi.py "$ibm"/ibm_db_ctx.py "$stage/"
    cp -R "$ibm/certs" "$stage/"
    cp "$(find "$ibm"/ibm_db-*.dist-info -name 'LICENSE*' | head -1)" "${py_dir}/LICENSE-ibm_db.txt"
    ibm_ref="$ibm"
  else
    # The builds differ only in the extension module; verify that.
    for item in ibm_db_dbi.py ibm_db_ctx.py certs; do
      diff -rq "${ibm_ref}/${item}" "${ibm}/${item}" \
        || { printf 'ibm_db builds differ in %s\n' "$item" >&2; exit 1; }
    done
  fi
done
# Db2 CLI driver acquired by the first ibm_db source build.
echo "=== clidriver (acquired by the first ibm_db source build)"
cp -R "${shared_clidriver}/clidriver" "${py_dir}/_ibm_db_stage/clidriver"
level="$(strings -a "${py_dir}/_ibm_db_stage/clidriver/lib/libdb2.so.1" | grep -E '^12\.1\.[0-9]+\.0$' | head -1 || true)"
if [[ -z "$level" ]]; then
  printf 'staged libdb2.so.1 is not a 12.1.x level\n' >&2
  exit 1
fi
echo "staged libdb2.so.1 level: ${level}"
# Build-time sources are not needed at run time.
find "${py_dir}/adbc_driver_manager" \( -name '*.cc' -o -name '*.pyx' -o -name '*.pxd' \
  -o -name '*.h' -o -name '*.hpp' -o -name __pycache__ \) -prune -exec rm -rf {} +
rm -rf "${py_dir}/adbc_driver_manager/arrow-adbc" "${py_dir}/adbc_driver_manager/toml++"
cp "$driver" "${py_dir}/adbc_driver_ibm_db2/libadbc_driver_db2.so"
echo "=== staged extension modules:"
ls "${py_dir}/adbc_driver_manager"/*.so "${py_dir}/_ibm_db_stage"/*.so

# 3. Build and repair the wheel.  libdb2 comes from the bundled ibm_db (it is
#    in the wheel already), so auditwheel must not graft another copy.
"$python" -m build --wheel --outdir "$raw" "$py_dir"
auditwheel repair "$raw"/*.whl --plat "$plat" --exclude "libdb2*" --exclude "libDB2xml4c*" -w "$out"

# 4. Checks.
check="${work}/check"
mkdir -p "$check"
"$python" -m zipfile -e "$out"/*.whl "$check"
fail=0
echo "=== wheel"
ls -l "$out"
echo "=== RPATH/RUNPATH (must be empty or \$ORIGIN)"
for f in "$check"/adbc_driver_manager/*.so "$check"/adbc_driver_ibm_db2/*.so; do
  rp="$(readelf -d "$f" | grep -iE 'rpath|runpath' || true)"
  printf '%s: %s\n' "$(basename "$f")" "${rp:-none}"
  if [[ "$f" == */adbc_driver_manager/* && -n "$rp" && "$rp" != *'$ORIGIN'* ]]; then
    fail=1
  fi
done
echo "=== libstdc++/libgcc_s resolved for _lib"
ldd "$check"/adbc_driver_manager/_lib*.so | grep -E 'stdc|gcc_s' || true
echo "=== POWER10-only instruction scan (heuristic, 0 expected)"
for f in "$check"/adbc_driver_manager/*.so "$check"/adbc_driver_ibm_db2/*.so; do
  n="$(objdump -d "$f" | grep -cE '\b(pld|plwa|plbz|plhz|plfd|pstd|pstw|paddi|lxvp|stxvp|xxsetaccz|xxmtacc|xxmfacc)\b' || true)"
  printf '%s: %s\n' "$(basename "$f")" "$n"
  [[ "$n" -eq 0 ]] || fail=1
done
if [[ "$fail" -ne 0 ]]; then
  printf 'checks failed, see above\n' >&2
  exit 1
fi
echo "=== OK"
