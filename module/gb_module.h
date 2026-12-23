// Interface entre o grok-loader e um modulo recarregavel.
#pragma once
#include <stddef.h>

#define GB_EXPORT extern "C" __attribute__((visibility("default")))

struct GbRequest {
    const char* method;  // "GET" ou "POST" (sem corpo)
    const char* path;    // ex.: "/teste"
    const char* query;   // texto depois do ?
    char* out;           // escreva a resposta aqui
    size_t cap;          // tamanho de out
    size_t len;          // bytes escritos
    const char* type;    // Content-Type (padrao application/json)
};

GB_EXPORT void gb_log(const char* text);  // fornecido pelo carregador

// o modulo define:
//   gb_module_handle (obrigatorio): devolve o status HTTP, ou 0 se a rota nao e dele
//   gb_module_init   (opcional): devolve 0 se carregou bem
//   gb_module_exit   (opcional): pare aqui qualquer thread que o modulo criou
