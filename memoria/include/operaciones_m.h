#ifndef OPERACIONES_M_H
#define OPERACIONES_M_H

#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/collections/list.h>
#include <stdint.h>
#include <protocolo.h>
#include <op_code.h>
#include <socket_utils.h>

// === ESTRUCTURAS ===
typedef struct {
    int acc_tp;
    int inst_fetch;
    int lecturas;
    int escrituras;
    int swap_in;
    int swap_out;
} t_metricas;

typedef struct {
    int marco;
    bool presente;
    bool modificada;
    bool uso;
} t_pagina;

typedef struct {
    void** entradas;
    bool es_nivel_final;
} t_tabla_nivel;

typedef struct {
    int pid;
    int tamanio;
    t_tabla_nivel* tabla_1er_nivel;
    t_metricas* metricas;
    t_list* paginas; // NECESARIO si usás lista plana para suspensión
} t_proceso;

typedef struct {
    int pid;
    t_list* instrucciones; // lista de t_instruccion*
} t_script;

typedef struct {
    uint32_t pid;
    uint32_t nro_pagina;
    long offset;
} t_entrada_swap;

// === FUNCIONES ===
// Inicialización
void manejar_iniciar_proceso(int socket_cliente, t_log* logger);
t_proceso* buscar_proceso(int pid);
t_tabla_nivel* crear_tabla(int nivel_actual, int nivel_final, int entradas_por_tabla);
t_pagina* obtener_pagina(t_proceso* proceso, int nro_pagina);

// Memoria
void leer_memoria(int pid, int direccion_logica, void* destino, int tamanio, t_log* logger);
void escribir_memoria(int pid, int direccion_logica, void* origen, int tamanio, t_log* logger);

// Handshake
void handshake_memoria(t_log* logger, int socket_cliente, int tam_pagina, int entradas_por_tabla, int cant_niveles);

// Procesos
void manejar_fetch(int socket_cliente, t_log* logger);
void manejar_espacio_libre(int socket_cliente, t_log* logger);
void suspender_proceso(uint32_t pid, t_log* logger);
void desuspender_proceso(uint32_t pid, t_log* logger);
void finalizar_proceso(int socket_cliente, t_log* logger);

// Dump
void dump_memoria(uint32_t pid, t_log* logger);

// Parsing
t_instruccion* parsear_linea(char* linea, t_log* logger);

// Handlers de operaciones
void manejar_read(int socket_cliente, t_log* logger);
void manejar_write(int socket_cliente, t_log* logger);
void manejar_leer_pagina_completa(int socket_cliente, t_log* logger);
void manejar_obtener_tabla_o_marco(int socket_cliente, t_log* logger);

#endif
