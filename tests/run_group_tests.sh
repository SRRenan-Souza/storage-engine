#!/usr/bin/env bash
# Executa o conjunto de testes criado pelo grupo.
#
# Uso:
#   bash tests/run_group_tests.sh
#   KEEP_TMP=1 bash tests/run_group_tests.sh   # mantém os diretórios temporários
#
# Cada teste independente usa um --data-dir novo. Os testes de persistência
# (02 e 03) usam o MESMO --data-dir para validar a reinicialização.

set -u

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
TESTS="$ROOT/tests/grupo"
CHECK="$ROOT/tests/check_results.py"
RUN="$ROOT/run.sh"

if [[ ! -f "$RUN" ]]; then
    echo "ERRO: run.sh não encontrado em $ROOT" >&2
    exit 2
fi

if [[ ! -f "$CHECK" ]]; then
    echo "ERRO: check_results.py não encontrado em $ROOT/tests" >&2
    exit 2
fi

TMP="$(mktemp -d "${TMPDIR:-/tmp}/storage-engine-grupo.XXXXXX")"
if [[ "${KEEP_TMP:-0}" != "1" ]]; then
    trap 'rm -rf "$TMP"' EXIT
fi

pass=0
fail=0
failed_names=()

run_case() {
    local name="$1" data_dir="$2" input="$3" expected="$4" output="$5"

    echo "== $name =="
    if ! bash "$RUN" --data-dir "$data_dir" --input "$input" --output "$output"; then
        echo "FALHOU: engine retornou código diferente de zero ($name)" >&2
        fail=$((fail + 1))
        failed_names+=("$name")
        return 1
    fi

    if python3 "$CHECK" "$expected" "$output"; then
        pass=$((pass + 1))
        return 0
    else
        fail=$((fail + 1))
        failed_names+=("$name")
        return 1
    fi
}

# 01 - Sobrescrita com tamanhos diferentes + delete/reinserção
run_case "01_sobrescrita" \
    "$TMP/01-data" \
    "$TESTS/01_sobrescrita.jsonl" \
    "$TESTS/01_sobrescrita.expected.jsonl" \
    "$TMP/01.out.jsonl"

# 02/03 - Persistência entre execuções (mesmo data-dir)
PERSIST_DATA="$TMP/persistencia-data"
run_case "02_persistencia_setup" \
    "$PERSIST_DATA" \
    "$TESTS/02_persistencia_setup.jsonl" \
    "$TESTS/02_persistencia_setup.expected.jsonl" \
    "$TMP/02.out.jsonl"

run_case "03_persistencia_restart" \
    "$PERSIST_DATA" \
    "$TESTS/03_persistencia_restart.jsonl" \
    "$TESTS/03_persistencia_restart.expected.jsonl" \
    "$TMP/03.out.jsonl"

# 04 - Muitas chaves (força split de página)
run_case "04_split" \
    "$TMP/04-data" \
    "$TESTS/04_split.jsonl" \
    "$TESTS/04_split.expected.jsonl" \
    "$TMP/04.out.jsonl"

# 05 - Sequência mista
run_case "05_misto" \
    "$TMP/05-data" \
    "$TESTS/05_misto.jsonl" \
    "$TESTS/05_misto.expected.jsonl" \
    "$TMP/05.out.jsonl"

# 06 - Chaves espalhadas por dicionários diferentes (bloco 0)
run_case "06_spaced" \
    "$TMP/06-data" \
    "$TESTS/06_spaced.jsonl" \
    "$TESTS/06_spaced.expected.jsonl" \
    "$TMP/06.out.jsonl"

echo
echo "Resumo: $pass passaram, $fail falharam."
if (( fail > 0 )); then
    printf 'Testes com falha: %s\n' "${failed_names[*]}" >&2
    exit 1
fi

exit 0
