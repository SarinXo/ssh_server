#!/bin/bash
set -euo pipefail

echo "Building libs by conan..."

cd "$(dirname "${BASH_SOURCE[0]}")"

BUILD_TYPE="${1:-Debug}"
BUILD_TYPE="${BUILD_TYPE^}"

echo "[conan_setup.sh] Setting up Conan for CLion (build_type=${BUILD_TYPE})..."

# Генерируем профиль если нужно
if ! conan profile show default >/dev/null 2>&1; then
    echo "[conan_setup.sh] Creating default Conan profile..."
    conan profile detect --force
fi

conan install . \
    --build=missing \
    --settings=build_type="${BUILD_TYPE}" \
    -nr

echo "[conan_setup.sh] Libs were loaded successfully!"