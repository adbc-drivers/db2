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

# Configure Db2 SSL (port 50001) inside a running container and export the
# server certificate for client connections.
#
# Usage:
#   Set DB2_SSL_KEYDB_PW to the password for the new or existing keystore.
#   bash ci/scripts/setup-db2-ssl.sh [container_name]
#
# Then publish the SSL port to the host:
#   bash ci/scripts/start-db2-ssl-proxy.sh [container_name]

set -euo pipefail

CONTAINER="${1:-db2server}"
KEYDB_PW="${DB2_SSL_KEYDB_PW:?Set DB2_SSL_KEYDB_PW for this test keystore}"
CERT_LABEL="${DB2_SSL_CERT_LABEL:-db2ssl}"
HOST_CERT="${DB2_SSL_HOST_CERT:-$HOME/ssl/db2server.arm}"

if ! docker inspect "$CONTAINER" >/dev/null 2>&1; then
  echo "Container '$CONTAINER' not found." >&2
  exit 1
fi

if [ "$(docker inspect -f '{{.State.Running}}' "$CONTAINER")" != "true" ]; then
  echo "Container '$CONTAINER' is not running." >&2
  exit 1
fi

echo "Configuring Db2 SSL inside ${CONTAINER}..."

# Discover GSKit as root. Login-shell PATH / globs under docker exec -u are
# unreliable across Db2 community image versions (V11.5 vs V12.1 layouts).
GSKIT="$(
  docker exec "$CONTAINER" sh -c '
    for c in \
      /database/config/db2inst1/sqllib/gskit/bin/gsk8capicmd_64 \
      /home/db2inst1/sqllib/gskit/bin/gsk8capicmd_64; do
      if [ -x "$c" ]; then printf "%s\n" "$c"; exit 0; fi
    done
    find /opt/ibm/db2 /database/config /home -name gsk8capicmd_64 \
      \( -type f -o -type l \) 2>/dev/null | head -n 1
  '
)"
GSKIT="$(printf '%s' "$GSKIT" | tr -d '\r' | head -n 1)"

if [ -z "$GSKIT" ]; then
  echo "gsk8capicmd_64 not found inside ${CONTAINER}" >&2
  docker exec "$CONTAINER" sh -c '
    echo "--- diagnostics ---"
    id
    ls -la /opt/ibm/db2 2>&1 || true
    ls -la /opt/ibm/db2/*/gskit/bin 2>&1 || true
    ls -la /database/config/db2inst1/sqllib/gskit/bin 2>&1 || true
    find /opt/ibm /database /home -name "gsk*capicmd*" 2>/dev/null | head -50 || true
  ' >&2 || true
  exit 127
fi

echo "Using GSKit: ${GSKIT}"

GSKIT_LIB="$(
  docker exec -e GSKIT="$GSKIT" "$CONTAINER" sh -c '
    for lib in \
      /database/config/db2inst1/sqllib/lib64/gskit \
      /database/config/db2inst1/sqllib/lib64/gskit_db2 \
      /opt/ibm/db2/*/lib64/gskit \
      /opt/ibm/db2/*/lib64/gskit_db2; do
      if [ -d "$lib" ]; then printf "%s\n" "$lib"; exit 0; fi
    done
    gskit_root="$(dirname "$(dirname "$GSKIT")")"
    for lib in "$gskit_root/lib64" "$gskit_root/lib64/gskit" "$gskit_root/lib64/gskit_db2"; do
      if [ -d "$lib" ]; then printf "%s\n" "$lib"; exit 0; fi
    done
  '
)"
GSKIT_LIB="$(printf '%s' "$GSKIT_LIB" | tr -d '\r' | head -n 1)"
echo "Using GSKit libs: ${GSKIT_LIB:-<none>}"

# Run as db2inst1 with a login shell so db2profile is loaded. Pass GSKit paths
# via -e (preserved by bash -lc; unlike su -, which resets the environment).
docker exec -u db2inst1 \
  -e KEYDB_PW="$KEYDB_PW" \
  -e CERT_LABEL="$CERT_LABEL" \
  -e GSKIT="$GSKIT" \
  -e GSKIT_LIB="$GSKIT_LIB" \
  "$CONTAINER" bash -lc '
set -euo pipefail

if [ ! -x "${GSKIT}" ]; then
  echo "GSKIT is not executable: ${GSKIT}" >&2
  exit 127
fi

if [ -n "${GSKIT_LIB:-}" ]; then
  export LD_LIBRARY_PATH="${GSKIT_LIB}:${LD_LIBRARY_PATH:-}"
fi

mkdir -p "$HOME/ssl"
cd "$HOME/ssl"

if [ ! -f server.kdb ]; then
  echo "Creating SSL keystore..."
  "$GSKIT" -keydb -create -db server.kdb -pw "${KEYDB_PW}" -type cms -stash
  "$GSKIT" -cert -create -db server.kdb -pw "${KEYDB_PW}" -label "${CERT_LABEL}" \
    -dn "CN=localhost,O=IBM,C=IN" -size 2048 -sigalg SHA256_WITH_RSA -default_cert yes
fi

rm -f db2server.arm
"$GSKIT" -cert -extract -db server.kdb -pw "${KEYDB_PW}" \
  -label "${CERT_LABEL}" -target db2server.arm -format ascii

db2 update dbm cfg using SSL_SVR_KEYDB "$HOME/ssl/server.kdb"
db2 update dbm cfg using SSL_SVR_STASH "$HOME/ssl/server.sth"
db2 update dbm cfg using SSL_SVR_LABEL "${CERT_LABEL}"
db2 update dbm cfg using SSL_SVCENAME 50001
db2set DB2COMM=TCPIP,SSL
db2stop force || true
db2start

for attempt in $(seq 1 36); do
  if db2 connect to testdb >/dev/null 2>&1; then
    db2 terminate >/dev/null 2>&1 || true
    echo "Db2 ready after SSL restart"
    exit 0
  fi
  echo "Waiting for Db2 after SSL restart (${attempt}/36)..."
  sleep 5
done
echo "Db2 did not become ready after SSL restart" >&2
db2 connect to testdb >&2 || true
exit 1
'

mkdir -p "$(dirname "$HOST_CERT")"
docker cp "${CONTAINER}:/database/config/db2inst1/ssl/db2server.arm" "$HOST_CERT"
echo "Exported client certificate -> ${HOST_CERT}"
echo "Db2 SSL enabled on port 50001 inside ${CONTAINER}."
echo "Run: bash ci/scripts/start-db2-ssl-proxy.sh ${CONTAINER}"
