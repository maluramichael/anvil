#!/bin/sh
# Lobby-Kern unter Linux (Alpine, musl): Tests gegen das Spielzeug-Protokoll, danach das statische Server-Programm im
# Image anvil-lobby-base:1 (Benutzer 65534, ohne Shell), -health über UDP und GET /health, /metrics, /hosts.
# Aufruf: sh common/tests/lobby_linux.sh   (braucht Docker; legt nur Container und Image re-lobby-check an)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
common=$(dirname "$here")
out=$(mktemp -d "$HOME/.re-lobby-check.XXXXXX")  # unter $HOME: Colima und Docker Desktop teilen nur dort
trap 'docker rm -f re-lobby-check >/dev/null 2>&1 || true; docker image rm re-lobby-check >/dev/null 2>&1 || true; rm -rf "$out"' EXIT

# 1. Bauen und Tests in Alpine (statisch). Mit -static läuft der Test auf musl, wie der Server später.
docker run --rm -v "$common:/src:ro" -v "$out:/out" alpine:3.21 sh -c '
  set -e
  apk add --no-cache g++ >/dev/null
  cd /src
  flags="-std=c++17 -Wall -Wextra -Werror -Os -ffunction-sections -fdata-sections -Iinclude -Itests"
  g++ $flags tests/test_lobby.cpp tests/lobby_posix_main.cpp src/lobby_server.cpp -static -Wl,--gc-sections -o /out/lobby_test
  g++ $flags tests/toy_lobby_server.cpp src/lobby_server.cpp -static -Wl,--gc-sections -s -o /out/toy-lobby
  /out/lobby_test
'

# 2. Das Programm im Base-Image: genau eine Datei.
printf 'ARG BASE=anvil-lobby-base:1\nFROM ${BASE}\nCOPY toy-lobby /toy-lobby\nENTRYPOINT ["/toy-lobby"]\n' > "$out/Dockerfile"
docker image inspect anvil-lobby-base:1 >/dev/null 2>&1 || docker build -q -t anvil-lobby-base:1 "$common/../../base" >/dev/null
docker build -q -t re-lobby-check "$out" >/dev/null
docker run -d --name re-lobby-check --read-only --cap-drop ALL -p 127.0.0.1:47931:8080 \
  -e TOY_LOBBY_HTTP=8080 -e TOY_LOBBY_STATUS=1 re-lobby-check >/dev/null
sleep 1
docker exec re-lobby-check /toy-lobby -health && echo "-health: Exit 0"
for page in health metrics hosts; do
  echo "--- /$page"
  docker run --rm --network container:re-lobby-check alpine:3.21 wget -qO- "http://127.0.0.1:8080/$page"
done
docker logs re-lobby-check 2>&1 | tail -3
docker image ls re-lobby-check --format "Image re-lobby-check: {{.Size}}"
