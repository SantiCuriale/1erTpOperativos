#include "cache.h"
#include <commons/log.h>
#include <commons/collections/list.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>

static t_list* cache;
static int entradas_max_cache;
static char* algoritmo_cache;
static int contador_cache_global;

void iniciar_cache(int cantidad_entradas, char* algoritmo){

    cache = list_create();
    entradas_max_cache = cantidad_entradas;
    algoritmo_cache = strdup(algoritmo);
}


int consultar_cache(int pid, int pagina, bool* hit) {
    for (int i = 0; i < list_size(cache); i++) {
        t_entrada_cache* entrada = list_get(cache, i);
        if (entrada->pid == pid && entrada->pagina == pagina) {
            *hit = true;
            entrada->timestamp = contador_cache_global++;
            return entrada->marco;
        }
    }

    *hit = false;
    return -1;
}

void agregar_a_cache(int pid, int pagina, int marco, t_log* logger){
    t_entrada_cache* nueva = malloc(sizeof(t_entrada_cache));
    nueva->pid = pid;
    nueva->pagina = pagina;
    nueva->marco = marco;
    nueva->timestamp = contador_cache_global++;

    if (list_size(cache) >= entradas_max_cache) {
        int indice_reemplazo = 0;

        if (strcmp(algoritmo_cache, "LRU") == 0) {
            int min_ts = ((t_entrada_cache*)list_get(cache, 0))->timestamp;
            for (int i = 1; i < list_size(cache); i++) {
                t_entrada_cache* e = list_get(cache, i);
                if (e->timestamp < min_ts) {
                    min_ts = e->timestamp;
                    indice_reemplazo = i;
                }
            }
        } else if (strcmp(algoritmo_cache, "FIFO") == 0) {
            indice_reemplazo = 0;
        }

        t_entrada_cache* viejo = list_remove(cache, indice_reemplazo);
        free(viejo);
    }

    list_add(cache, nueva);
    if (logger) {
        log_info(logger, "CACHE: PID=%d - Página=%d - Marco=%d agregado", pid, pagina, marco);
    }    
}

bool misma_pid_cache(void* elem, void* pid_ptr) {
    t_entrada_cache* e = (t_entrada_cache*)elem;
    int pid = *(int*)pid_ptr;
    return e->pid == pid;
}

void limpiar_cache_de_proceso(int pid, t_log* logger) {
    list_remove_and_destroy_all_by_condition(cache, misma_pid_cache, &pid);
    log_info(logger, "CACHE: entradas de PID %d eliminadas", pid);
}

void destruir_cache() {
    list_destroy_and_destroy_elements(cache, free);
}


//TODO ESTO HAY Q CAMBIARLO XQ ES UN COPY PASTE DE LA TLB Y LA CACHE SE MANEJA (parecido) PERO DISTINTO