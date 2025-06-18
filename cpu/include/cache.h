#ifndef CACHE_H
#define CACHE_H

#include <commons/log.h>
#include <stdbool.h>

typedef struct {
    int pid;
    int pagina;
    void* contenido;
    bool modificado;
    bool uso;
} t_entrada_cache;

//Iniciar Cache
void iniciar_cache(int cantidad_entradas, char* algoritmo);

//Acceso a cache
t_entrada_cache* buscar_entrada_cache(int pid, int pagina);
void* leer_de_cache(int pid, int pagina, bool* hit);
void escribir_en_cache(int pid, int pagina, void* datos, t_log* logger, int socket_memoria);
int seleccionar_victima();

//Limpiar cache del proceso
bool misma_pid_cache(void* elem, void* pid_ptr);
void limpiar_cache_de_proceso(int pid, t_log* logger, int socket_memoria);
void destruir_cache();


int traducir_direccion_logica(int pid, int pagina); // a  borrar

//TODO ESTO HAY Q CAMBIARLO A FULL XQ ES UN COPY PASTE DE LA TLB Y HAY Q CAMBIARLO

#endif