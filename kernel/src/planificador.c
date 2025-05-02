#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <semaphore.h>
#include <commons/collections/queue.h>
#include <commons/log.h>
#include <string.h>
#include <threads_kernel.h> // Estructuras globales y constantes del kernel
#include "planificador.h"
#include <unistd.h>
#include <netdb.h>
#include <threads_kernel.h>

extern t_log* logger;
extern t_contexto_kernel kernel_ctx;



// Estados

// Colas de planificación

// FIFO (colas simples)
t_queue* cola_new;
t_queue* cola_ready;
t_queue* cola_exit;

pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_exit = PTHREAD_MUTEX_INITIALIZER;

sem_t sem_procesos_new;
sem_t sem_procesos_ready;

// Planificador de Largo Plazo
void* planificador_largo_plazo(void* args) {
    while (1) {
        sem_wait(&sem_procesos_new);

        pthread_mutex_lock(&mutex_new);
        t_pcb* pcb = queue_pop(cola_new);
        pthread_mutex_unlock(&mutex_new);

        log_info(logger, "PLP: Admitiendo proceso PID=%d a READY", pcb->pid);

        pcb->estado = 1; // READY
        pthread_mutex_lock(&mutex_ready);
        queue_push(cola_ready, pcb);
        pthread_mutex_unlock(&mutex_ready);

        sem_post(&sem_procesos_ready);
    }
    return NULL;
}

// Planificador de Corto Plazo - FIFO
void* planificador_corto_plazo(void* args) { 
    while (1) { 
        sem_wait(&sem_procesos_ready);
        pthread_mutex_lock(&mutex_ready);
        t_pcb* pcb = queue_pop(cola_ready);
        pthread_mutex_unlock(&mutex_ready);

        log_info(logger, "PCP: Ejecutando proceso PID=%d", pcb->pid);

        pcb->estado = ESTADO_EXEC;

        // Enviar a CPU por socket_dispatch
        pthread_mutex_lock(&kernel_ctx.lock_dispatch);
        enviar_pcb(pcb, kernel_ctx.socket_dispatch, logger);
        t_pcb* pcb_devuelto = recibir_pcb(kernel_ctx.socket_dispatch, logger);
        pthread_mutex_unlock(&kernel_ctx.lock_dispatch);

        if (pcb_devuelto == NULL) {
            log_error(logger, "PCP: No se recibió PCB válido desde CPU");
            free(pcb);
            continue;
        }

        switch (pcb_devuelto->estado) {
            case ESTADO_EXIT:
                pthread_mutex_lock(&mutex_exit);
                queue_push(cola_exit, pcb_devuelto);
                pthread_mutex_unlock(&mutex_exit);
                log_info(logger, "PCP: Proceso PID=%d finalizado y movido a EXIT", pcb_devuelto->pid);
                break;

            case ESTADO_BLOCKED:
                log_info(logger, "PCP: Proceso PID=%d bloqueado (BLOCKED no implementado aún)", pcb_devuelto->pid);
                free(pcb_devuelto); // temporal
                break;

            case ESTADO_READY:
                pthread_mutex_lock(&mutex_ready);
                queue_push(cola_ready, pcb_devuelto);
                pthread_mutex_unlock(&mutex_ready);
                sem_post(&sem_procesos_ready);
                log_info(logger, "PCP: Proceso PID=%d reencolado en READY", pcb_devuelto->pid);
                break;

            default:
                log_warning(logger, "PCP: Estado desconocido del PCB PID=%d, liberado", pcb_devuelto->pid);
                free(pcb_devuelto);
                break;
        }

        free(pcb); // liberás el PCB original
    }
    return NULL;
}





// Crear proceso (desde KERNEL)
void crear_proceso(int pid, int tamanio){
    t_pcb* pcb = malloc(sizeof(t_pcb));
    pcb->pid = pid;
    pcb->tamanio = tamanio;
    pcb->program_counter = 0;
    pcb->estado = 0; // NEW

    pthread_mutex_lock(&mutex_new);
    queue_push(cola_new, pcb);
    pthread_mutex_unlock(&mutex_new);

    sem_post(&sem_procesos_new);

    log_info(logger, "Nuevo proceso creado PID=%d TAM=%d", pid, tamanio);
}

// Inicializar planificación FIFO
void iniciar_planificadores() {
    cola_new = queue_create();
    cola_ready = queue_create();
    cola_exit = queue_create();

    sem_init(&sem_procesos_new, 0, 0);
    sem_init(&sem_procesos_ready, 0, 0);

    pthread_t hilo_plp, hilo_pcp;
    pthread_create(&hilo_plp, NULL, planificador_largo_plazo, NULL);
    pthread_detach(hilo_plp);

    pthread_create(&hilo_pcp, NULL, planificador_corto_plazo, NULL);
    pthread_detach(hilo_pcp);
}

void enviar_pcb(t_pcb* pcb, int socket, t_log* logger) { 
    int size = sizeof(int) * 3 + sizeof(estado_proceso_t); 
    void* buffer = malloc(size); 
    int offset = 0;
    memcpy(buffer + offset, &pcb->pid, sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &pcb->tamanio, sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &pcb->program_counter, sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &pcb->estado, sizeof(estado_proceso_t));

    send(socket, buffer, size, 0);
    log_info(logger, "KERNEL → CPU: Enviado PCB PID=%d", pcb->pid);

    free(buffer);
}

t_pcb* recibir_pcb(int socket, t_log* logger) { 

    int size = sizeof(int) * 3 + sizeof(estado_proceso_t); 
    void* buffer = malloc(size); 
    int offset = 0;
    int recibido = recv(socket, buffer, size, MSG_WAITALL);

    if (recibido <= 0) {
        log_error(logger, "Error al recibir PCB desde CPU");
        free(buffer);
        return NULL;
    }

    t_pcb* pcb = malloc(sizeof(t_pcb));

    memcpy(&pcb->pid, buffer + offset, sizeof(int));
    offset += sizeof(int);
    memcpy(&pcb->tamanio, buffer + offset, sizeof(int));
    offset += sizeof(int);
    memcpy(&pcb->program_counter, buffer + offset, sizeof(int));
    offset += sizeof(int);
    memcpy(&pcb->estado, buffer + offset, sizeof(estado_proceso_t));

    free(buffer);

    log_info(logger, "KERNEL ← CPU: Recibido PCB PID=%d (estado=%d)", pcb->pid, pcb->estado);
    return pcb;
    
}