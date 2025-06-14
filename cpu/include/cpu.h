#ifndef CPU_H
#define CPU_H

#include <stdbool.h>
#include <commons/log.h>

typedef enum {
    ESTADO_NEW,
    ESTADO_READY,
    ESTADO_EXEC,
    ESTADO_BLOCKED,
    ESTADO_EXIT
} estado_proceso_t;

typedef struct {
    int pid;
    int tamanio;
    int program_counter;
    estado_proceso_t estado;
} t_pcb;

t_pcb deserializar_pcb(void* buffer);

void* serializar_pcb(t_pcb* pcb, int* size);

t_pcb recibir_pcb(int socket_dispatch, t_log* logger);

void enviar_pcb(t_pcb* pcb, int socket_dispatch, t_log* logger);

int fetch(int socket_memoria, int program_counter, t_log* logger, t_pcb* pcb);

void decode_and_execute(int cod_op, int socket_memoria,int socket_kernel , t_log* logger, t_pcb* pcb);

int traducir_direccion_logica_completa(int direccion_logica, t_log* logger, t_pcb* pcb, int socket);


#endif