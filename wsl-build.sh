#!/bin/sh
# Build in WSL (Ubuntu with clang, the PS5 payload SDK in /opt/ps5-payload-sdk):
#   wsl -d Ubuntu-24.04 -- sh wsl-build.sh [test|probe|clean ...]
cd "$(dirname "$0")" || exit 1
export PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
export FRUITBASKET="${FRUITBASKET:-$(cd .. && pwd)/fruitbasket-v0.3.4-official}"
for t in "${@:-test}"; do make "$t" || exit 1; done
