#ifndef PLANIFICADOR_H
#define PLANIFICADOR_H

#include <commons/collections/queue.h>
#include <commons/log.h>

// Estados posibles del proceso
typedef enum {
    ESTADO_NEW,
    ESTADO_READY,
    ESTADO_EXEC,
    ESTADO_BLOCKED,
    ESTADO_EXIT
} estado_proceso_t;

// Estructura PCB
typedef struct {
    int pid;
    int tamanio;
    int program_counter;
    estado_proceso_t estado;
} t_pcb;

// Funciones públicas
t_pcb deserializar_pcb(void* buffer);
void* serializar_pcb(t_pcb* pcb, int* size);
void crear_proceso(int pid, int tamanio);
void iniciar_planificadores();
void enviar_pcb(t_pcb* pcb, int socket, t_log* logger);
t_pcb* recibir_pcb(int socket, t_log* logger);
t_pcb* recibir_pcb(int socket_cpu, t_log* logger);

#endif // PLANIFICADOR_H
