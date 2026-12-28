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
  printf 'usage: %s <linux|macos|windows> <amd64|arm64|ppc64le>\n' "$0" >&2
  exit 2
fi

platform="$1"
arch="$2"
case "${platform}/${arch}" in
  linux/amd64) archive=linuxx64_odbc_cli.tar.gz; library=lib/libdb2.so ;;
  linux/ppc64le) archive=ppc64le_odbc_cli.tar.gz; library=lib/libdb2.so ;;
  macos/arm64) archive=macarm64_odbc_cli.tar.gz; library=lib/libdb2.dylib ;;
  windows/amd64) archive=ntx64_odbc_cli.zip; library=lib/db2cli64.lib ;;
  *) printf 'unsupported clidriver target: %s/%s\n' "$platform" "$arch" >&2; exit 2 ;;
esac

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
version="${CLIDRIVER_VERSION:-v12.1.0}"
if [[ ! "$version" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
  printf 'invalid CLIDRIVER_VERSION: %s\n' "$version" >&2
  exit 2
fi

if [[ -n "${IBM_DB_HOME:-}" ]]; then
  cli_home="$IBM_DB_HOME"
  if command -v cygpath >/dev/null 2>&1; then
    cli_home="$(cygpath -u "$cli_home")"
  fi
else
  cache_dir="${repo_root}/build/clidriver/${version}/${platform}-${arch}"
  cli_home="${cache_dir}/clidriver"
  if [[ ! -f "${cli_home}/include/sqlcli1.h" || ! -f "${cli_home}/${library}" ]]; then
    mkdir -p "$cache_dir"
    if [[ ! -f "${cache_dir}/${archive}" ]]; then
      curl --fail --silent --show-error --location --retry 3 \
        "https://public.dhe.ibm.com/ibmdl/export/pub/software/data/db2/drivers/odbc_cli/${version}/${archive}" \
        --output "${cache_dir}/${archive}.part" >&2
      mv "${cache_dir}/${archive}.part" "${cache_dir}/${archive}"
    fi
    if [[ "$platform" == windows ]]; then
      if command -v unzip >/dev/null 2>&1; then
        unzip -oq "${cache_dir}/${archive}" -d "$cache_dir" >&2
      else
        # Newer Windows runner images no longer provide unzip in Git Bash.
        # Python is always available there and reads zip files.
        zip_path="${cache_dir}/${archive}"
        out_path="$cache_dir"
        if command -v cygpath >/dev/null 2>&1; then
          zip_path="$(cygpath -w "$zip_path")"
          out_path="$(cygpath -w "$out_path")"
        fi
        python -m zipfile -e "$zip_path" "$out_path" >&2
      fi
    else
      tar -xzf "${cache_dir}/${archive}" -C "$cache_dir" >&2
    fi
  fi
fi

if [[ ! -f "${cli_home}/include/sqlcli1.h" || ! -f "${cli_home}/${library}" ]]; then
  printf 'incomplete clidriver installation: %s (need include/sqlcli1.h and %s)\n' "$cli_home" "$library" >&2
  exit 1
fi
printf '%s\n' "$(cd "$cli_home" && pwd)"
