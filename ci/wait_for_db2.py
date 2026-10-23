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

"""Wait for a host TCP query through the built driver to succeed."""

import argparse
import pathlib
import subprocess
import sys
import time


def wait_for_db2(timeout: float) -> bool:
    deadline = time.monotonic() + timeout
    probe = pathlib.Path(__file__).with_name("test_dbapi.py")
    last_error = "No probe completed."
    print("Waiting for Db2 to accept queries through the built driver...", flush=True)
    while (remaining := deadline - time.monotonic()) > 0:
        try:
            result = subprocess.run(
                [sys.executable, str(probe)],
                capture_output=True,
                text=True,
                timeout=min(10, remaining),
                check=False,
            )
            if result.returncode == 0:
                print("Db2 is ready.", flush=True)
                return True
            last_error = result.stdout + result.stderr
        except subprocess.TimeoutExpired:
            last_error = "The Db2 query probe timed out."
        time.sleep(min(5, max(0, deadline - time.monotonic())))
    print(
        f"Db2 did not become ready within {timeout:g} seconds.\n{last_error}",
        file=sys.stderr,
    )
    return False


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--timeout", type=float, default=300)
    args = parser.parse_args()
    if not 0 < args.timeout < float("inf"):
        parser.error("--timeout must be a positive finite number")
    sys.exit(0 if wait_for_db2(args.timeout) else 1)
