#include <iostream>
#include <string>
#include "interface.hpp"


/*
 *  Programa Principal
 *
 *  Interpreta os argumentos recebidos pela linha de comando, valida a
 *  estrutura de cada operação e encaminha a execução para a função
 *  correspondente da interface.
 *
 *  Comandos:
 *  - init: inicializa a estrutura de armazenamento.
 *  - run: executa as operações definidas no arquivo de entrada e grava
 *    os resultados no arquivo de saída.
 *  - verify: verifica a integridade dos dados armazenados.
 *  - describe: apresenta informações sobre a implementação do mecanismo.
 * 
 */
int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Erro: comando não informado.\n";
        return 1;
    }

    const std::string command = argv[1];

    if (command == "init") {
        if (argc != 4 || std::string(argv[2]) != "--data-dir") {
            std::cerr << "Uso: engine init --data-dir <diretorio>\n";
            return 1;
        }
        return init(argv[3]);
    }

    if (command == "run") {
        if (argc != 8 ||
            std::string(argv[2]) != "--data-dir" ||
            std::string(argv[4]) != "--input" ||
            std::string(argv[6]) != "--output") {
            std::cerr << "Uso: engine run --data-dir <diretorio>"
                      << " --input <entrada> --output <saida>\n";
            return 1;
        }
        return run(argv[3], argv[5], argv[7]);
    }

    if (command == "verify") {
        if (argc != 4 || std::string(argv[2]) != "--data-dir") {
            std::cerr << "Uso: engine verify --data-dir <diretorio>\n";
            return 1;
        }
        return verify(argv[3]);
    }

    if (command == "describe") {
        if (argc != 2) {
            std::cerr << "Uso: engine describe\n";
            return 1;
        }
        return describe();
    }

    std::cerr << "Erro: comando desconhecido: " << command << '\n';
    return 1;
}