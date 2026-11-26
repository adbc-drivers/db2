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

# Publish Db2 SSL port 50001 from a container to localhost:50001.
#
# Db2 listens on 50001 inside the container; this script either starts a
# lightweight TCP forwarder or reminds you to map the port directly.
#
# Usage:
#   bash ci/scripts/start-db2-ssl-proxy.sh [container_name]

set -euo pipefail

CONTAINER="${1:-db2server}"
PROXY_NAME="${DB2_SSL_PROXY_NAME:-db2-ssl-proxy}"
PROXY_IMAGE="${DB2_SSL_PROXY_IMAGE:-alpine/socat}"
HOST_PORT="${DB2_SSL_HOST_PORT:-50001}"
CONTAINER_PORT="${DB2_SSL_CONTAINER_PORT:-50001}"

if ! docker inspect "$CONTAINER" >/dev/null 2>&1; then
  echo "Container '$CONTAINER' not found." >&2
  exit 1
fi

DB2_IP="$(docker inspect "$CONTAINER" -f '{{range .NetworkSettings.Networks}}{{.IPAddress}}{{end}}')"
if [[ -z "$DB2_IP" ]]; then
  echo "Could not resolve IP for ${CONTAINER}." >&2
  exit 1
fi

docker rm -f "$PROXY_NAME" >/dev/null 2>&1 || true

echo "Starting ${PROXY_NAME}: localhost:${HOST_PORT} -> ${CONTAINER}:${CONTAINER_PORT} (${DB2_IP})"
docker run -d \
  --name "$PROXY_NAME" \
  --platform linux/amd64 \
  -p "127.0.0.1:${HOST_PORT}:${HOST_PORT}" \
  "$PROXY_IMAGE" \
  "TCP-LISTEN:${HOST_PORT},fork,reuseaddr" "TCP:${DB2_IP}:${CONTAINER_PORT}"

sleep 1
if docker ps --filter "name=${PROXY_NAME}" --filter status=running --format '{{.Names}}' | grep -qx "$PROXY_NAME"; then
  echo "${PROXY_NAME} is running on port ${HOST_PORT}."
else
  echo "${PROXY_NAME} failed to start:" >&2
  docker logs "$PROXY_NAME" >&2 || true
  exit 1
fi
