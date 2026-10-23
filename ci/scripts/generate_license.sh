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
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cat "${repo_root}/license.tpl" "${repo_root}/LICENSE.txt" "${repo_root}/NOTICE.txt"
printf '\nBundled fmt library:\n\n'
cat "${repo_root}/c/vendor/fmt/LICENSE"
printf '\nBundled simdutf library:\n\n'
cat "${repo_root}/c/vendor/simdutf/LICENSE-APACHE" "${repo_root}/c/vendor/simdutf/LICENSE-MIT"
