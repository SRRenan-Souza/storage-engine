#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BIN_DIR="$SCRIPT_DIR/bin"
TARGET="$BIN_DIR/storage-engine"

CXX="${CXX:-g++}"
CXXFLAGS=(-std=c++23 -Wall -Wextra -Wpedantic -O2)

# Localiza o diretório de dados.
DATA_DIR=""

for ((i = 1; i < $#; i++)); do
    if [[ "${!i}" == "--data-dir" ]]; then
        next=$((i + 1))
        DATA_DIR="${!next}"
        break
    fi
done

if [[ -z "$DATA_DIR" ]]; then
    echo "Erro: informe --data-dir." >&2
    exit 1
fi

mkdir -p -- "$DATA_DIR"

# Compilação.
mapfile -d '' SOURCES < <(
    find "$SCRIPT_DIR/src" -type f -name '*.cpp' -print0 | sort -z
)

if ((${#SOURCES[@]} == 0)); then
    echo "Erro: nenhum arquivo .cpp encontrado em src/." >&2
    exit 1
fi

mkdir -p "$BIN_DIR"

"$CXX" "${CXXFLAGS[@]}" \
    -I"$SCRIPT_DIR/include" \
    "${SOURCES[@]}" \
    -o "$TARGET"

# Execução.
exec "$TARGET" "$@"