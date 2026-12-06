#pragma once

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>

namespace{

/*
 * Descritor do arquivo
 * Encapsula um descritor POSIX não copiável 
 * e fecha automaticamente na destruição.
 * 
 */
class Fd{
public:
    explicit Fd(int fd) : fd_(fd){}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd(){ if (fd_ >= 0) ::close(fd_); }

    bool ok() const{ return fd_ >= 0; }
    int  get() const{ return fd_; }

private:
    int fd_;
};


/*
 * Leitura Linux
 * Preenche o buffer com 'size' bytes iniciando em 'offset' via 'pread',
 * repetindo o captura em caso de interrupções do sistema.
 * 
 */
bool pread_all(int fd, std::byte* buffer, size_t size, uint64_t offset){

    while (size > 0){

        // Leitura dos bytes.
        ssize_t bytes = ::pread(
            fd, buffer, size, static_cast<off_t>(offset)
        );

        // Interrupção da leitura.
        if (bytes < 0){
            if (errno != EINTR)
                return false;
            bytes = 0;
        }

        // Falha inesperada.
        else if (bytes == 0){
            return false; 
        }

        // Contagem de bytes.
        buffer += bytes;
        size   -= static_cast<size_t>(bytes);
        offset += static_cast<uint64_t>(bytes);
    }

    return true;
}


/*
 * Escrita Linux
 * Escreve um buffer com 'size' bytes a partir de 'offset' via 'pwrite',
 * repetindo o captura em caso de interrupções do sistema.
 * 
 */
bool pwrite_all(
    int fd, const std::byte* buffer, size_t size, uint64_t offset){

    while (size > 0){

        // Escrita dos bytes.
        ssize_t bytes = ::pwrite(
            fd, buffer, size, static_cast<off_t>(offset)
        );

        // Interrupção da escrita.
        if (bytes < 0){
            if (errno != EINTR)
                return false;
            bytes = 0;
        }
        // Falha inesperada.
        else if (bytes == 0){
            return false;
        }

        // Contagem de bytes.
        buffer += bytes;
        size   -= static_cast<size_t>(bytes);
        offset += static_cast<uint64_t>(bytes);
    }

    return true;
}


/*
 * Nulidade Binária
 * Indica se todos os 'size' bytes a partir de 'data' possuem valor zero.
 * Retorna verdadeiro se a região for vazia ou inteiramente nula.
 */
bool is_all_zero(const std::byte* data, size_t size){
    return std::all_of(
        data, data + size,
        [](std::byte value){ return value == std::byte{0}; }
    );
}


/*
 * Preenchimento com zeros
 * Sobrescreve 'length' bytes a partir de 'offset' com zeros 
 * em blocos de até 4KB. Serve como fallback para sistemas 
 * de arquivos sem suporte à dados esparsos.
 * 
 */
bool zero_region(int fd, uint64_t offset, uint64_t length){
    static const std::array<std::byte, 4096> zeros{};

    while (length > 0){
        const size_t chunk = static_cast<size_t>(
            std::min<uint64_t>(length, zeros.size())
        );

        if (!pwrite_all(fd, zeros.data(), chunk, offset))
            return false;

        // Contagem dos segmentos.
        offset += chunk;
        length -= chunk;
    }

    return true;
}

} // Fd
