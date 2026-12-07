# Storage Engine — Trabalho Semestral de Estrutura de Dados II

Mecanismo de armazenamento persistente **chave-valor** implementado em C++23, com
chaves `uint64`, valores de tamanho variável e interface de execução em JSON Lines
(JSONL). O projeto foi desenvolvido para a disciplina **Estrutura de Dados II** da
**UFRRJ** e não utiliza SQLite, RocksDB, LevelDB, Berkeley DB ou qualquer outro
storage engine pronto como mecanismo de persistência.

> **Status da revisão (commit `56cdac8`).** O código-fonte atual contém uma regressão
> em `Storage::initialize()` (`src/storage.cpp`) que impede a inicialização do motor.
> Em um diretório de dados novo, a primeira operação PUT/GET/DELETE falha com erro
> fatal: o processo encerra com código `1` e a saída fica vazia. (Se os arquivos
> existirem vazios, GET/DELETE podem responder `not_found` sem operar de fato.) A
> correção é de uma linha e está descrita na seção
> [11.1](#111-bloqueio-atual-inicialização-invertida). O restante deste documento
> descreve a arquitetura e a lógica implementadas nas demais camadas, que ficam
> operacionais após essa correção. O problema foi confirmado executando uma
> compilação de verificação do commit; nenhum arquivo do repositório foi alterado.

## Sumário

1. [Identificação do projeto](#1-identificação-do-projeto)
2. [Visão geral](#2-visão-geral)
3. [Funcionalidades](#3-funcionalidades)
4. [Arquitetura](#4-arquitetura)
5. [Formato de armazenamento](#5-formato-de-armazenamento)
6. [Persistência](#6-persistência)
7. [Pré-requisitos e dependências](#7-pré-requisitos-e-dependências)
8. [Como compilar e executar](#8-como-compilar-e-executar)
9. [Formato de entrada e saída](#9-formato-de-entrada-e-saída)
10. [Testes](#10-testes)
11. [Limitações conhecidas](#11-limitações-conhecidas)
12. [Autoria e uso de IA](#12-autoria-e-uso-de-ia)

---

## 1. Identificação do projeto

| Item | Informação |
| --- | --- |
| Nome do projeto | Storage Engine (repositório `storage-engine`) |
| Disciplina | Estrutura de Dados II (ED2) |
| Instituição | Universidade Federal Rural do Rio de Janeiro (UFRRJ) |
| Integrantes | **Renan Souza (`SRRenan-Souza`)** — único autor registrado no histórico Git. **Demais integrantes: [PREENCHER]** |
| Linguagem | C++23 |
| Compilador de referência | `g++` (GCC 13 ou superior) em Linux |
| Sistema de build | `run.sh` (script obrigatório de execução) e `makefile` (alternativo) |
| Interface | JSON Lines (uma operação por linha na entrada, uma resposta por linha na saída) |

O histórico do repositório contém apenas commits assinados por `SRRenan-Souza`
(`Renannrsouze@ufrrj.br`). Nomes, matrículas e contribuições dos demais integrantes
não estão registrados no projeto e precisam ser preenchidos antes da entrega.

---

## 2. Visão geral

Um **storage engine** é a camada de software responsável por organizar, gravar,
recuperar e remover dados em um meio persistente, escondendo do restante da aplicação
detalhes como páginas, índices, cache, posições em arquivo e tratamento de falhas.
Bancos de dados relacionais e bibliotecas como RocksDB e LevelDB são construídos
sobre componentes desse tipo.

Este projeto implementa um engine **chave-valor** simplificado:

- a chave é um inteiro sem sinal de 64 bits (`uint64`);
- o valor é uma sequência de bytes de tamanho variável, transportada como string JSON;
- os dados são gravados em arquivos binários próprios, dentro do diretório indicado
  por `--data-dir`;
- o programa é um **processo em lote**: lê operações de um arquivo de entrada,
  executa-as sequencialmente e grava uma resposta JSON por operação;
- não há dependência de um banco embutido: o formato, o índice, o cache e a
  persistência são implementados pelo próprio grupo.

O objetivo acadêmico é demonstrar, na prática, como um conjunto de estruturas de
dados (páginas, tabelas de offsets, dicionários de faixas de chaves, cache com
substituição) se combina para oferecer persistência, atualização, remoção e busca
sem manter todo o conjunto de dados em memória.

### 2.1 Requisitos da disciplina × implementação

| Requisito | Situação no código |
| --- | --- |
| `PUT(key, value)` | Implementado (`Storage::put`) |
| `GET(key)` | Implementado (`Storage::get`); chave ausente → `not_found` |
| `DELETE(key)` | Implementado (`Storage::remove`) |
| `VERIFY` | **Não implementado** na leitura do workload (ver 3.4 e 11.2) |
| Chaves `uint64` | Parcial: o código usa `uint64_t`, mas o índice cobre apenas 60 dos 64 bits (ver 5.2 e 11.6) |
| Valores de tamanho variável | Sim, até 8.166 bytes por valor (ver 5.6) |
| Persistência entre execuções | Sim, após encerramento normal |
| Sobrescrita de valores | Sim |
| Reinserção de chaves removidas | Sim |
| Workload maior que a RAM | Sim: cache fixo de 30 MiB, dados lidos sob demanda |
| Processamento sequencial | Sim; um único laço, sem concorrência |
| Entrada/saída JSONL | Sim |
| Uma resposta por operação | Sim para operações reconhecidas; erros de parsing abortam o lote (9.6) |
| Erros explícitos | Parcial: o campo emitido é `error`, não `message` (9.5) |
| `./run.sh --data-dir ... --input ... --output ...` | Implementado e compatível com o contrato |

---

## 3. Funcionalidades

Todas as operações são processadas **na ordem do arquivo de entrada**, uma por vez.
O `id` da requisição é sempre repetido na resposta. Os estados possíveis de resposta
são `ok`, `not_found` e `error`.

### 3.1 PUT — inserção e atualização

`{"op":"put","key":K,"value":"V"}` insere o par ou substitui o valor de uma chave já
existente.

Fluxo resumido:

1. Calcula o bloco, o dicionário e a chave relativa a partir de `K`.
2. Carrega (ou cria) o dicionário e localiza o *mapping* cuja faixa cobre a chave.
3. Carrega (ou cria) a página apontada pelo mapping.
4. Insere o registro `{chave, valor}` na página:
   - se a chave já existe, o registro antigo é removido e o novo é gravado
     (sobrescrita lógica);
   - se a página tem espaço, o novo registro é acomodado na *heap* interna;
   - se a página está cheia, ela é dividida em duas e o índice é atualizado
     (`PAGE_FULL` → `split`).
5. Se ainda não existe dicionário/mapping para a faixa da chave, uma página nova é
   criada e registrada no índice.

Resposta de sucesso: `{"id":N,"status":"ok"}` (o valor não é ecoado).

Casos especiais:

- valor vazio (`""`) é aceito no PUT, mas **não pode ser lido** pelo GET (ver 11.4);
- valor acima de 8.166 bytes gera uma resposta de erro `LARGE_RECORD` e a execução
  continua;
- valores grandes (na prática, acima de ~4 KiB) podem produzir páginas com um único
  registro e provocar erro fatal em uma inserção seguinte na mesma faixa (11.5).

### 3.2 GET — busca

`{"op":"get","key":K}` localiza o dicionário, o mapping e a página, faz busca binária
na tabela de slots da página e reconstrói o valor.

- chave existente → `{"id":N,"status":"ok","value":"..."}`;
- chave inexistente, página vazia ou faixa sem mapping → `{"id":N,"status":"not_found"}`;
- erro estrutural (arquivo corrompido, registro inválido, falha de I/O) → o processo
  é abortado com diagnóstico em `stderr` e código de saída `1` (não há resposta JSON
  para a operação).

### 3.3 DELETE — remoção

`{"op":"delete","key":K}` remove o registro da página:

- o slot é retirado da tabela ordenada;
- os bytes do registro são zerados imediatamente e contabilizados como fragmentação;
- se a chave removida era a maior da página, o limite (`upper_bound`) do mapping é
  reduzido para a nova maior chave;
- se a página ficar vazia, o mapping é removido, a página é apagada do arquivo
  (buraco esparso ou região zerada) e o dicionário é apagado se também ficar vazio;
- quando a página é descartada, o identificador dela é devolvido à pilha de
  reutilização.

Respostas: `ok` quando a chave existia; `not_found` quando não existia. Uma chave
removida pode ser inserida novamente depois (o teste de persistência do repositório
faz exatamente isso).

### 3.4 VERIFY — verificação de integridade

O enum `Operation::Type::VERIFY` existe, mas **não há implementação**:

- o parser do workload (`src/workload.cpp`) reconhece apenas `put`, `get` e `delete`;
- qualquer outro nome, inclusive `verify`, é classificado como `INVALID`;
- a resposta é `{"error":"UNKNOWN_OPERATION: verify","id":N,"status":"error"}`.

Não existe varredura completa dos arquivos, checksum ou relatório de integridade. As
únicas verificações são estruturais e acontecem quando uma página, um dicionário ou o
arquivo de identificadores é carregado (ver 5.8). Os arquivos
`tests/*.expected.jsonl` esperam `ok` para `verify`, o que **não corresponde ao
comportamento atual** (ver 10.2).

---

## 4. Arquitetura

### 4.1 Organização de diretórios

```
storage-engine/
├── run.sh                 # compila e executa (contrato da disciplina)
├── makefile               # build alternativo com objetos em build/
├── include/
│   ├── arch/              # storage, memory, files, identifier
│   ├── error/             # códigos de erro e diagnósticos
│   ├── io/                # parser de argumentos, workload, operação, saída
│   ├── meta/              # página (pagination) e dicionário (indexing)
│   └── utils/             # I/O POSIX, leitura/escrita binária, busca binária
├── src/                   # implementação correspondente aos headers
├── tests/                 # workloads e respostas esperadas + comparador Python
└── data/
    ├── input/             # workloads de exemplo (workload, split, buffers)
    └── output/            # saídas versionadas desses workloads
```

### 4.2 Módulos e responsabilidades

| Módulo | Arquivos | Responsabilidade |
| --- | --- | --- |
| Programa principal | `src/main.cpp` | Lê argumentos, abre entrada/saída, inicializa o storage, executa o laço de operações e encerra |
| Argumentos | `include/io/parser.hpp` | Valida `--data-dir`, `--input`, `--output` em pares chave/valor |
| Workload | `include/io/workload.hpp`, `src/workload.cpp` | Lê JSONL linha a linha, valida campos e monta `Operation::Request` |
| Operação | `include/io/operation.hpp`, `src/operation.cpp` | Tipos de operação/estado e tradução de erros do engine para respostas |
| Saída | `include/io/output.hpp`, `src/output.cpp` | Serializa uma resposta JSON por linha |
| Storage | `include/arch/storage.hpp`, `src/storage.cpp` | Fachada do engine: `put`, `get`, `remove`, `initialize`, `close`; coordena split e descarte de páginas |
| Memory | `include/arch/memory.hpp`, `src/memory.cpp` | Cache LRU de páginas/dicionários, resolução dicionário→mapping→página, persistência em evicção/fechamento |
| FileManager | `include/arch/files.hpp`, `src/files.cpp` | Abre/cria `pages.db` e `indexes.db`, lê/grava regiões via `pread`/`pwrite`, valida cabeçalhos, libera regiões |
| IdManager | `include/arch/identifier.hpp`, `src/identifier.cpp` | Aloca/reutiliza identificadores de página e persiste o estado em `identifiers.db` |
| Paginação | `include/meta/pagination.hpp`, `src/pagination.cpp` | Página de 8 KiB, slots ordenados, heap de registros, busca binária, inserção, remoção, split e compactação |
| Indexação | `include/meta/indexing.hpp`, `src/indexing.cpp` | Dicionário com mappings `{upper_bound, page_id}`, partição do espaço de chaves, busca e atualização de limites |
| Erros | `include/error/failures.hpp`, `diagnostics.hpp` | Enum `Engine::Error`, nomes simbólicos e mensagens em `stderr` |
| Utilitários | `include/utils/sparce.hpp`, `binary.hpp` | Laços de `pread`/`pwrite`, `Fd` RAII, região nula, `memcpy` tipado e `lower_bound` |

### 4.3 Diagrama

```mermaid
flowchart TD
    A[run.sh] -->|compila e executa| B[main]
    B --> C[Workload::Reader]
    B --> D[Operation]
    B --> E[Output::Writer]
    B --> F[Engine::Storage]
    F --> G[Memory]
    F --> H[IdManager]
    G --> I[FileManager]
    G --> J[Page]
    G --> K[Dictionary]
    I --> L[(pages.db)]
    I --> M[(indexes.db)]
    H --> N[(identifiers.db)]
    E --> O[output.jsonl]
    C --> P[input.jsonl]
```

### 4.4 Fluxo de uma operação

Exemplo de `GET`:

1. `main` lê uma linha com `Workload::Reader::next()` e valida `id`, `op`, `key`.
2. `Operation::Request` é montada e `Storage::get(key)` é chamado.
3. `Memory::get_page(key)` calcula:
   - `block_id = key >> 48`;
   - `dict_id = (key >> 13) & (2^31 - 1)`;
   - `relative = key & 8191`.
4. O dicionário é procurado no cache; se não estiver residente, é lido de
   `indexes.db` na posição calculada.
5. `Dictionary::find_mapping(relative)` percorre os mappings em ordem crescente e
   devolve o primeiro cujo `upper_bound >= relative`.
6. A página é procurada no cache; se não estiver residente, é lida de `pages.db`.
7. `Page::get_record(key)` faz busca binária nos slots ordenados e reconstrói
   `{key, value}`.
8. `Operation::execute` transforma o resultado em `ok`/`not_found`/`error`;
   `Output::Writer` grava uma linha JSON.

`PUT` segue o mesmo caminho e acrescenta inserção/substituição, split e criação de
índice. `DELETE` acrescenta remoção do slot, ajuste de limite e descarte de página.

### 4.5 Estruturas de dados

- **Cache**: `std::unordered_map<uint64_t, Cache<Page>>` e
  `std::unordered_map<uint64_t, Cache<Dictionary>>`, com flag `dirty` e contador de
  acesso. A política é LRU: o elemento com menor `last_access` é a vítima, escolhida
  por uma busca linear (`std::min_element`) a cada evicção.
- **Página**: buffer fixo de 8.192 bytes; cabeçalho de 14 bytes; tabela de slots de
  4 bytes cada, ordenada por chave; registros empilhados do fim para o início.
- **Dicionário**: buffer fixo de 81.922 bytes; contador de 2 bytes e até 8.192
  mappings de 10 bytes, ordenados por `upper_bound`.
- **Identificadores**: `next_id` monotônico e pilha (`std::vector`) + conjunto
  (`std::unordered_set`) de ids livres.
- **Índice em disco**: partição fixa do espaço de chaves em 16 bits de bloco × 31
  bits de dicionário × 13 bits de chave relativa (60 bits; ver 5.2 e 11.6), em vez de
  uma árvore B.
- **Busca**: dentro do dicionário é linear nos mappings; dentro da página é binária
  nos slots.

---

## 5. Formato de armazenamento

### 5.1 Arquivos

Todos os arquivos ficam diretamente em `--data-dir`:

| Arquivo | Conteúdo | Endereçamento |
| --- | --- | --- |
| `pages.db` | Páginas de 8.192 bytes com os registros | `page_id * 8192` |
| `indexes.db` | Dicionários com mappings para páginas | `composed_key * 81922`, com `composed_key = (block_id << 31) + dict_id` |
| `identifiers.db` | Estado do alocador de ids de página | Cabeçalho fixo + pilha de ids |

`pages.db` e `indexes.db` são criados vazios na inicialização; `identifiers.db` é
criado com um estado inicial de 16 bytes. Os arquivos crescem por escrita em posições
calculadas. Regiões não escritas são buracos esparsos (ou bytes zero), tratados como
“inexistente”. Os arquivos não têm cabeçalho global, magic number, versão nem
checksum.

### 5.2 Decomposição da chave

Uma chave `uint64` é dividida em três campos:

```
block_id  = key >> 48                          (16 bits, 0 .. 65.535)
dict_id   = (key >> 13) & (2^31 - 1)           (31 bits)
relative  = key & (2^13 - 1)                   (13 bits, 0 .. 8.191)
```

- `block_id` seleciona um bloco lógico no arquivo de índices;
- dentro do bloco, `dict_id` seleciona um dicionário;
- dentro do dicionário, `relative` é a chave reduzida usada nos mappings e nas
  páginas.

A soma dos campos é 16 + 31 + 13 = **60 bits**. Os bits 44–47 da chave não participam
da decomposição: duas chaves que diferem apenas nesses bits caem no mesmo bloco,
dicionário e chave relativa (por exemplo, `0` e `2^44`). Isso permite que elas
coexistam na mesma página — que guarda a chave completa —, mas impede que sejam
separadas por split, pois os dois mappings resultantes teriam o mesmo `upper_bound`
(ver 11.6).

Exemplos:

| Chave | block_id | dict_id | relative |
| --- | --- | --- | --- |
| `0` | 0 | 0 | 0 |
| `91` | 0 | 0 | 91 |
| `8.191` | 0 | 0 | 8.191 |
| `8.192` | 0 | 1 | 0 |
| `16.388` | 0 | 2 | 4 |
| `32.781` | 0 | 4 | 13 |
| `2^48 + 2` | 1 | 0 | 2 |

Cada dicionário cobre 8.192 valores de chave relativa (13 bits), e o bloco cobre
`2^48` chaves. A posição do dicionário no arquivo é:

```
composed = (block_id << 31) | dict_id
offset   = composed * 81.922
```

Essa partição fixa permite localizar o dicionário com aritmética de bits, sem manter
um índice global de chaves em memória. O custo é que o arquivo de índices é
**esparso e muito grande** quando as chaves usam bits altos (ver 11.6).

### 5.3 Página (`pages.db`)

Cada página ocupa exatamente 8.192 bytes e usa o layout:

```
+----------------------------+  offset 0
| page_id      (uint64, 8 B) |
| free_end     (uint16, 2 B) |
| fragmentation(uint16, 2 B) |
| slot_count   (uint16, 2 B) |
+----------------------------+  offset 14
| slot 0: offset(uint16), size(uint16) |
| slot 1: ...                          |  tabela de slots (4 B cada),
| ...                                  |  ordenada por chave
+----------------------------+
|          espaço livre                |
+----------------------------+
| registro N ... registro 1 ... registro 0 |
+----------------------------+  offset 8.192
```

| Campo | Significado |
| --- | --- |
| `page_id` | Identificador da página; deve coincidir com a posição lida |
| `free_end` | Menor offset ocupado pela heap de registros |
| `fragmentation` | Bytes de registros removidos ainda presentes na heap |
| `slot_count` | Quantidade de slots ocupados |
| `slot.offset` | Posição inicial do registro dentro da página |
| `slot.size` | Tamanho total do registro em bytes |

Cada registro é serializado como:

```
[ key: uint64 (8 bytes) ][ value: bytes crus (size - 8 bytes) ]
```

Não há campo de tamanho do valor: o tamanho é sempre `slot.size - 8`. Os registros
são gravados de baixo para cima (a heap cresce em direção ao cabeçalho) e os slots de
cima para baixo. A tabela de slots é mantida ordenada por chave, o que permite busca
binária.

### 5.4 Dicionário (`indexes.db`)

Cada dicionário ocupa 81.922 bytes:

```
+-------------------------------+ offset 0
| mapping_count (uint16, 2 B)   |
+-------------------------------+ offset 2
| mapping 0: upper_bound(uint16), page_id(uint64) |  10 B
| mapping 1: ...                                  |
| ...                                             |
| mapping 8.191 (capacidade máxima)               |
+-------------------------------+ offset 81.922
```

- `mapping_count` indica quantos mappings são válidos (os primeiros `mapping_count`
  slots, em ordem crescente de `upper_bound`).
- `upper_bound` é a **maior chave relativa** armazenada na página apontada.
- `page_id` é o identificador da página em `pages.db`.
- A capacidade é `MAPPING_LIMIT = 2^13 = 8.192` mappings.

O dicionário funciona como um índice de faixas: para localizar uma chave, percorre-se
os mappings até o primeiro cujo `upper_bound` seja maior ou igual à chave relativa.
Não há ponteiro para registros individuais nem árvore: o nível intermediário é uma
lista ordenada por limite superior.

### 5.5 Identificadores (`identifiers.db`)

```
+-----------------------------+
| next_id (uint64, 8 B)       |  próximo id nunca alocado
| count   (uint64, 8 B)       |  quantidade de ids livres
| id[0]   (uint64, 8 B)       |  pilha de ids livres (LIFO)
| ...                         |
+-----------------------------+
```

`allocate_id` reutiliza o topo da pilha; se estiver vazia, devolve `next_id` e
incrementa. `release_id` devolve o id à pilha, rejeitando ids nunca alocados ou
liberações duplicadas. O estado completo é reescrito no fechamento.

### 5.6 Tamanhos e capacidade

| Item | Valor |
| --- | --- |
| Tamanho da página | 8.192 bytes |
| Cabeçalho da página | 14 bytes |
| Slot | 4 bytes |
| Registro máximo | 8.174 bytes (8 de chave + 8.166 de valor) |
| Valor máximo | 8.166 bytes |
| Dicionário | 81.922 bytes (2 + 8.192 × 10) |
| Mappings por dicionário | 8.192 |
| Blocos | 2^16 = 65.536 |
| Dicionários por bloco | 2^31 |
| Páginas endereçáveis | 2^51 (limite lógico do código; o `off_t` limita o alcance prático) |

### 5.7 Atualização, remoção e fragmentação

- **Atualização**: o registro antigo é localizado, seu slot é removido e seus bytes
  são zerados; o novo registro é gravado no topo da heap. Se o espaço contíguo não
  for suficiente, a página é compactada antes da inserção. O valor novo pode ser
  maior ou menor que o antigo.
- **Remoção**: o slot é removido da tabela (com deslocamento dos seguintes), os bytes
  são zerados e o tamanho é somado à fragmentação. Quando necessário, `compact()`
  reempacota os registros vivos no fim da página e zera a fragmentação.
- **Página vazia**: é removida do cache e do disco; o mapping correspondente sai do
  dicionário; se o dicionário ficar vazio, ele também é removido.
- **Split**: quando uma inserção não cabe, a página é dividida em duas. A metade
  inferior recebe um id novo e um mapping novo; a metade superior mantém o id e o
  mapping original, com o limite ajustado à sua nova maior chave.

### 5.8 Integridade e recuperação do estado

Não há operação de verificação completa. As validações existentes são:

- **Página**: ao carregar, confere se `page_id` coincide com a posição, se
  `slot_count` cabe na página, se `free_end` está entre o fim da tabela de slots e o
  fim da página e se `fragmentation` cabe no espaço restante. Ao salvar, rejeita
  páginas vazias.
- **Dicionário**: ao carregar, confere apenas se `mapping_count <= 8.192`.
- **Identificadores**: confere tamanho do arquivo, coerência entre `count` e o
  tamanho, e se os ids livres são menores que `next_id` e não repetidos.

A recuperação na inicialização **não varre os arquivos**: o cache começa vazio e cada
dicionário/página é carregado sob demanda, a partir da chave consultada. O estado
persistente é a própria combinação de `indexes.db`, `pages.db` e `identifiers.db`.

### 5.9 Representação binária e portabilidade

Os inteiros são copiados com `memcpy` na representação nativa da máquina, sem
conversão de *endianness*. Em x86-64 little-endian (ambiente de referência), os
campos são little-endian. Os arquivos, portanto, não são portáveis entre
arquiteturas de endianness diferente. Strings são gravadas como bytes crus, sem
terminador e sem normalização; a codificação é a que veio do JSON (UTF-8 na prática).

---

## 6. Persistência

### 6.1 Quando os dados são gravados

- Páginas e dicionários alterados são marcados como `dirty`.
- Na evicção do cache (LRU), um objeto `dirty` é gravado antes de sair da memória.
- No encerramento normal (`Storage::close`), todas as páginas `dirty` são gravadas
  primeiro e todos os dicionários `dirty` depois; em seguida o estado do alocador é
  gravado em `identifiers.db`.
- No fechamento, a ordem “páginas antes de dicionários” reduz o risco de persistir um
  mapping antes da página que ele aponta. Entretanto, a evicção de um dicionário
  `dirty` grava apenas o dicionário, mesmo que a página correspondente ainda esteja
  suja no cache; portanto, essa ordem é garantida **no fechamento**, não ao longo de
  toda a execução.
- Não há `fsync` no fechamento: `FileManager::sync()` existe, mas **não é chamado**.
  A durabilidade depende do cache do sistema operacional.

### 6.2 Duas execuções independentes

O diretório de dados é a única ligação entre execuções. Exemplo conceitual (após a
correção de 11.1):

```bash
# Execução 1: cria o diretório e grava dois pares
cat > /tmp/run1.jsonl <<'EOF'
{"id":1,"op":"put","key":10,"value":"alfa"}
{"id":2,"op":"put","key":20,"value":"beta"}
{"id":3,"op":"get","key":10}
EOF
./run.sh --data-dir ./data-demo --input /tmp/run1.jsonl --output /tmp/out1.jsonl
# /tmp/out1.jsonl:
# {"id":1,"status":"ok"}
# {"id":2,"status":"ok"}
# {"id":3,"status":"ok","value":"alfa"}

# Execução 2: mesmo --data-dir, processo novo
cat > /tmp/run2.jsonl <<'EOF'
{"id":4,"op":"get","key":10}
{"id":5,"op":"get","key":20}
{"id":6,"op":"delete","key":10}
EOF
./run.sh --data-dir ./data-demo --input /tmp/run2.jsonl --output /tmp/out2.jsonl
# /tmp/out2.jsonl:
# {"id":4,"status":"ok","value":"alfa"}
# {"id":5,"status":"ok","value":"beta"}
# {"id":6,"status":"ok"}
```

Na segunda execução, o cache começa vazio; `get(10)` carrega o dicionário e a página
do disco, exatamente como se tivessem sido criados naquela execução.

### 6.3 Encerramento normal × falha abrupta

- **Encerramento normal** (fim do arquivo de entrada, `close()` executado): os dados
  alterados são gravados e ficam disponíveis na próxima execução. Isso é o que a
  disciplina exige e o que os testes de persistência exercitam.
- **Falha abrupta** (kill, queda de energia, exceção não tratada): **não há garantia
  de recuperação**. Como não há WAL/journal, `fsync` por operação nem recuperação de
  estado parcial, é possível perder operações recentes, deixar páginas órfãs, deixar
  um dicionário apontando para página não gravada ou reutilizar um id cujo estado não
  foi persistido. O projeto não promete recuperação após crash.

---

## 7. Pré-requisitos e dependências

| Item | Necessidade |
| --- | --- |
| Sistema operacional | **Linux** (x86-64 é o ambiente de referência). O código usa `open`, `pread`, `pwrite`, `fallocate`, `fsync`, `fstat`, `unistd.h`, `fcntl.h` e `sys/stat.h`; **não compila no Windows nativo** |
| Compilador | `g++` com suporte a C++23 e a `std::expected`: **GCC 13 ou superior** |
| Shell | `bash` 4.4 ou superior (o `run.sh` usa `mapfile -d ''` e `set -euo pipefail`) |
| Utilitários | `find` e `sort` com suporte a `-print0`/`-z` (GNU findutils/coreutils) |
| Biblioteca JSON | Cabeçalho **nlohmann/json** (`<nlohmann/json.hpp>`), header-only. Não é vendorizado no repositório; precisa estar instalado |
| Build opcional | `make` (para o `makefile` alternativo) |
| Testes | Python 3 (para `tests/check_results.py`) |
| Sistema de arquivos | Preferencialmente com suporte a arquivos esparsos e `fallocate` com `PUNCH_HOLE` (ext4, XFS, tmpfs). Se o sistema não suportar, a remoção cai no fallback de zerar a região |
| Storage engines externos | Nenhum (SQLite, RocksDB, LevelDB etc. não são usados) |

Em Debian/Ubuntu, uma instalação típica:

```bash
sudo apt update
sudo apt install build-essential nlohmann-json3-dev python3
```

O `run.sh` não passa `-lnlohmann_json`: a biblioteca é usada apenas como header. Se o
pacote não estiver instalado, a compilação falha em `#include <nlohmann/json.hpp>`.

---

## 8. Como compilar e executar

### 8.1 Comando obrigatório

```bash
./run.sh --data-dir ./data --input ./input.jsonl --output ./output.jsonl
```

O `run.sh`:

1. exige `--data-dir` e cria o diretório com `mkdir -p`;
2. localiza todos os `src/**/*.cpp` com `find` e ordena;
3. compila com `g++ -std=c++23 -Wall -Wextra -Wpedantic -O2 -Iinclude`;
4. grava o binário em `bin/storage-engine`;
5. executa o binário com os mesmos argumentos (`exec`).

A compilação acontece **em toda execução** (não há cache incremental no `run.sh`). É
possível trocar o compilador com a variável `CXX`:

```bash
CXX=g++-13 ./run.sh --data-dir ./data --input ./input.jsonl --output ./output.jsonl
```

### 8.2 Argumentos

| Argumento | Obrigatório | Comportamento |
| --- | --- | --- |
| `--data-dir CAMINHO` | Sim | Diretório dos arquivos persistentes; criado se não existir |
| `--input CAMINHO` | Sim | Arquivo JSONL de operações; precisa existir |
| `--output CAMINHO` | Sim | Arquivo JSONL de respostas; é truncado no início. O diretório pai **não** é criado |

Os argumentos são lidos em pares (`--opção valor`), em qualquer ordem. Opção
desconhecida, valor vazio ou par incompleto fazem o programa imprimir a linha de uso
e sair com código `1`.

### 8.3 Saída e códigos de retorno

- As respostas vão **exclusivamente** para o arquivo `--output`, uma por linha.
- Mensagens de erro/diagnóstico vão para `stderr`.
- Código `0`: o workload terminou (mesmo que existam respostas `not_found`/`error`).
- Código `1`: uso inválido, falha ao abrir entrada/saída, erro de parsing no
  workload, falha fatal de I/O ou de estrutura, ou erro ao fechar o storage.

### 8.4 Exemplo com o workload versionado

O repositório inclui `data/input/workload.jsonl` e a saída correspondente em
`data/output/results.jsonl`. Para reproduzir, use um diretório de dados novo (o
resultado depende de começar vazio):

```bash
rm -rf ./data/demo
./run.sh --data-dir ./data/demo --input data/input/workload.jsonl --output /tmp/workload.out.jsonl
diff /tmp/workload.out.jsonl data/output/results.jsonl
```

Sem `diff` na saída, os arquivos são iguais.

### 8.5 Build alternativo com `make`

```bash
make            # compila para bin/storage-engine
make debug      # compila com -g -O0
make clean      # remove build/ e bin/
make info       # mostra caminhos e fontes
```

O `makefile` usa objetos intermediários em `build/obj` e dependências em `build/deps`.
Ele **não é usado pelo `run.sh`**. O alvo `make run` executa o binário sem argumentos
e, portanto, apenas imprime a mensagem de uso; para executar de verdade, passe os
três argumentos manualmente:

```bash
make
./bin/storage-engine --data-dir ./data --input ./input.jsonl --output ./output.jsonl
```

---

## 9. Formato de entrada e saída

### 9.1 Entrada (JSONL)

Cada linha deve ser um objeto JSON. Campos:

| Campo | Tipo | Obrigatoriedade |
| --- | --- | --- |
| `id` | inteiro não negativo (`uint64`) | Sempre |
| `op` | string | Sempre; `put`, `get` ou `delete` (minúsculas) |
| `key` | inteiro não negativo (`uint64`) | Obrigatório em `put`, `get`, `delete` |
| `value` | string | Obrigatório apenas em `put`; ignorado nas demais |

Campos extras são ignorados. Linhas em branco são puladas. O parser aceita números
JSON sem sinal até `2^64 - 1` (o `id` e a `key` são convertidos para `uint64`).

Exemplo real (`data/input/workload.jsonl`):

```jsonl
{"id":1,"op":"put","key":91,"value":"primeiro"}
{"id":2,"op":"get","key":91}
{"id":3,"op":"put","key":91,"value":"sobrescrito"}
{"id":4,"op":"get","key":91}
{"id":5,"op":"delete","key":91}
{"id":6,"op":"get","key":91}
{"id":7,"op":"get","key":999}
{"id":8,"op":"delete","key":999}
```

### 9.2 Saída (JSONL)

Cada operação reconhecida produz exatamente uma linha. O `id` é preservado.

| Campo | Quando aparece | Significado |
| --- | --- | --- |
| `id` | Sempre | Mesmo `id` da requisição |
| `status` | Sempre | `ok`, `not_found` ou `error` |
| `value` | `status = ok` em `get` | Valor recuperado |
| `error` | `status = error` | Código simbólico do erro ou `UNKNOWN_OPERATION: <op>` |

As chaves do objeto são serializadas em ordem alfabética pelo nlohmann/json
(`error`, `id`, `status`, `value`); a ordem não tem semântica e não afeta a
comparação por JSON.

Respostas correspondentes ao exemplo acima (saída real versionada em
`data/output/results.jsonl`):

```jsonl
{"id":1,"status":"ok"}
{"id":2,"status":"ok","value":"primeiro"}
{"id":3,"status":"ok"}
{"id":4,"status":"ok","value":"sobrescrito"}
{"id":5,"status":"ok"}
{"id":6,"status":"not_found"}
{"id":7,"status":"not_found"}
{"id":8,"status":"not_found"}
```

Observações:

- `put` e `delete` bem-sucedidos retornam apenas `ok`;
- `get` de chave inexistente e `delete` de chave inexistente retornam `not_found`;
- reinserir uma chave removida é permitido e retorna `ok`.

### 9.3 Operação desconhecida

Qualquer `op` diferente de `put`, `get` e `delete` (inclusive `verify`) produz uma
linha de erro e **não** interrompe o workload. Exemplo real capturado em
`data/output/troca_buffers_result.jsonl`, causado por três linhas com `"op":"delele"`
no workload:

```json
{"error":"UNKNOWN_OPERATION: delele","id":33,"status":"error"}
```

### 9.4 Erros estruturais

Erros previstos e não fatais viram resposta `error` com o nome simbólico do erro
(`Engine::Error`). Por exemplo, um valor maior que o registro máximo produz:

```json
{"error":"LARGE_RECORD","id":42,"status":"error"}
```

Os nomes vêm de `error_name()` em `include/error/failures.hpp` (por exemplo,
`LARGE_RECORD`, `DICTIONARY_FULL`).

### 9.5 Divergência em relação ao contrato da disciplina

A disciplina pede respostas de erro no formato:

```json
{"id":1,"status":"error","message":"..."}
```

A implementação usa o campo **`error`**, não `message`:

```json
{"error":"LARGE_RECORD","id":1,"status":"error"}
```

Isso está em `src/output.cpp` e foi confirmado nas saídas versionadas. Para aderir ao
contrato, é necessário trocar a chave `error` por `message` (ou emitir as duas).

### 9.6 Erros de parsing interrompem o lote

Diferentemente de uma operação desconhecida, uma linha malformada ou com campo
obrigatório ausente/tipo errado **aborta o workload**:

- o erro é reportado em `stderr` com o número da linha;
- as respostas já gravadas permanecem no arquivo;
- as operações seguintes não são processadas;
- o processo sai com código `1`;
- não há linha JSON de resposta para a linha inválida.

Exemplos que abortam: JSON inválido, `id` ausente/negativo, `op` não string, `key`
ausente/negativa em `put`/`get`/`delete`, `value` ausente ou não string em `put`.

---

## 10. Testes

### 10.1 Comparador

`tests/check_results.py` compara dois arquivos JSONL linha a linha, exigindo a mesma
quantidade de respostas e igualdade dos objetos (a ordem das chaves não importa):

```bash
python3 tests/check_results.py ESPERADO.jsonl RESULTADO.jsonl
```

Saída: `PASS: N respostas conferidas.` ou `FALHOU ...` com a linha divergente.

> Observação: a mensagem de uso do script menciona `scripts/check_results.py`, mas o
> arquivo está em `tests/`. É apenas um texto desatualizado.

### 10.2 Teste de persistência

O repositório contém dois workloads que devem ser executados **em sequência, com o
mesmo `--data-dir`**, e suas respostas esperadas:

- `tests/persistence-setup.jsonl` / `.expected.jsonl`: insere, consulta, sobrescreve,
  remove e consulta chave removida;
- `tests/persistence-restart.jsonl` / `.expected.jsonl`: em um processo novo, consulta
  os dados anteriores, reinsere a chave removida e consulta de novo.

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

**Estado atual:** esses dois testes não passam como estão versionados, por dois
motivos independentes:

1. o bloqueio de inicialização (11.1) impede a execução — como a primeira linha do
   setup é um `put`, o processo aborta antes de gravar qualquer resposta;
2. mesmo após a correção, as respostas esperadas incluem `{"status":"ok"}` para
   `verify`, mas a implementação responde `{"status":"error","error":"UNKNOWN_OPERATION: verify"}`
   (11.2). A divergência ocorre na linha 8 do setup e na linha 5 do restart.

### 10.3 Workloads de exemplo

Além dos testes de persistência, há três workloads em `data/input` com saídas
versionadas em `data/output`:

| Workload | Operações | `ok` | `not_found` | `error` | Objetivo |
| --- | --- | --- | --- | --- | --- |
| `workload.jsonl` | 8 | 5 | 3 | 0 | PUT/GET/DELETE básicos, sobrescrita e chave ausente |
| `split_paginas.jsonl` | 96 | 92 | 4 | 0 | 46 PUTs de 915 bytes em chaves 8.144–8.191, forçando splits no mesmo dicionário |
| `troca_buffers.jsonl` | 150 | 144 | 3 | 3 | 72 PUTs de 688–854 bytes em chaves 0–32.781, cobrindo 5 dicionários e 67 páginas; contém 3 linhas com `"op":"delele"` |

Para reproduzir um deles:

```bash
rm -rf /tmp/ed2-split
./run.sh --data-dir /tmp/ed2-split \
         --input data/input/split_paginas.jsonl \
         --output /tmp/split.out.jsonl
python3 tests/check_results.py data/output/split_paginas_result.jsonl /tmp/split.out.jsonl
```

As saídas versionadas foram confrontadas com um dicionário chave-valor de referência:
as 8, 96 e 150 respostas coincidem integralmente com a semântica esperada (incluindo
`not_found` e os três `UNKNOWN_OPERATION`). A reprodução em uma compilação de
verificação é descrita em 10.4.

### 10.4 Verificações executadas nesta revisão

O commit atual não inicializa (11.1). Para validar o restante do código, o projeto foi
copiado para um diretório temporário **fora do repositório**, recebeu somente a
correção de uma linha de 11.1 e foi compilado com GCC 16 em um ambiente POSIX de
compatibilidade (Cygwin), com um shim mínimo para `pread`, `pwrite` e `fallocate`
(chamadas que existem no Linux de referência, mas não nesse ambiente de teste).
Nenhum arquivo versionado foi alterado por esses testes.

| Verificação | Resultado obtido |
| --- | --- |
| Binário do commit, sem correção, com um PUT em diretório novo | exit `1`, saída vazia, `FILE_NOT_FOUND` em `stderr` |
| Binário do commit, sem correção, GET em diretório novo | exit `1`, `FILE_NOT_FOUND`; com arquivos vazios, `not_found` indevido |
| `run.sh` (com um wrapper de compilador) | criou o `--data-dir`, compilou e executou; 8 respostas gravadas |
| Três workloads versionados | respostas idênticas às de `data/output` na comparação JSON (8/8, 96/96, 150/150) |
| Persistência setup + restart (mesmo `--data-dir`) | respostas esperadas, exceto as duas linhas de `verify` |
| Valor de 8.166 bytes | PUT e GET com `ok` |
| Valor de 8.167 bytes | `{"error":"LARGE_RECORD",...}` e o workload continua (exit `0`) |
| Valor vazio | PUT `ok`; GET aborta com `INVALID_RECORD`, exit `1` |
| Dois valores de 5.000 bytes na mesma faixa | segundo PUT aborta com `INVALID_PAGE`, exit `1` |
| Chaves `0` e `2^44` (mesmos 60 bits indexados) | PUT/GET funcionam na mesma página |
| 16 chaves `i * 2^44` com 1.000 bytes | nono PUT aborta com `INVALID_MAPPING`, exit `1` |
| Linha sem `key` | aborta na linha 2, mantém a resposta anterior, exit `1` |
| `op` desconhecida (`foo`) | resposta `error` e o workload continua |
| 4.000 páginas (≈32 MiB, acima do cache de páginas) | 8.000 respostas corretas, incluindo GETs após evicção |
| 50 dicionários (acima do cache de dicionários) | 100 respostas corretas |
| Diretório de saída inexistente | exit `1` com mensagem em `stderr` |

Esses resultados confirmam a lógica descrita nas seções 3–6 e as limitações 11.4–11.6.
Eles não substituem a execução em Linux nativo nem eventuais testes oficiais da
disciplina.

### 10.5 O que os testes não cobrem

Não há testes automatizados para: valor vazio, valor no limite de 8.166 bytes, valor
maior que a página, chaves altas (bits superiores), workload malformado, remoção de
página vazia com dicionário, corrupção de arquivo, crash/restart abrupto ou
concorrência. As verificações de 10.4 foram feitas manualmente durante a revisão e não
foram adicionadas ao repositório.

---

## 11. Limitações conhecidas

### 11.1 Bloqueio atual: inicialização invertida

Em `src/storage.cpp`:

```cpp
std::expected<void, Error>
Storage::initialize(){
    if (!initialized)      // <-- guarda invertida
        return {};

    if (auto r = memory.initialize(); !r)
        return r;

    if (auto r = identifier.initialize(); !r){ ... }

    initialized = true;
    return {};
}
```

Como `initialized` começa em `false`, a função retorna sucesso **sem** chamar
`Memory::initialize()` nem `IdManager::initialize()`. Consequências confirmadas
executando uma compilação de verificação deste commit:

- `FileManager::initialize()` não cria `pages.db`/`indexes.db`;
- `IdManager` permanece não inicializado;
- em um diretório novo (sem os arquivos), o primeiro `PUT`/`GET`/`DELETE` falha com
  `FILE_NOT_FOUND`; se os arquivos existirem vazios, `GET`/`DELETE` chegam a responder
  `not_found` sem consultar dados e o `PUT` falha com `FILE_ERROR`;
- `main` trata o erro como fatal, imprime
  `Erro: Falha fatal na operação put: Falha ao executar put: FILE_NOT_FOUND`
  em `stderr` e sai com código `1`;
- o arquivo de saída é criado/truncado, mas fica vazio.

Correção necessária (não aplicada neste repositório, por restrição da tarefa):

```cpp
if (initialized)
    return {};
```

Depois da correção, a inicialização cria o diretório e os três arquivos e o motor
passa a executar o fluxo descrito nas seções 4–6. O commit anterior (`95716a9`)
continha um erro de compilação no mesmo trecho (`initalized` em vez de `initialized`);
a regressão foi introduzida na última atualização.

### 11.2 VERIFY não implementado

O requisito de `VERIFY` não está atendido. O enum existe, mas o parser não o produz e
não há chamada de verificação no `Storage`. As respostas esperadas dos testes de
persistência estão inconsistentes com o código.

### 11.3 Campo de erro divergente do contrato

O contrato pede `message`; a saída usa `error` (9.5). Ajuste necessário em
`src/output.cpp` (e nos testes que compararem respostas de erro).

### 11.4 Valor vazio quebra o GET

`PUT` com `"value": ""` é aceito: o registro tem 8 bytes (apenas a chave) e é
gravado. Porém `Page::read_record` rejeita `slot.size <= sizeof(uint64_t)` como
`INVALID_RECORD`. O `GET` dessa chave gera erro estrutural, o `main` aborta o lote e o
processo sai com código `1`; as operações seguintes não são processadas. Evite valores
vazios até que a validação seja corrigida (por exemplo, aceitar `size == 8` ou
rejeitar o PUT vazio com resposta de erro).

### 11.5 Valores grandes e páginas de um único registro

O limite por valor é 8.166 bytes; acima disso o PUT responde `LARGE_RECORD` e
continua. Contudo, valores acima de aproximadamente 4 KiB podem ocupar uma página
inteira sozinhos. Se uma nova inserção cair na mesma faixa e a página estiver cheia,
`Storage::put` tenta dividir uma página com `slot_count < 2`; `Page::split` devolve
`INVALID_PAGE`, que não é tratado como erro operacional, e o processo aborta sem
resposta JSON.

### 11.6 Limites do espaço de chaves: bits não indexados e arquivos esparsos

A chave é `uint64`, mas a decomposição usa apenas **60 bits**: 16 de bloco, 31 de
dicionário e 13 de chave relativa. Os bits 44–47 ficam de fora. Assim, chaves como
`0` e `2^44` produzem o mesmo `(block_id, dict_id, relative)`.

Enquanto os registros cabem em uma página, a convivência funciona, porque a página
armazena a chave completa e a busca é feita pela chave completa. Porém, ao encher a
página, o split tenta criar dois mappings com o mesmo `upper_bound`; 
`Dictionary::insert_mapping` rejeita o duplicado com `INVALID_MAPPING` e o processo
aborta. Isso foi confirmado com 16 chaves `i * 2^44` e valores de 1.000 bytes: o nono
`PUT` encerra a execução com `INVALID_MAPPING` (8 respostas gravadas). Portanto, o
espaço de chaves suportado é, na prática, de 60 bits, não de 64.

Além disso, o endereço do dicionário é
`(((key >> 48) << 31) | ((key >> 13) & (2^31-1))) * 81.922`. Chaves com bits altos
produzem offsets muito grandes:

- `key = 2^48` → bloco 1, dicionário 0 → offset ≈ 176 TB em `indexes.db`;
- valores próximos de `2^64` → offset acima de `2^63`, rejeitado por `valid_offset`
  (as gravações falham com `WRITE_ERROR`).

Como o arquivo é esparso, o tamanho lógico pode superar o máximo do sistema de
arquivos (por exemplo, 16 TiB no ext4 com blocos de 4 KiB), causando `WRITE_ERROR`
(frequentemente no fechamento, quando o dicionário é gravado). Na prática, o intervalo
de chaves suportado depende do sistema de arquivos; chaves uniformemente distribuídas
em 64 bits não são viáveis. Os workloads versionados usam chaves pequenas
(≤ 32.781).

### 11.7 Sem recuperação após crash

Não há WAL, journal, checksum, `fsync` por operação nem recuperação de estado parcial.
`FileManager::sync()` existe mas nunca é chamado. Uma queda abrupta pode perder
operações, deixar páginas órfãs ou mappings apontando para páginas ausentes. O
requisito da disciplina é persistência após encerramento normal, que é o que o código
tenta garantir.

### 11.8 Sem controle de concorrência

Não há lock de arquivo nem transações. Dois processos usando o mesmo `--data-dir`
simultaneamente podem corromper o estado. O modelo é um processo, operações
sequenciais.

### 11.9 Dependência de Linux/POSIX e endianness nativa

O código usa chamadas POSIX (`pread`, `pwrite`, `fallocate`, `fsync`, `O_CLOEXEC`) e
não compila no Windows nativo. Os arquivos gravam inteiros na endianness da máquina,
sem conversão; não são portáveis entre arquiteturas diferentes.

### 11.10 Cache fixo e LRU por busca linear

O orçamento é fixo em 30 MiB (90% páginas, 10% dicionários), sem configuração. A
escolha da vítima percorre todo o `unordered_map` com `std::min_element` a cada
evicção, o que é O(n) no número de objetos residentes. O número de páginas/dicionários
em memória depende de `sizeof` do compilador (aproximadamente 3,4 mil páginas e 38
dicionários; os testes de 10.4 com 4.000 páginas e 50 dicionários forçaram evicção).

### 11.11 Arquivos não encolhem

Páginas e dicionários removidos tentam liberar os blocos físicos por buraco esparso
(`FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE`); se o sistema de arquivos não suportar,
a região é zerada. Em nenhum caso o tamanho lógico dos arquivos diminui, e não há
compactação/truncamento. Com o fallback de zerar, os blocos físicos continuam
alocados.

### 11.12 `make run` não executa o workload

O alvo `make run` chama o binário sem argumentos, resultando apenas na mensagem de
uso. Use `run.sh` ou passe os três argumentos manualmente.

### 11.13 Checklist de correções antes da entrega

1. Corrigir a guarda de `Storage::initialize()` (11.1) — **bloqueante**.
2. Implementar `VERIFY` conforme o protocolo da disciplina ou remover as linhas de
   `verify` dos testes e assumir a ausência da operação (11.2).
3. Emitir o campo `message` nas respostas de erro, como pede o contrato (11.3).
4. Corrigir o tratamento de valor vazio (11.4).
5. Tratar `INVALID_PAGE`/`INVALID_MAPPING` como erro de operação, sem abortar o lote
   (11.5 e 11.6), ou impedir que essas situações ocorram.
6. Resolver ou documentar formalmente os 4 bits de chave não indexados (11.6).
7. Preencher os integrantes e a declaração de uso de IA (seção 12).
8. Reexecutar os testes de persistência e os três workloads em Linux após as
   correções.

---

## 12. Autoria e uso de IA

**Integrantes identificáveis no repositório:** `SRRenan-Souza` (Renan Souza), autor de
todos os commits, com e-mail `Renannrsouze@ufrrj.br`. Os demais integrantes do grupo e
suas contribuições **não estão documentados no repositório** e devem ser preenchidos
nesta seção antes da entrega (nome, matrícula e partes do trabalho).

**Uso de IA:** este README foi produzido com apoio de ferramentas de IA generativa
para leitura/análise do código, verificação do contrato de execução e redação. A
implementação e as decisões de arquitetura registradas no histórico Git são do grupo;
não há, no repositório, registro sobre o uso de IA na implementação. Recomenda-se que
o grupo revise este texto e ajuste a declaração de uso de IA conforme a política da
disciplina.
