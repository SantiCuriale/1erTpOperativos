#ifndef THREAD_KERNEL_H
#define THREAD_KERNEL_H

#include <pthread.h>
#include <commons/log.h>

typedef struct
{
    int puerto;
    t_log* logger;
    char* nombre;
} t_args_threads;

void* crear_atender_IO(void* args);

void* crear_atender_dispatch(void* args);

#endif