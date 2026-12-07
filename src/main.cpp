#include <fstream>
#include <iostream>
#include <string>
#include <utility>

#include "arch/storage.hpp"
#include "io/operation.hpp"
#include "io/workload.hpp"
#include "io/output.hpp"
#include "io/parser.hpp"

#include "error/diagnostics.hpp"
#include "error/failures.hpp"


int main(int argc, char* argv[]){
    auto arguments = parse_arguments(argc, argv);

    if (!arguments){
        std::cerr
            << "Uso: ./run.sh --data-dir CAMINHO "
            << "--input CAMINHO --output CAMINHO\n";
        return 1;
    }
    const auto& [directory, workload_path, results_path] = *arguments;

    // Diagnóstico de erros.
    Diagnostics::Reporter diagnostics;
    std::ofstream results_file(results_path, std::ios::trunc);

    if (!results_file){
        diagnostics.report(
            "MAIN: não foi possível abrir o arquivo de resultados: " +
            results_path
        );
        return 1;
    }

    try{
        // Arquitetura operacional.
        Workload::Reader workload(workload_path);
        Output::Writer   output(results_file);
        Engine::Storage  storage(directory);


        // Inicialização do armazenamento.
        auto initialized = storage.initialize();

        if (!initialized){
            diagnostics.report(
                "MAIN: erro ao inicializar armazenamento: " +
                Engine::error_message(initialized.error())
            );
            return 1;
        }


        // Processamento do workload.
        bool fatal_error = false;

        // Traduz Engine::Error para o estado da resposta.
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

        // Escrita de uma resposta; interrompe o lote se o arquivo falhar.
        auto write = [&](const Operation::Result& result){
            auto written = output.write(result);

            if (!written){
                diagnostics.report(
                    "OUTPUT: " + written.error().message
                );

                fatal_error = true;
                return false;
            }

            return true;
        };

        while (true){
            auto next = workload.next();

            if (!next){
                const auto& error = next.error();

                diagnostics.report(
                    "WORKLOAD: linha " +
                    std::to_string(error.line) + ": " +
                    (error.message.empty()
                        ? std::string("erro de leitura")
                        : error.message)
                );

                fatal_error = true;

                // Sem id não há como produzir a resposta da operação.
                if (!error.id)
                    break;

                Operation::Result result{
                    *error.id,
                    Operation::Status::ERROR,
                    std::nullopt,
                    "WORKLOAD: " +
                    (error.message.empty()
                        ? std::string("erro de leitura")
                        : error.message)
                };

                if (!write(result))
                    break;

                continue;
            }

            // Fim do arquivo.
            if (!next.value().has_value())
                break;

            // Requisição de operação.
            Operation::Request request = std::move(*next.value());

            Operation::Result result{
                request.id,
                Operation::Status::SUCCESS,
                std::nullopt,
                std::nullopt
            };

            try{
                // A main decide qual operação executar no Storage.
                switch (request.type){

                    case Operation::Type::PUT:{
                        auto stored = storage.put(
                            *request.key,
                            *request.value
                        );

                        if (!stored)
                            result = translate(request.id, stored.error());

                        break;
                    }

                    case Operation::Type::GET:{
                        auto read = storage.get(*request.key);

                        if (read)
                            result.value = std::move(read->value);
                        else
                            result = translate(request.id, read.error());

                        break;
                    }

                    case Operation::Type::DELETE:{
                        auto removed = storage.remove(*request.key);

                        if (!removed)
                            result = translate(request.id, removed.error());

                        break;
                    }

                    case Operation::Type::VERIFY:{
                        auto verified = storage.verify();

                        if (!verified)
                            result = translate(request.id, verified.error());

                        break;
                    }

                    case Operation::Type::INVALID:
                        result.status  = Operation::Status::ERROR;
                        result.message =
                            "OPERACAO: Operação desconhecida: " +
                            request.name;
                        break;
                }
            }
            catch (const std::exception& exception){
                const std::string detail =
                    exception.what()[0] == '\0'
                        ? "erro desconhecido"
                        : exception.what();

                result = Operation::Result{
                    request.id,
                    Operation::Status::ERROR,
                    std::nullopt,
                    "EXCECAO: " + detail
                };

                fatal_error = true;
            }
            catch (...){
                result = Operation::Result{
                    request.id,
                    Operation::Status::ERROR,
                    std::nullopt,
                    "EXCECAO: erro desconhecido"
                };

                fatal_error = true;
            }

            if (!write(result))
                break;
        }

        // Encerramento do armazenamento.
        auto closed = storage.close();

        if (!closed){
            diagnostics.report(
                "MAIN: erro ao fechar armazenamento: " +
                Engine::error_message(closed.error())
            );
            fatal_error = true;
        }

        // Encerramento do arquivo de resultados.
        results_file.close();

        if (!results_file){
            diagnostics.report(
                "OUTPUT: erro ao fechar o arquivo de resultados."
            );
            fatal_error = true;
        }

        return fatal_error ? 1 : 0;
    }

    catch (const std::exception& error){
        const std::string detail =
            error.what()[0] == '\0'
                ? "erro desconhecido"
                : error.what();

        diagnostics.report("MAIN: " + detail);
        return 1;
    }
    catch (...){
        diagnostics.report("MAIN: exceção desconhecida");
        return 1;
    }
}
