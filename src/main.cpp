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

std::string problem(const std::exception& error){
    return error.what()[0] == '\0'
        ? std::string("erro desconhecido")
        : std::string(error.what());
}

}

/*
- Ponto de entrada da aplicação
- Valida argumentos, inicializa o motor, executa o workload em JSONL
- (ou o comando verify) e encerra os arquivos e o armazenamento.
 */
int main(int argc, char* argv[]){

    auto arguments = parse_arguments(argc, argv);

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
        if (args.command == Command::RUN){
            std::error_code ec;

            if (args.input.empty() ||
                !std::filesystem::exists(args.input, ec) ||
                ec ||
                std::filesystem::is_directory(args.input, ec)){
                std::cerr
                    << "Arquivo de entrada indisponível: "
                    << args.input.string()
                    << '\n';

                return 1;
            }

            if (args.output.empty()){
                std::cerr
                    << "Arquivo de saída não informado.\n";

                return 1;
            }

            const std::filesystem::path output_dir =
                args.output.parent_path();

            if (!output_dir.empty())
                std::filesystem::create_directories(output_dir, ec);

            if (ec){
                std::cerr
                    << "Não foi possível criar o diretório de saída: "
                    << ec.message()
                    << '\n';

                return 1;
            }
        }

        // Inicialização do motor de armazenamento.
        Engine::Storage storage(args.data_dir);

        auto initialized = storage.initialize();

        if (!initialized){
            std::cerr
                << "Erro ao inicializar armazenamento: "
                << Engine::error_message(initialized.error())
                << '\n';

            return 1;
        }

        bool fatal_error = false;

        if (args.command == Command::VERIFY){
            auto verified = storage.verify();

            if (!verified){
                std::cerr
                    << "Falha na verificação do armazenamento: "
                    << Engine::error_message(verified.error())
                    << '\n';

                fatal_error = Engine::is_fatal(verified.error());
            }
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
                Output::Writer output(results_file);

                std::optional<Workload::Reader> workload;

                try{
                    workload.emplace(args.input);
                }
                catch (const std::exception& error){
                    std::cerr
                        << problem(error)
                        << '\n';

                    fatal_error = true;
                }

                if (workload){
                    // Traduz um erro para o estado da resposta.
                    auto translate = [&](uint64_t id, Engine::Error error){
                        if (Engine::is_fatal(error)){
                            fatal_error = true;

                            return Operation::Result{
                                id,
                                Operation::Status::ERROR,
                                std::nullopt,
                                Engine::error_message(error)
                            };
                        }

                        return Operation::Result{
                            id,
                            Operation::Status::NOT_FOUND,
                            std::nullopt,
                            std::nullopt
                        };
                    };

                    // Escrita de uma resposta.
                    auto write = [&](const Operation::Result& result){
                        auto written = output.write(result);

                        if (!written){
                            std::cerr
                                << written.error().message
                                << '\n';

                            fatal_error = true;
                            return false;
                        }

                        return true;
                    };

                    bool running = true;

                    while (running){
                        auto next = workload->next();

                        if (!next){
                            const auto& error = next.error();
                            const std::string message =
                                error.message.empty()
                                    ? std::string("Erro de leitura.")
                                    : error.message;

                            std::cerr
                                << "Erro na linha "
                                << error.line
                                << ": "
                                << message
                                << '\n';

                            fatal_error = true;

                            // Sem id Não há resposta possível.
                            if (!error.id){
                                running = false;
                                break;
                            }

                            Operation::Result result{
                                *error.id,
                                Operation::Status::ERROR,
                                std::nullopt,
                                message
                            };

                            if (!write(result))
                                running = false;
                            continue;
                        }

                        if (!next->has_value()){
                            running = false;
                            break;
                        }

                        Operation::Request request =
                            std::move(**next);

                        Operation::Result result{
                            request.id,
                            Operation::Status::SUCCESS,
                            std::nullopt,
                            std::nullopt
                        };

                        try{
                            // Seleção da operação a ser executada pelo armazenamento.
                            switch (request.type){

                                case Operation::Type::PUT:{
                                    auto stored = storage.put(
                                        *request.key,
                                        *request.value
                                    );

                                    if (!stored)
                                        result = translate(
                                            request.id,
                                            stored.error()
                                        );

                                    break;
                                }

                                case Operation::Type::GET:{
                                    auto read = storage.get(*request.key);

                                    if (read)
                                        result.value =
                                            std::move(read->value);
                                    else
                                        result = translate(
                                            request.id,
                                            read.error()
                                        );

                                    break;
                                }

                                case Operation::Type::DELETE:{
                                    auto removed =
                                        storage.remove(*request.key);

                                    if (!removed)
                                        result = translate(
                                            request.id,
                                            removed.error()
                                        );

                                    break;
                                }

                                case Operation::Type::VERIFY:{
                                    auto verified = storage.verify();

                                    if (!verified)
                                        result = translate(
                                            request.id,
                                            verified.error()
                                        );

                                    break;
                                }

                                case Operation::Type::INVALID:
                                    result.status  = Operation::Status::ERROR;
                                    result.message = "Operação desconhecida: " +
                                                      request.name;
                                    break;
                            }
                        }
                        catch (const std::exception& error){
                            result = Operation::Result{
                                request.id,
                                Operation::Status::ERROR,
                                std::nullopt,
                                problem(error)
                            };

                            fatal_error = true;
                        }
                        catch (...){
                            result = Operation::Result{
                                request.id,
                                Operation::Status::ERROR,
                                std::nullopt,
                                "Erro desconhecido."
                            };

                            fatal_error = true;
                        }

                        if (!write(result))
                            running = false;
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

        // Encerramento do armazenamento.
        auto closed = storage.close();

        if (!closed){
            std::cerr
                << "Erro ao fechar armazenamento: "
                << Engine::error_message(closed.error())
                << '\n';

            fatal_error = true;
        }

        return fatal_error ? 1 : 0;
    }
    catch (const std::exception& error){
        std::cerr
            << problem(error)
            << '\n';

        return 1;
    }
    catch (...){
        std::cerr
            << "Exceção desconhecida\n";

        return 1;
    }
}