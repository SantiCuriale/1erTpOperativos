#ifndef CACHE_H
#define CACHE_H

#include <commons/log.h>
#include <stdbool.h>

typedef struct {
    int pid;
    int pagina;
    int marco;
    int timestamp;
} t_entrada_cache;

void iniciar_cache(int cantidad_entradas, char* algoritmo);

int consultar_cache(int pid, int pagina, bool* hit);

void agregar_a_cache(int pid, int pagina, int marco, t_log* logger);

bool misma_pid_cache(void* elem, void* pid_ptr);

void limpiar_cache_de_proceso(int pid, t_log* logger);

void destruir_cache();

//TODO ESTO HAY Q CAMBIARLO A FULL XQ ES UN COPY PASTE DE LA TLB Y HAY Q CAMBIARLO

#endif