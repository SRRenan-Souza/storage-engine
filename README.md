# Storage Engine — Estrutura de Dados II (UFRRJ)

## 1. Integrantes e identificação

| Item | Informação |
| --- | --- |
| Integrantes | Leonardo Nascimento de Souza; Renan Ribeiro Souza; Lohan do Nascimento Vieira |
| Disciplina | Estrutura de Dados II |
| Instituição | Universidade Federal Rural do Rio de Janeiro (UFRRJ) |
| Linguagem | C++23 |
| Compilador | `g++` (GCC 13 ou superior) em Linux |
| Interface | JSON Lines (JSONL) via `run.sh` |

## 2. Funcionalidades e protocolo

O engine implementa um armazenamento persistente de pares chave-valor com chaves
`uint64` e valores de tamanho variável (até 8.166 bytes). As operações são processadas
sequencialmente, na ordem do arquivo de entrada.

| Operação | Comportamento | Resposta |
| --- | --- | --- |
| `PUT` | Insere ou sobrescreve o valor da chave; divide a página se necessário | `{"id":N,"status":"ok"}` |
| `GET` | Recupera o valor; chave inexistente retorna `not_found` | `{"id":N,"status":"ok","value":"..."}` ou `{"id":N,"status":"not_found"}` |
| `DELETE` | Remove a chave; chave inexistente retorna `not_found`; a chave pode ser reinserida depois | `{"id":N,"status":"ok"}` ou `{"id":N,"status":"not_found"}` |
| `VERIFY` | Verifica a estrutura dos arquivos persistentes lendo-os diretamente, sem carregar páginas no cache | `{"id":N,"status":"ok"}` ou `{"id":N,"status":"error","message":"ARQUIVO: Arquivo corrompido"}` |

As falhas são classificadas pela tabela de `Engine::Error`:

- **não fatais** (registro, mapeamento ou dicionário não encontrado) → `not_found`;
- **fatais** → `{"id":N,"status":"error","message":"PREFIXO: mensagem"}`.

As mensagens predefinidas ficam em `include/error/failures.hpp` (prefixo, mensagem,
etapa e gravidade). Casos fora da tabela usam os prefixos `OPERACAO`, `WORKLOAD`,
`EXCECAO`, `MAIN` ou `OUTPUT` e descrevem apenas o problema. Uma falha fatal é
respondida e o lote continua; ao final, o processo retorna código `1`.

### Entrada e saída

Entrada (uma operação por linha):

```jsonl
{"id":1,"op":"put","key":91,"value":"primeiro"}
{"id":2,"op":"get","key":91}
{"id":3,"op":"put","key":91,"value":"sobrescrito"}
{"id":4,"op":"get","key":91}
{"id":5,"op":"delete","key":91}
{"id":6,"op":"get","key":91}
```

Saída correspondente:

```jsonl
{"id":1,"status":"ok"}
{"id":2,"status":"ok","value":"primeiro"}
{"id":3,"status":"ok"}
{"id":4,"status":"ok","value":"sobrescrito"}
{"id":5,"status":"ok"}
{"id":6,"status":"not_found"}
```

Campos de entrada: `id` (inteiro não negativo), `op` (`put`, `get`, `delete` ou
`verify`), `key` (`uint64`, exceto em `verify`) e `value` (string, obrigatória só em
`put`). Campos de saída: `id`, `status` (`ok`, `not_found` ou `error`), `value` (em
GET bem-sucedido) e `message` (em falhas). Linha malformada com `id` conhecido gera
uma resposta de erro e o lote continua; sem `id`, o lote é interrompido com código
`1`. `op` desconhecida gera uma resposta de erro e o lote continua.

## 3. Como executar

### Pré-requisitos

- Linux (o código usa `pread`, `pwrite`, `fallocate`, `fsync` e `O_CLOEXEC`).
- `g++` 13+ com C++23 e `std::expected`.
- `bash` 4.4+, `find` e `sort` (GNU).
- Cabeçalho `nlohmann/json` — não está vendorizado no repositório.
- Python 3 para os testes; `make` é opcional.

Em Debian/Ubuntu:

```bash
sudo apt install build-essential nlohmann-json3-dev python3
```

### Comando obrigatório

```bash
./run.sh --data-dir ./data --input ./input.jsonl --output ./output.jsonl
```

O `run.sh` cria o `--data-dir`, compila `src/**/*.cpp` com
`g++ -std=c++23 -O2 -Iinclude` quando o binário `bin/storage-engine` não existe ou
está desatualizado, grava o binário em `bin/storage-engine` e o executa com os mesmos
argumentos. `CXX=g++-13` permite trocar o compilador.

| Argumento | Observação |
| --- | --- |
| `--data-dir` | Obrigatório; mantém os dados entre execuções |
| `--input` | Obrigatório; arquivo JSONL de operações |
| `--output` | Obrigatório no contrato; o parser também aceita omitir e deriva `<input>_result.jsonl`. O arquivo é truncado e o diretório pai é criado automaticamente |

Código de saída `0` indica que o workload terminou sem falhas fatais (respostas
`not_found` e operações desconhecidas não mudam o código). Código `1` indica uso
inválido, erro de parsing sem `id`, falha fatal da tabela, exceção, falha de I/O ou
erro ao fechar arquivos/armazenamento.

Também existe o subcomando direto de verificação, sem arquivo de saída:

```bash
./bin/storage-engine verify --data-dir ./data
```

Exemplo com o workload versionado (use um diretório de dados novo):

```bash
rm -rf ./data/demo
./run.sh --data-dir ./data/demo --input data/input/mixed.jsonl --output /tmp/mixed.out.jsonl
diff /tmp/mixed.out.jsonl data/output/mixed.jsonl
```

### Execução rápida dos testes

Para executar tudo e ver um resumo no terminal:

```bash
./test.sh
# equivalente:
make test
```

O script executa os testes públicos, os testes próprios do grupo e os workloads
versionados, mostrando uma linha por caso:

```text
Storage Engine — testes
compilando/verificando binário...

Persistência pública
  PASS  public/setup                       8/8
  PASS  public/restart                     5/5

Testes do grupo
  PASS  grupo/01_sobrescrita              11/11
  ...
  PASS  grupo/06_spaced                   25/25

Workloads versionados (data/input)
  PASS  data/mixed                        30/30
  WARN  data/spaced                       24/24  saída confere, mas o engine saiu com código 1
  PASS  data/splits                       23/23

Resumo: 10 passaram, 1 avisos, 0 falharam.
```

- `PASS`: saída igual ao esperado e código de saída `0`.
- `WARN`: saída igual ao esperado, mas o engine saiu com código diferente de `0`.
- `FAIL`: alguma resposta divergiu; o script mostra a linha e o log da execução.
- Código de saída do script: `0` se não houver `FAIL`, `1` se houver falha (ou aviso
  com `--strict`), `2` para erro de uso/estrutura.

Opções úteis:

```bash
./test.sh --list       # lista os casos disponíveis
./test.sh public       # roda só a persistência pública
./test.sh grupo        # roda só os testes do grupo
./test.sh data         # roda só os workloads versionados
./test.sh --keep       # mantém saídas e data-dirs temporários para inspeção
./test.sh --strict     # trata WARN como falha
```

Com `--keep`, o caminho do diretório temporário é impresso no final; dentro dele há um
`.out.jsonl` por caso e os data-dirs com `pages.db`, `indexes.db` e `identifiers.db`.

### Testes públicos de persistência

O comparador `tests/check_results.py` confronta a saída com a resposta esperada:

```bash
rm -rf /tmp/ed2-persistencia

./run.sh --data-dir /tmp/ed2-persistencia \
         --input tests/persistence-setup.jsonl \
         --output /tmp/setup.out.jsonl
python3 tests/check_results.py tests/persistence-setup.expected.jsonl /tmp/setup.out.jsonl

./run.sh --data-dir /tmp/ed2-persistencia \
         --input tests/persistence-restart.jsonl \
         --output /tmp/restart.out.jsonl
python3 tests/check_results.py tests/persistence-restart.expected.jsonl /tmp/restart.out.jsonl
```

Há também três workloads em `data/input` com saídas em `data/output`
(`mixed.jsonl`, `spaced.jsonl` e `splits.jsonl`); o mesmo comando de comparação pode
ser usado.

### Testes próprios do grupo

Além dos testes públicos, o grupo mantém um conjunto próprio em `tests/grupo/`. Todos
usam o mesmo formato JSONL e são comparados com `tests/check_results.py`. O script
abaixo cria diretórios temporários, executa os casos e valida as respostas:

```bash
bash tests/run_group_tests.sh
```

| Arquivo | O que cobre |
| --- | --- |
| `01_sobrescrita.jsonl` | PUT/GET com valores de tamanhos diferentes (pequeno, médio e grande), DELETE, GET `not_found`, reinserção e VERIFY |
| `02_persistencia_setup.jsonl` | Base inicial: inserções, sobrescrita, remoção e VERIFY |
| `03_persistencia_restart.jsonl` | Reinício no MESMO `--data-dir`: confirma persistência, remoção persistida, reinserção e VERIFY |
| `04_split.jsonl` | 120 chaves com valores de 500 bytes, forçando divisão de páginas; depois GET de todas e VERIFY |
| `05_misto.jsonl` | Sequência mista: GET/DELETE de chave inexistente, PUT, sobrescrita, remoção, reinserção e VERIFY |
| `06_spaced.jsonl` | Chaves espalhadas por dicionários diferentes (bloco 0), com sobrescrita, remoção, reinserção e VERIFY |

Cada caso tem um `.expected.jsonl` ao lado. Para rodar manualmente um caso:

```bash
rm -rf /tmp/grupo-01
./run.sh --data-dir /tmp/grupo-01 --input tests/grupo/01_sobrescrita.jsonl \
         --output /tmp/grupo-01.out.jsonl
python3 tests/check_results.py \
    tests/grupo/01_sobrescrita.expected.jsonl /tmp/grupo-01.out.jsonl
```

**Testes:** os dois testes de persistência passam (`8/8` e `5/5` respostas
conferidas), incluindo as linhas de `verify`. Os seis testes próprios do grupo
(`tests/grupo/`, via `tests/run_group_tests.sh`) também passam. Os três workloads
versionados coincidem com as saídas de `data/output`; o `spaced.jsonl` usa chaves
altas e, em sistemas de arquivos com limite de tamanho (ex.: ext4), pode terminar em
erro de escrita no fechamento — ver limitações. O `VERIFY` valida apenas o
estado já gravado nos arquivos; operações ainda pendentes no cache não são
consideradas. Arquivos com página/dicionário corrompidos ou tamanho inválido produzem
`message` com `ARQUIVO: Arquivo corrompido` ou `ARQUIVO: Tamanho de arquivo inválido`,
sem interromper o restante do lote.

## 4. Arquitetura e arquivos persistentes

### Módulos

| Módulo | Responsabilidade |
| --- | --- |
| `src/main.cpp` | Lê argumentos, captura erros/exceções, decide qual operação executar no `Storage` e monta as respostas |
| `include/io/` | Leitura/validação do JSONL, `Request`/`Result` (`Operation`) e escrita das respostas |
| `arch/storage` | Fachada do engine: `put`, `get`, `remove`, `initialize`, `close` |
| `arch/memory` | Cache LRU de páginas/dicionários e resolução dicionário → mapping → página |
| `arch/files` | I/O POSIX, arquivos esparsos, validação de cabeçalhos e liberação de regiões |
| `arch/identifier` | Alocação, reutilização e persistência dos ids de página |
| `meta/pagination` | Página de 8 KiB, slots ordenados, split, remoção e compactação |
| `meta/indexing` | Dicionário de mappings e partição do espaço de chaves |
| `error/integrity` | Verificação estrutural direta de `pages.db`, `indexes.db` e `identifiers.db`, sem usar o cache |
| `error/`, `utils/` | Códigos/tabela de erros, verificação de integridade e utilitários de leitura/escrita binária |

`Operation` contém apenas as estruturas `Request` e `Result`; a execução e a tradução
de `Engine::Error` para `ok`/`not_found`/`error` ficam na `main`.

```mermaid
flowchart TD
    A[run.sh] --> B[main]
    B --> C[Workload]
    B --> D[Output]
    B --> E[Storage]
    E --> F[Memory]
    E --> G[IdManager]
    E --> V[Verifier]
    F --> H[FileManager]
    F --> I[Page]
    F --> J[Dictionary]
    H --> K[(pages.db)]
    H --> L[(indexes.db)]
    G --> M[(identifiers.db)]
    V -. lê direto .-> K
    V -. lê direto .-> L
    V -. lê direto .-> M
```

### Arquivos

| Arquivo | Conteúdo | Endereçamento |
| --- | --- | --- |
| `pages.db` | Páginas de 8.192 bytes com os registros | `page_id * 8192` |
| `indexes.db` | Dicionários com mappings para páginas | `((block_id << 31) + dict_id) * 81922` |
| `identifiers.db` | Estado do alocador de ids | Cabeçalho + pilha de ids |

**`pages.db`** — página de 8.192 bytes:

```
0..7    page_id (uint64)
8..9    free_end (uint16)
10..11  fragmentation (uint16)
12..13  slot_count (uint16)
14..    slots (4 B cada: offset uint16, size uint16), ordenados por chave
...     espaço livre
fim     heap de registros (cresce para baixo)
```

Cada registro é `[key: uint64][value: bytes]`; o tamanho é dado por `slot.size`, não há
campo de tamanho do valor. O registro máximo é 8.174 bytes (valor de até 8.166).
Atualizações removem o slot antigo, zeram seus bytes e gravam o novo registro;
`compact()` elimina a fragmentação quando necessário.

**`indexes.db`** — dicionário de 81.922 bytes:

```
0..1    mapping_count (uint16)
2..     até 8.192 mappings (10 B cada: upper_bound uint16, page_id uint64),
        ordenados por upper_bound
```

`upper_bound` é a maior chave relativa da página. A busca percorre os mappings até o
primeiro cujo limite cobre a chave. A chave é decomposta em:

```
block_id = key >> 48
dict_id  = (key >> 13) & (2^31 - 1)
relative = key & 8191
```

**`identifiers.db`** — `next_id` (uint64), `count` (uint64) e a pilha de `count` ids
livres (uint64). Ids de páginas descartadas são reutilizados.

O `VERIFY` abre os três arquivos somente para leitura e valida tamanhos, cabeçalhos,
slots, registros, mappings e a pilha de ids sem construir `Page`/`Dictionary` nem
inserir nada no cache.

Páginas e dicionários alterados ficam `dirty` no cache; são gravados na evicção e no
fechamento (páginas antes dos dicionários). Não há `fsync` no fechamento, journal nem
recuperação após crash.

## 5. Limitações conhecidas

- **O `VERIFY` não considera o cache.** Ele valida o estado já gravado em disco; um
  `PUT` ainda pendente no cache pode não aparecer na verificação. Além disso, se
  `identifiers.db` estiver inválido a ponto de o `IdManager` falhar na inicialização,
  o processo encerra antes de chegar ao `VERIFY`.
- **Valor vazio quebra o GET.** PUT `""` é aceito, mas o registro tem 8 bytes e
  `Page::read_record` o rejeita como `INVALID_RECORD`; o GET responde
  `REGISTRO: Registro inválido` e o lote continua (código `1` ao final).
- **Valores grandes.** Acima de 8.166 bytes o PUT responde
  `REGISTRO: Registro maior que a página` e o lote continua. Valores em torno de
  4–8 KiB podem ocupar uma página sozinhos; uma nova inserção na mesma faixa pode
  causar `PAGINA: Página inválida`.
- **Apenas 60 dos 64 bits da chave são indexados.** Os bits 44–47 não participam da
  decomposição: chaves como `0` e `2^44` colidem. Elas convivem na mesma página, mas
  um split tenta criar dois mappings com o mesmo `upper_bound`; a operação responde
  `DICIONARIO: Mapeamento inválido` e o lote continua.
- **Chaves altas geram offsets enormes.** `key = 2^48`, por exemplo, endereça
  ~176 TB em `indexes.db`; o limite prático depende do tamanho máximo de arquivo do
  sistema de arquivos. Como o `VERIFY` percorre os arquivos sequencialmente, um
  arquivo esparso gigante também torna a verificação inviável.
- **Sem recuperação após crash e sem concorrência.** Não há WAL, `fsync` por operação
  ou lock de arquivo; dois processos no mesmo `--data-dir` podem corromper o estado.
- **Dependência de Linux/POSIX e endianness nativa.** Os arquivos gravam inteiros na
  ordem da máquina e não são portáveis entre arquiteturas diferentes.

---

README elaborado com apoio de IA generativa para análise do código e redação; a
implementação é do grupo.
