#!/bin/sh
# Lobby core on Linux (Alpine, musl): the test cases against the toy protocol, then the static server program in a
# FROM-scratch image (user 65534, no shell, read-only, no capabilities): -health over UDP, GET /health, /metrics, /hosts.
# Usage: sh tests/lobby_linux.sh   (needs Docker; creates only the container and image "anvil-lobby-check")
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out=$(mktemp -d "$HOME/.anvil-lobby-check.XXXXXX")  # under $HOME: Colima and Docker Desktop share only that
trap 'docker rm -f anvil-lobby-check >/dev/null 2>&1 || true; docker image rm anvil-lobby-check >/dev/null 2>&1 || true; rm -rf "$out"' EXIT

# 1. Build static in Alpine and run the tests there (musl, like the real server).
docker run --rm -v "$root:/src:ro" -v "$out:/out" alpine:3.21 sh -c '
  set -e
  apk add --no-cache g++ >/dev/null
  cd /src
  flags="-std=c++17 -Wall -Wextra -Werror -Os -ffunction-sections -fdata-sections -Iinclude -Itests"
  frame="-DRE_TEST_NAME=\"ANVIL\" -DRE_TEST_DATA_FILE=\"x\""
  g++ $flags $frame tests/test_lobby.cpp tests/test_lobby_protocol.cpp src/test_main_posix.cpp src/lobby_server.cpp -static -pthread -Wl,--gc-sections -o /out/lobby_test
  g++ $flags tests/toy_lobby_server.cpp src/lobby_server.cpp -static -Wl,--gc-sections -s -o /out/toy-lobby
  cd /out && ./lobby_test
'

# 2. The program in a scratch image: exactly one file.
printf 'FROM scratch\nUSER 65534:65534\nCOPY toy-lobby /toy-lobby\nENTRYPOINT ["/toy-lobby"]\n' > "$out/Dockerfile"
docker build -q -t anvil-lobby-check "$out" >/dev/null
docker run -d --name anvil-lobby-check --read-only --cap-drop ALL -e TOY_LOBBY_HTTP=8080 -e TOY_LOBBY_STATUS=1 \
  anvil-lobby-check >/dev/null
sleep 1
docker exec anvil-lobby-check /toy-lobby -health && echo "-health: exit 0"
for page in health metrics hosts; do
  echo "--- /$page"
  docker run --rm --network container:anvil-lobby-check alpine:3.21 wget -qO- "http://127.0.0.1:8080/$page"
done
docker logs anvil-lobby-check 2>&1 | tail -3
docker image ls anvil-lobby-check --format "image anvil-lobby-check: {{.Size}}"
