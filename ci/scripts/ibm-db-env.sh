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

# Print shell-quoted exports for standalone clidriver or an ibm_db wheel.
set -euo pipefail

if [[ -z "${IBM_DB_HOME:-}" ]]; then
  python_executable="${CONDA_PREFIX:+${CONDA_PREFIX}/bin/python}"
  if [[ -z "$python_executable" || ! -x "$python_executable" ]]; then
    python_executable=python3
  fi
  discovered="$("$python_executable" - <<'PYTHON'
import importlib.util
import pathlib
import shlex
import site

spec = importlib.util.find_spec("ibm_db")
candidates = []
if spec is not None and spec.origin:
    package_dir = pathlib.Path(spec.origin).resolve().parent
    candidates.extend([package_dir / "clidriver", package_dir.parent / "clidriver"])
candidates.extend(pathlib.Path(directory) / "clidriver" for directory in site.getsitepackages())
for candidate in candidates:
    if (candidate / "include" / "sqlcli1.h").is_file():
        extras = candidate.parent / "ibm_db.libs"
        print("IBM_DB_HOME=" + shlex.quote(candidate.as_posix()))
        print("IBM_DB_LIBS=" + shlex.quote((extras if extras.is_dir() else candidate / "lib").as_posix()))
        break
else:
    raise SystemExit("Set IBM_DB_HOME or acquire clidriver with ci/scripts/acquire-clidriver.sh")
PYTHON
)"
  eval "$discovered"
fi

if command -v cygpath >/dev/null 2>&1; then
  IBM_DB_HOME="$(cygpath -u "$IBM_DB_HOME")"
fi
if [[ -z "${IBM_DB_LIBS:-}" && -d "${IBM_DB_HOME}/../ibm_db.libs" ]]; then
  IBM_DB_LIBS="$(cd "${IBM_DB_HOME}/../ibm_db.libs" && pwd)"
fi
IBM_DB_LIBS="${IBM_DB_LIBS:-${IBM_DB_HOME}/lib}"
if [[ ! -f "${IBM_DB_HOME}/include/sqlcli1.h" ]]; then
  printf 'missing clidriver headers in %s\n' "$IBM_DB_HOME" >&2
  exit 1
fi
printf 'export IBM_DB_HOME=%q\n' "$IBM_DB_HOME"
printf 'export IBM_DB_LIBS=%q\n' "$IBM_DB_LIBS"
library_path="${IBM_DB_HOME}/lib:${IBM_DB_LIBS}"
case "$(uname -s)" in
  Darwin)
    printf 'export DYLD_LIBRARY_PATH=%q\n' "${library_path}${DYLD_LIBRARY_PATH:+:${DYLD_LIBRARY_PATH}}"
    ;;
  MINGW*|MSYS*|CYGWIN*)
    printf 'export PATH=%q\n' "${IBM_DB_HOME}/bin:${IBM_DB_HOME}/lib:${PATH}"
    # CMake and native Windows executables need a native path.
    printf 'export IBM_DB_HOME=%q\n' "$(cygpath -m "$IBM_DB_HOME")"
    printf 'export IBM_DB_LIBS=%q\n' "$(cygpath -m "$IBM_DB_LIBS")"
    ;;
  *)
    printf 'export LD_LIBRARY_PATH=%q\n' "${library_path}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
    ;;
esac
