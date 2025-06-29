#ifndef THREADS_MEM_H
#define THREADS_MEM_H

#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>
#include <socket_utils.h>

// === Estructura usada para pasar args al hilo ===
typedef struct {
    int socket_cliente;
    t_log* logger;
} t_args_server;

// === Funciones principales ===
void iniciar_servidor_memoria(t_log* logger, int puerto);
void* atender_cliente(void* args);

// === Handlers auxiliares (deben implementarse si no están) ===
void manejar_read(int socket_cliente, t_log* logger);
void manejar_write(int socket_cliente, t_log* logger);
void manejar_leer_pagina_completa(int socket_cliente, t_log* logger);
void manejar_obtener_tabla_o_marco(int socket_cliente, t_log* logger);

void suspender_proceso(int socket_cliente, t_log* logger);
void desuspender_proceso(uint32_t pid, t_log* logger);
void finalizar_proceso(int socket_cliente, t_log* logger);
void dump_memoria(int socket_cliente, t_log* logger);

#endif