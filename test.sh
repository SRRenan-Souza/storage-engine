#!/usr/bin/env bash
# Executa todos os testes do projeto com saída resumida.
#
# Uso:
#   ./test.sh                 # roda tudo
#   ./test.sh --keep          # mantém os arquivos temporários
#   ./test.sh --strict        # avisos também fazem o script falhar
#   ./test.sh --list          # lista os casos
#   ./test.sh public          # roda apenas a persistência pública
#   ./test.sh grupo           # roda apenas os testes do grupo
#   ./test.sh data            # roda apenas os workloads versionados
#
# O script usa o run.sh e o tests/check_results.py já existentes.

set -u

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
RUN="$ROOT/run.sh"
CHECK="$ROOT/tests/check_results.py"
GROUP="$ROOT/tests/grupo"

if [[ ! -f "$RUN" || ! -f "$CHECK" ]]; then
    echo "ERRO: run.sh ou tests/check_results.py não encontrado." >&2
    exit 2
fi

KEEP=0
STRICT=0
FILTER=""

for arg in "$@"; do
    case "$arg" in
        --keep|-k)   KEEP=1 ;;
        --strict)    STRICT=1 ;;
        --list)      LIST=1 ;;
        -h|--help)
            sed -n '2,13p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            if [[ -n "$FILTER" ]]; then
                echo "ERRO: informe no máximo um filtro." >&2
                exit 2
            fi
            FILTER="$arg"
            ;;
    esac
done

# Filtros permitidos: categorias, não nomes individuais de teste.
case "${FILTER,,}" in
    ""|public|persistencia|persistência|grupo|testes|data|workload|workloads) ;;
    *)
        echo "ERRO: filtro inválido: $FILTER" >&2
        echo "Use: public, grupo ou data." >&2
        exit 2
        ;;
esac

TMP="$(mktemp -d "${TMPDIR:-/tmp}/storage-engine-testes.XXXXXX")"
if [[ "$KEEP" != "1" ]]; then
    trap 'rm -rf "$TMP"' EXIT
fi
mkdir -p "$TMP/logs"

if [[ -t 1 ]]; then
    GREEN=$'\033[32m'; RED=$'\033[31m'; YELLOW=$'\033[33m'
    BOLD=$'\033[1m'; DIM=$'\033[2m'; RESET=$'\033[0m'
else
    GREEN=""; RED=""; YELLOW=""; BOLD=""; DIM=""; RESET=""
fi

pass=0
warn=0
fail=0
ran=0
failed_names=()
warn_names=()

# Aceita apenas categorias: "public", "grupo" ou "data".
should_run() {
    local name="${1,,}"
    local filter="${FILTER,,}"

    [[ -z "$filter" ]] && return 0

    case "$filter" in
        public|persistencia|persistência) [[ "$name" == public/* ]] ;;
        grupo|testes)                    [[ "$name" == grupo/* ]] ;;
        data|workload|workloads)          [[ "$name" == data/* ]] ;;
        *) return 1 ;;
    esac
}

list_cases() {
    printf '%s\n' \
        "public/setup" "public/restart" \
        "grupo/01_sobrescrita" "grupo/02_persistencia_setup" \
        "grupo/03_persistencia_restart" "grupo/04_split" \
        "grupo/05_misto" "grupo/06_spaced" \
        "data/mixed" "data/spaced" "data/splits"
}

if [[ "${LIST:-0}" == "1" ]]; then
    list_cases
    exit 0
fi

# Compila (se necessário) e valida uma execução vazia antes dos casos.
echo "${BOLD}Storage Engine — testes${RESET}"
echo "${DIM}compilando/verificando binário...${RESET}"
if ! bash "$RUN" \
        --data-dir "$TMP/preflight" \
        --input /dev/null \
        --output "$TMP/preflight.out.jsonl" >"$TMP/build.log" 2>&1; then
    echo "${RED}Falha ao compilar ou executar o engine.${RESET}" >&2
    sed 's/^/  /' "$TMP/build.log" >&2
    if grep -q 'nlohmann/json.hpp' "$TMP/build.log"; then
        echo >&2
        echo "Dica: instale a dependência JSON com:" >&2
        echo "  sudo apt install nlohmann-json3-dev" >&2
    fi
    exit 1
fi
echo

count_lines() {
    awk 'NF { n++ } END { print n + 0 }' "$1"
}

run_case() {
    local name="$1" data_dir="$2" input="$3" expected="$4"
    local slug="${name//\//_}"
    local log="$TMP/logs/$slug.log"
    local out="$TMP/$slug.out.jsonl"
    local check_out="$TMP/$slug.check.txt"
    local count
    count="$(count_lines "$expected")"

    mkdir -p "$data_dir"

    bash "$RUN" \
        --data-dir "$data_dir" \
        --input "$input" \
        --output "$out" >"$log" 2>&1
    local rc=$?

    ran=$((ran + 1))

    if python3 "$CHECK" "$expected" "$out" >"$check_out" 2>&1; then
        if (( rc == 0 )); then
            pass=$((pass + 1))
            printf '  %sPASS%s  %-30s %5s/%s\n' \
                "$GREEN" "$RESET" "$name" "$count" "$count"
        else
            warn=$((warn + 1))
            warn_names+=("$name (saída confere, mas exit=$rc)")
            printf '  %sWARN%s  %-30s %5s/%s  %s\n' \
                "$YELLOW" "$RESET" "$name" "$count" "$count" \
                "saída confere, mas o engine saiu com código $rc"
        fi
    else
        fail=$((fail + 1))
        failed_names+=("$name")
        printf '  %sFAIL%s  %-30s\n' "$RED" "$RESET" "$name"
        sed 's/^/        /' "$check_out"
        echo "        log: $log"
    fi
}

# --- Persistência pública -------------------------------------------------
# setup e restart formam um par: o restart sempre usa o data-dir do setup.
if should_run "public/setup" || should_run "public/restart"; then
    echo "${BOLD}Persistência pública${RESET}"
    PUB="$TMP/public-data"
    run_case "public/setup" "$PUB" \
        "$ROOT/tests/persistence-setup.jsonl" \
        "$ROOT/tests/persistence-setup.expected.jsonl"
    run_case "public/restart" "$PUB" \
        "$ROOT/tests/persistence-restart.jsonl" \
        "$ROOT/tests/persistence-restart.expected.jsonl"
    echo
fi

# --- Testes do grupo ------------------------------------------------------
GROUP_ANY=0
for case_name in \
    01_sobrescrita 02_persistencia_setup 03_persistencia_restart \
    04_split 05_misto 06_spaced
do
    should_run "grupo/$case_name" && GROUP_ANY=1
done

if (( GROUP_ANY )); then
    echo "${BOLD}Testes do grupo${RESET}"

    should_run "grupo/01_sobrescrita" && \
    run_case "grupo/01_sobrescrita" "$TMP/01-data" \
        "$GROUP/01_sobrescrita.jsonl" \
        "$GROUP/01_sobrescrita.expected.jsonl"

    # 02 e 03 usam o mesmo data-dir; se um for pedido, os dois são executados.
    if should_run "grupo/02_persistencia_setup" || \
       should_run "grupo/03_persistencia_restart"; then
        GP="$TMP/grupo-persistencia-data"
        run_case "grupo/02_persistencia_setup" "$GP" \
            "$GROUP/02_persistencia_setup.jsonl" \
            "$GROUP/02_persistencia_setup.expected.jsonl"
        run_case "grupo/03_persistencia_restart" "$GP" \
            "$GROUP/03_persistencia_restart.jsonl" \
            "$GROUP/03_persistencia_restart.expected.jsonl"
    fi

    should_run "grupo/04_split" && \
    run_case "grupo/04_split" "$TMP/04-data" \
        "$GROUP/04_split.jsonl" \
        "$GROUP/04_split.expected.jsonl"

    should_run "grupo/05_misto" && \
    run_case "grupo/05_misto" "$TMP/05-data" \
        "$GROUP/05_misto.jsonl" \
        "$GROUP/05_misto.expected.jsonl"

    should_run "grupo/06_spaced" && \
    run_case "grupo/06_spaced" "$TMP/06-data" \
        "$GROUP/06_spaced.jsonl" \
        "$GROUP/06_spaced.expected.jsonl"
    echo
fi

# --- Workloads versionados ------------------------------------------------
DATA_ANY=0
for name in mixed spaced splits; do
    should_run "data/$name" && DATA_ANY=1
done

if (( DATA_ANY )); then
    echo "${BOLD}Workloads versionados (data/input)${RESET}"
    for name in mixed spaced splits; do
        should_run "data/$name" || continue
        run_case "data/$name" "$TMP/data-$name" \
            "$ROOT/data/input/$name.jsonl" \
            "$ROOT/data/output/$name.jsonl"
    done
    echo
fi

if (( ran == 0 )); then
    echo "Nenhum teste corresponde ao filtro \"$FILTER\"." >&2
    exit 2
fi

echo "${BOLD}Resumo:${RESET} $pass passaram, $warn avisos, $fail falharam."

if (( warn > 0 )); then
    echo
    echo "${YELLOW}Avisos:${RESET}"
    printf '  - %s\n' "${warn_names[@]}"
fi

if (( fail > 0 )); then
    echo
    echo "${RED}Falhas:${RESET}"
    printf '  - %s\n' "${failed_names[@]}"
fi

if [[ "$KEEP" == "1" ]]; then
    echo
    echo "Arquivos mantidos em: $TMP"
fi

if (( fail > 0 )); then
    exit 1
fi

if (( STRICT == 1 && warn > 0 )); then
    exit 1
fi

exit 0
