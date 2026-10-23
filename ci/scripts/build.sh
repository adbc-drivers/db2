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
mode="$1"
platform="$2"
arch="$3"
case "$mode" in
  test) config=Debug; tests=ON ;;
  release) config=Release; tests=OFF ;;
  *) printf 'unsupported build mode: %s\n' "$mode" >&2; exit 2 ;;
esac
case "$platform" in
  linux) extension=so ;;
  macos) extension=dylib ;;
  windows) extension=dll ;;
  *) printf 'unsupported platform: %s\n' "$platform" >&2; exit 2 ;;
esac

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cli_home="$("${repo_root}/ci/scripts/acquire-clidriver.sh" "$platform" "$arch")"
export IBM_DB_HOME="$cli_home"
cli_env="$("${repo_root}/ci/scripts/ibm-db-env.sh")"
eval "$cli_env"
build_dir="${repo_root}/build/ci-${mode}-${platform}-${arch}"
# The manylinux mount has a different source path and toolchain than the host.
if [[ -f /only-export-adbc.ld ]]; then
  build_dir+="-manylinux"
fi

cmake=(cmake)
if ! command -v cmake >/dev/null 2>&1; then
  cmake=(pixi exec -s 'cmake>=4.2,<5' -s ninja cmake)
fi
extra_args=()
if [[ "$tests" == ON ]]; then
  extra_args+=(-DADBC_TEST_LINKAGE=static)
fi
if [[ "$platform" == windows ]]; then
  vcpkg_root="${VCPKG_ROOT:-${VCPKG_INSTALLATION_ROOT:-}}"
  if [[ -z "$vcpkg_root" ]]; then
    printf 'set VCPKG_ROOT to a vcpkg installation for Windows libiconv\n' >&2
    exit 1
  fi
  vcpkg_root="$(cygpath -u "$vcpkg_root")"
  "$vcpkg_root/vcpkg.exe" install libiconv:x64-windows-static-md
  extra_args+=("-DCMAKE_TOOLCHAIN_FILE=${vcpkg_root}/scripts/buildsystems/vcpkg.cmake"
    -DVCPKG_TARGET_TRIPLET=x64-windows-static-md -A x64)
else
  extra_args+=(-G Ninja)
  if [[ "$platform" == macos ]]; then
    extra_args+=("-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-exported_symbol,_Adbc*")
  fi
fi

"${cmake[@]}" -S "$repo_root" -B "$build_dir" \
  -DCMAKE_BUILD_TYPE="$config" \
  -DADBC_BUILD_SHARED=ON -DADBC_BUILD_STATIC="$tests" \
  -DADBC_BUILD_TESTS="$tests" -DADBC_BUILD_BENCHMARKS=OFF \
  -DADBC_DEFINE_COMMON_ENTRYPOINTS=ON \
  "${extra_args[@]}"
"${cmake[@]}" --build "$build_dir" --config "$config" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"

library="${build_dir}/c/driver/db2/libadbc_driver_db2.${extension}"
if [[ "$platform" == windows ]]; then
  library="${build_dir}/c/driver/db2/${config}/adbc_driver_db2.dll"
fi
cp "$library" "${repo_root}/build/libadbc_driver_db2.${extension}"
chmod 755 "${repo_root}/build/libadbc_driver_db2.${extension}"
