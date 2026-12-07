
#include <expected>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "arch/storage.hpp"
#include "io/operation.hpp"
#include "io/workload.hpp"
#include "io/output.hpp"
#include "io/parser.hpp"
#include "error/failures.hpp"

namespace{

/*
 * Despacho de operação
 * Envia uma requisição lida do workload para o motor.
 */
std::expected<Operation::Result, Operation::Failure>
dispatch_operation(
    Engine::Storage& storage,
    const Operation::Request& request
){
    std::expected<void, Engine::Error> result;
    std::optional<std::string> value;

    switch (request.type){

        // Inserção de registro.
        case Operation::Type::PUT:
            result = storage.put(
                *request.key,
                *request.value
            );
            break;

        // Recuperação de registro.
        case Operation::Type::GET:{
            auto read = storage.get(*request.key);

            if (read)
                value = std::move(read->value);
            else
                result = std::unexpected(read.error());

            break;
        }

        // Exclusão de registro.
        case Operation::Type::DELETE:
            result = storage.remove(*request.key);
            break;

        // Verificação de integridade.
        case Operation::Type::VERIFY:
            result = storage.verify();
            break;

        // Operação inválida.
        case Operation::Type::INVALID:
            return std::unexpected(Operation::Failure{
                "Operação inválida.",
                true
            });
    }

    return Operation::execute(
        request,
        std::move(result),
        std::move(value)
    );
}

}


/*
 * Ponto de entrada da aplicação
 * Valida argumentos, inicializa o motor, executa 'verify' ou o
 * workload em JSONL e encerra arquivos e armazenamento com segurança.
 */
int main(int argc, char* argv[]){

    auto arguments = parse_arguments(argc, argv);

    // Comandos disponíveis.
    if (!arguments){
        std::cerr
            << "Comandos:\n"
            << "  ./run.sh --data-dir CAMINHO "
            << "--input CAMINHO [--output CAMINHO]\n"
            << "  ./bin/storage-engine verify "
            << "--data-dir CAMINHO\n";

        return 1;
    }

    const Arguments& args = *arguments;

    try{

        // Inicialização do motor de armazenamento.
        Engine::Storage storage(args.data_dir);

        auto initialized = storage.initialize();

        if (!initialized){
            std::cerr
                << "Erro ao inicializar armazenamento: "
                << Engine::describe(initialized.error())
                << '\n';

            return 1;
        }

        bool fatal_error = false;

        if (args.command == Command::VERIFY){

            auto verified = storage.verify();

            if (!verified){
                const auto error = verified.error();

                std::cerr
                    << "Falha na verificação do armazenamento: "
                    << Engine::describe(error)
                    << '\n';

                fatal_error = Engine::is_fatal(error);
            }
        }
        else{

            std::error_code ec;

            const std::filesystem::path output_dir =
                args.output.parent_path();

            if (!output_dir.empty())
                std::filesystem::create_directories(output_dir, ec);

            if (ec){
                std::cerr
                    << "Não foi possível criar o diretório de saída: "
                    << ec.message()
                    << '\n';

                fatal_error = true;
            }
            else{

                std::ofstream results_file(
                    args.output,
                    std::ios::out | std::ios::trunc
                );

                if (!results_file){
                    std::cerr
                        << "Não foi possível abrir o arquivo de resultados: "
                        << args.output.string()
                        << '\n';

                    fatal_error = true;
                }
                else{

                    Workload::Reader workload(args.input);
                    Output::Writer output(results_file);

                    bool running = true;

                    while (running){

                        auto next = workload.next();

                        if (!next){
                            const auto& error = next.error();

                            std::cerr
                                << error.message
                                << '\n';

                            fatal_error = true;
                            running = false;
                        }
                        else if (!next->has_value()){
                            running = false;
                        }
                        else{

                            Operation::Request request =
                                std::move(**next);

                            auto processed = dispatch_operation(
                                storage,
                                request
                            );

                            if (!processed){
                                std::cerr
                                    << "Falha na operação "
                                    << request.name
                                    << ": "
                                    << processed.error().message
                                    << '\n';

                                fatal_error = processed.error().fatal;
                                running = false;
                            }
                            else{

                                auto written = output.write(*processed);

                                if (!written){
                                    std::cerr
                                        << "Erro ao escrever resultado da operação "
                                        << request.id
                                        << ": "
                                        << written.error().message
                                        << '\n';

                                    fatal_error = true;
                                    running = false;
                                }
                            }
                        }
                    }

                    results_file.close();

                    if (!results_file){
                        std::cerr
                            << "Erro ao fechar o arquivo de resultados: "
                            << args.output.string()
                            << '\n';

                        fatal_error = true;
                    }
                }
            }
        }

        // Encerramento do armazenamento.
        auto closed = storage.close();

        if (!closed){
            std::cerr
                << "Erro ao fechar armazenamento: "
                << Engine::describe(closed.error())
                << '\n';

            fatal_error = true;
        }

        return fatal_error ? 1 : 0;
    }
    catch (const std::exception& error){
        std::cerr
            << "Exceção desconhecida: "
            << '\n';

        return 1;
    }
}
