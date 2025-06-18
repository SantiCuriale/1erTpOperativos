#ifndef THREAD_KERNEL_H
#define THREAD_KERNEL_H

#include <pthread.h>
#include <commons/log.h>

typedef struct
{
    int socket_io;
    int socket_dispatch;
    int socket_interrupt;

    t_log* logger;

    pthread_mutex_t lock_io;
    pthread_mutex_t lock_dispatch;
    pthread_mutex_t lock_interrupt;
} t_contexto_kernel;

extern t_contexto_kernel kernel_ctx;

typedef struct {
    int puerto;
    const char* nombre;
    int* socket_destino; 
    pthread_mutex_t* lock;
    t_log* logger;
} t_args_escucha;

typedef struct {
    int estimacion_inicial;
    char* alfa;
    char* algoritmo_planificacion;
} t_kernel_config;

extern t_kernel_config kernel_config;

void* thread_escucha_io(void* args);
void* thread_dispatch_handler(void* args);
void* thread_escucha_modulo(void* args);
void iniciar_hilos_escucha(int puerto_io, int puerto_dispatch, int puerto_interrupt);
#endif