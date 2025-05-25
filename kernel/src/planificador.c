#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <semaphore.h>
#include <commons/collections/queue.h>
#include <commons/log.h>
#include <string.h>
#include <unistd.h>
#include "threads_kernel.h"  // Estructuras globales y contexto del kernel
#include "planificador.h"
#include "protocolo.h"       // serialización del PCB
#include "socket_utils.h"
#include "op_code.h"

extern t_log* logger;

// Colas
t_queue* cola_new;
t_queue* cola_ready;
t_queue* cola_exit;

// Mutex
pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_exit = PTHREAD_MUTEX_INITIALIZER;

// Semáforos
sem_t sem_procesos_new;
sem_t sem_procesos_ready;

// Función auxiliar: serializar PCB
void* serializar_pcb(t_pcb* pcb, int* size) {
    int tam = sizeof(int) * 3 + sizeof(estado_proceso_t);
    void* buffer = malloc(tam);
    int offset = 0;

    memcpy(buffer + offset, &(pcb->pid), sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &(pcb->tamanio), sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &(pcb->program_counter), sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &(pcb->estado), sizeof(estado_proceso_t));
    offset += sizeof(estado_proceso_t);

    *size = tam;
    return buffer;
}

// Función auxiliar: deserializar PCB
t_pcb* deserializar_pcb(void* buffer) {
    t_pcb* pcb = malloc(sizeof(t_pcb));
    int offset = 0;

    memcpy(&(pcb->pid), buffer + offset, sizeof(int));
    offset += sizeof(int);
    memcpy(&(pcb->tamanio), buffer + offset, sizeof(int));
    offset += sizeof(int);
    memcpy(&(pcb->program_counter), buffer + offset, sizeof(int));
    offset += sizeof(int);
    memcpy(&(pcb->estado), buffer + offset, sizeof(estado_proceso_t));

    return pcb;
}

// Planificador de Largo Plazo (FIFO)
void* planificador_largo_plazo(void* args) {
    while (1) {
        sem_wait(&sem_procesos_new);

        pthread_mutex_lock(&mutex_new);
        t_pcb* pcb = queue_pop(cola_new);
        pthread_mutex_unlock(&mutex_new);

        log_info(logger, "[PLP] Admitiendo proceso PID=%d a READY", pcb->pid);

        pcb->estado = ESTADO_READY;
        pthread_mutex_lock(&mutex_ready);
        queue_push(cola_ready, pcb);
        pthread_mutex_unlock(&mutex_ready);

        sem_post(&sem_procesos_ready);
    }
    return NULL;
}

// Planificador de Corto Plazo: envía y recibe PCB con CPU
void* planificador_corto_plazo(void* args) {
    while (1) {
        sem_wait(&sem_procesos_ready);

        pthread_mutex_lock(&mutex_ready);
        t_pcb* pcb = queue_pop(cola_ready);
        pthread_mutex_unlock(&mutex_ready);

        log_info(logger, "[PCP] Ejecutando proceso PID=%d", pcb->pid);
        pcb->estado = ESTADO_EXEC;

        // Serializar y enviar PCB
        int size;
        void* buffer = serializar_pcb(pcb, &size);

        t_paquete* paquete = malloc(sizeof(t_paquete));
        paquete->codigo_operacion = EJECUTAR_CONTEXTO;
        paquete->buffer = malloc(sizeof(t_buffer));
        paquete->buffer->size = size;
        paquete->buffer->stream = buffer;

        void* a_enviar = serializar_paquete(paquete, size + 2*sizeof(int));
        send(kernel_ctx.socket_dispatch, a_enviar, size + 2*sizeof(int), 0);
        log_info(logger, "[PCP] PCB enviado a CPU por DISPATCH");

        free(a_enviar);
        eliminar_paquete(paquete);

        // Esperar devolución del contexto
        int cod_op = recibir_operacion(kernel_ctx.socket_dispatch, logger);
        if (cod_op == DEVOLVER_CONTEXTO) {
            int tamanio;
            void* buffer_recibido = recibir_buffer(&tamanio, kernel_ctx.socket_dispatch);
            t_pcb* pcb_devuelto = deserializar_pcb(buffer_recibido);
            log_info(logger, "[PCP] CPU devolvió PCB PID=%d PC=%d", pcb_devuelto->pid, pcb_devuelto->program_counter);
            free(buffer_recibido);

            // Por ahora, el proceso termina
            pcb_devuelto->estado = ESTADO_EXIT;
            pthread_mutex_lock(&mutex_exit);
            queue_push(cola_exit, pcb_devuelto);
            pthread_mutex_unlock(&mutex_exit);
        }
    }
    return NULL;
}

// Crear proceso desde consola o test
void crear_proceso(int pid, int tamanio) {
    t_pcb* pcb = malloc(sizeof(t_pcb));
    pcb->pid = pid;
    pcb->tamanio = tamanio;
    pcb->program_counter = 0;
    pcb->estado = ESTADO_NEW;

    pthread_mutex_lock(&mutex_new);
    queue_push(cola_new, pcb);
    pthread_mutex_unlock(&mutex_new);

    sem_post(&sem_procesos_new);
    log_info(logger, "Nuevo proceso creado: PID=%d TAM=%d", pid, tamanio);
}

// Inicializar planificadores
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

t_pcb* recibir_pcb(int socket_cpu, t_log* logger) {
    int size_buffer;
    void* buffer = recibir_buffer(&size_buffer, socket_cpu);

    if (buffer == NULL) {
        log_error(logger, "Error al recibir el buffer del PCB.");
        return NULL;
    }

    t_pcb* pcb = malloc(sizeof(t_pcb));
    int offset = 0;

    memcpy(&(pcb->pid), buffer + offset, sizeof(int));
    offset += sizeof(int);

    memcpy(&(pcb->tamanio), buffer + offset, sizeof(int));
    offset += sizeof(int);

    memcpy(&(pcb->program_counter), buffer + offset, sizeof(int));
    offset += sizeof(int);

    memcpy(&(pcb->estado), buffer + offset, sizeof(estado_proceso_t));
    offset += sizeof(estado_proceso_t);

    log_info(logger, "Se recibió PCB PID=%d, TAM=%d, PC=%d, ESTADO=%d",
             pcb->pid, pcb->tamanio, pcb->program_counter, pcb->estado);

    free(buffer);
    return pcb;
}
