#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_set>

/*
 * Comandos da linha de comando
 * Define os modos de operação suportados pelo executável.
 */
enum class Command{
    RUN,
    VERIFY
};

/*
 * Argumentos
 * Armazena o comando selecionado e os caminhos de diretório de 
 * dados, arquivo de workload de entrada e arquivo de resultados.
 */
struct Arguments{
    Command command = Command::RUN;

    std::filesystem::path data_dir;
    std::filesystem::path input;
    std::filesystem::path output;
};

/*
 * Parser de argumentos
 * Interpreta '--data-dir', '--input' e '--output' (opcional no modo
 * RUN, derivando '<input>_result.jsonl') e o subcomando 'verify'.
 */
inline std::optional<Arguments>
parse_arguments(int argc, char* argv[]){

    // Argumentos do terminal ou script.
    Arguments args;

    int start = 1;

    // Comando de verificação de integridade.
    if (argc > 1 && std::string(argv[1]) == "verify"){
        args.command = Command::VERIFY;
        start = 2;
    }

    // Configurações adicionais de cada comando.
    std::unordered_set<std::string> provided;

    // Percorre os argumentos da entrada.
    for (int i = start; i < argc; i += 2){
        if (i + 1 >= argc)
            return std::nullopt;

        // Separação do marcador de opção e valor.
        const std::string option = argv[i];
        const std::string value  = argv[i + 1];

        if (value.empty() || value.starts_with("--"))
            return std::nullopt;

        // Verificação de comandos duplicados.
        if (!provided.insert(option).second)
            return std::nullopt;

        // Configuração do diretório de armazenamento.
        if (option == "--data-dir"){
            args.data_dir = value;
        }
        // Configuração dos diretórios de entrada e saída.
        else if (option == "--input" &&
                 args.command == Command::RUN){
            args.input = value;
        }
        else if (option == "--output" &&
                 args.command == Command::RUN){
            args.output = value;
        }
        else{
            return std::nullopt;
        }
    }

    // Verificação de diretórios vazios.
    if (args.data_dir.empty())
        return std::nullopt;

    if (args.command == Command::RUN){
        if (args.input.empty())
            return std::nullopt;

        // Criação de um diretório de saída, caso inexistente.
        if (args.output.empty()){
            args.output = args.input.parent_path() /
                          (args.input.stem().string() + "_result.jsonl");
        }
    }

    return args;
}