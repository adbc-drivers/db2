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

# Print IBM Db2 CLI environment variables for GitHub Actions ($GITHUB_ENV).
# The ibm_db wheel bundles clidriver plus ibm_db.libs (libxml2, liblzma, ...);
# both must be on the linker and runtime library path.

set -euo pipefail

# Resolve the correct python3: prefer the conda env's interpreter (set by
# both "conda activate" and "conda run") over whatever "python3" resolves to
# on PATH (which may be the system Python and lack ibm_db).
_PYTHON3="${CONDA_PREFIX:+${CONDA_PREFIX}/bin/python3}"
if [ -z "${_PYTHON3}" ] || [ ! -x "${_PYTHON3}" ]; then
  _PYTHON3="python3"
fi

eval "$("${_PYTHON3}" <<'PY'
import importlib
import pathlib
import site

ibm = pathlib.Path(importlib.import_module("ibm_db").__file__).resolve().parent
clidriver = None
candidates = [ibm / "clidriver", ibm.parent / "clidriver"]
try:
    for sp_str in site.getsitepackages():
        candidates.append(pathlib.Path(sp_str) / "clidriver")
except Exception:
    pass

for c in candidates:
    if c.is_dir() and ((c / "include" / "sqlcli1.h").is_file() or (c / "lib").is_dir()):
        clidriver = c
        break

if clidriver is None:
    clidriver = ibm.parent / "clidriver" if (ibm.parent / "clidriver").is_dir() else ibm / "clidriver"

libs = ibm.parent / "ibm_db.libs" if (ibm.parent / "ibm_db.libs").is_dir() else clidriver / "lib"
print(f"IBM_DB_HOME={clidriver.as_posix()}")
print(f"IBM_DB_LIBS={libs.as_posix()}")
PY
)"

echo "export IBM_DB_HOME=\"${IBM_DB_HOME}\""
echo "export IBM_DB_LIBS=\"${IBM_DB_LIBS}\""

_lib_path="${IBM_DB_HOME}/lib:${IBM_DB_LIBS}"
if [ "$(uname -s)" = "Darwin" ]; then
  echo "export DYLD_LIBRARY_PATH=\"${_lib_path}:${DYLD_LIBRARY_PATH:-}\""
  echo "export LDFLAGS=\"-Wl,-rpath,${IBM_DB_HOME}/lib -Wl,-rpath,${IBM_DB_LIBS} -L${IBM_DB_HOME}/lib -L${IBM_DB_LIBS} ${LDFLAGS:-}\""
elif [[ "$(uname -s)" == MINGW* || "$(uname -s)" == MSYS* || "$(uname -s)" == CYGWIN* ]]; then
  echo "export PATH=\"${IBM_DB_HOME}/bin:${IBM_DB_HOME}/lib:${PATH:-}\""
else
  echo "export LD_LIBRARY_PATH=\"${_lib_path}:${LD_LIBRARY_PATH:-}\""
  echo "export LDFLAGS=\"-Wl,-rpath-link,${IBM_DB_HOME}/lib -Wl,-rpath-link,${IBM_DB_LIBS} ${LDFLAGS:-}\""
fi
