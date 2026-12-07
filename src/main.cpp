#include <iostream>
#include <fstream>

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
            "Não foi possível abrir o arquivo de resultados: " +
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
                "Erro ao inicializar armazenamento: " +
                std::string(error_name(initialized.error()))
            );
            return 1;
        }


        // Processamento do workload.
        bool fatal_error = false;

        while (true){
            auto next = workload.next();

            if (!next){
                const auto& error = next.error();

                diagnostics.report(
                    "Erro no workload, linha " +
                    std::to_string(error.line) + ": " +
                    error.message
                );

                fatal_error = true;
                break;
            }

            // Fim do arquivo.
            if (!next.value().has_value())
                break;

            // Requisição de operação.
            Operation::Request request = std::move(*next.value());

            // Resultado comum para todas as operações.
            std::expected<void, Engine::Error> result;
            std::optional<std::string> value;

            // Execução das operações.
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

                case Operation::Type::VERIFY:
                    result = storage.verify();
                    break;

                // Operação inválida.
                case Operation::Type::INVALID:
                    // Operação desconhecida.
                    // Não executa nenhuma chamada ao Storage.
                    break;
            }

            // Avaliação dos resultados.
            auto processed = Operation::execute(
                request,
                std::move(result),
                std::move(value)
            );

            if (!processed){
                diagnostics.report(
                    "Falha fatal na operação " +
                    request.name + ": " +
                    processed.error().message
                );
                fatal_error = true;
                break;
            }

            // Escrita do resultado.
            auto written = output.write(*processed);

            if (!written){
                diagnostics.report(
                    "Erro ao escrever resultado da operação " +
                    std::to_string(request.id) + ": " +
                    written.error().message
                );
                fatal_error = true;
                break;
            }
        }

        // Encerramento do armazenamento.
        auto closed = storage.close();

        if (!closed){
            diagnostics.report(
                "Erro ao fechar armazenamento: " +
                std::string(error_name(closed.error()))
            );
            fatal_error = true;
        }

        // Encerramento do arquivo de resultados.
        results_file.close();

        if (!results_file){
            diagnostics.report(
                "Erro ao fechar o arquivo de resultados."
            );
            fatal_error = true;
        }
        return fatal_error ? 1 : 0;
    }
    
    catch (const std::exception& error){
        diagnostics.report_exception(error);
        return 1;
    }
}
