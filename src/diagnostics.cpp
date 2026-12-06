#include <sstream>

#include "error/diagnostics.hpp"

namespace Diagnostics{

Reporter::Reporter(std::ostream& stream)
    : stream(stream){}

void Reporter::report(
    const std::string& message,
    const Context& context
){
    std::ostringstream output;

    output << "Erro";

    if (!context.file.empty())
        output << " [" << context.file << ']';

    if (context.line)
        output << " [linha " << *context.line << ']';

    if (context.id)
        output << " [id " << *context.id << ']';

    if (context.operation)
        output << " [operação " << *context.operation << ']';

    output << ": " << message << '\n';

    stream << output.str();
    stream.flush();
}

void Reporter::report_exception(
    const std::exception& exception,
    const Context& context
){
    report(
        "Exceção: " + std::string(exception.what()),
        context
    );
}

}
