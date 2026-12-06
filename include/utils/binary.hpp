#pragma once

#include <cstddef>
#include <cstring>

namespace {

/*
 *  Leitura
 *  Recupera um valor tipado a partir de sua representação binária.
 *  Retorna o valor reconstruído em uma variável.
 */
template <typename T>
T load_value(const std::byte* source){
    T value{};
    std::memcpy(&value, source, sizeof(T));
    return value;
}


/*
 *  Leitura
 *  Armazena a representação binária de um valor em um buffer.
 *  Copia o valor informado para o endereço de destino.
 */
template <typename T>
void store_value(std::byte* destination, const T& value){
    std::memcpy(destination, &value, sizeof(T));
}


/*
 *  Busca
 *  Retorna a primeira posição cujo valor não é menor que a chave
 *  informada (limite inferior), utilizando busca binária.
 * 
 *  Utilizada para reordenação ou localização de dados.
 */
template <typename Key, typename KeyAt>
std::size_t lower_bound_index(std::size_t count, const Key& key, KeyAt key_at){
    std::size_t first = 0;

    while (count > 0){
        const std::size_t step = count / 2;
        const std::size_t middle = first + step;

        if (key_at(middle) < key){
            first = middle + 1;
            count -= step + 1;
        } else{
            count = step;
        }
    }

    return first;
}

}