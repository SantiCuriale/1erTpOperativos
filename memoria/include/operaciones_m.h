#ifndef OPERACIONES_M_H
#define OPERACIONES_M_H

#include <pthread.h>
#include <protocolo.h>
#include <op_code.h>
#include <commons/log.h>
#include <commons/config.h>
#include <socket_utils.h>

t_list* crear_mock_list();

typedef struct {
    int acc_tp;
    int inst_fetch;
    int lecturas;
    int escrituras;
    int swap_in;
    int swap_out;
} t_metricas;
typedef struct {
    int marco;         // número de marco (si está presente)
    bool presente;     // está en memoria o en swap
    bool modificada;   // fue escrita (para CLOCK-M)
    bool uso;          // usado recientemente (CLOCK)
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
} t_proceso;

// Swap 

typedef struct {
    uint32_t pid;
    uint32_t nro_pagina;
    long offset;  // offset en bytes dentro del archivo swapfile.bin
} t_entrada_swap;

typedef struct {
    int pid;
    t_list* instrucciones; // lista de char*
} t_script;




void manejar_iniciar_proceso(int socket_cliente, t_log* logger);
void manejar_espacio_libre(int socket_cliente, t_log* logger);
void manejar_fetch(int socket_cliente, t_log* logger);
t_proceso* buscar_proceso(int pid);
void leer_memoria(int pid, int direccion_logica, void* destino, int tamanio, t_log* logger);
void escribir_memoria(int pid, int direccion_logica, void* origen, int tamanio, t_log* logger);
void handshake_memoria(t_log* logger, int socket_cliente, int tam_pagina, int entradas_por_tabla, int cant_niveles);

void dump_memoria(uint32_t pid, t_log* logger);
void finalizar_proceso(int socket_cliente, t_log* logger);
void desuspender_proceso(uint32_t pid, t_log* logger);
void suspender_proceso(uint32_t pid, t_log* logger);

t_instruccion* parsear_linea(char* linea, t_log* logger);

#endif