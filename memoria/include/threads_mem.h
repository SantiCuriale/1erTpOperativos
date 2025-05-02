#ifndef THREADS_MEM_H
#define THREADS_MEM_H

#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>
#include <socket_utils.h>

typedef struct {
    t_log* logger;
    t_config* config;
    void* espacio_usuario;
    pthread_mutex_t lock_memoria;
} t_memoria;

typedef struct {
    int socket_cliente;
    t_log* logger;
} t_args_server;


void iniciar_servidor_memoria(t_log* logger, int puerto);
void* atender_cliente(void* args);

#endif