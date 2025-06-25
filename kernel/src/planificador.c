#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <semaphore.h>
#include <commons/collections/queue.h>
#include <commons/collections/dictionary.h>
#include <commons/log.h>
#include <commons/collections/list.h>
#include <string.h>
#include <unistd.h>
#include <sys/time.h>
#include <stdbool.h>
#include <threads_kernel.h>
#include "planificador.h"
#include <protocolo.h>
#include <socket_utils.h>
#include <op_code.h>
#include <planificador_largo_plazo.h>
#include <planificador_corto_plazo.h>

extern t_log* logger;
extern int tiempo_suspension;
extern int puerto_memoria;
extern char* ip_memoria;
extern t_list* lista_cpus;
extern t_dictionary* dispositivos_io;


// Estructura global para configuración del Kernel
extern t_kernel_config kernel_config;
extern t_contexto_kernel kernel_ctx;

// Colas
t_list* lista_new;
t_list* lista_ready;
t_queue* cola_exit;
t_queue* cola_susp_ready;
t_queue* cola_susp_blocked;

t_list* lista_global_procesos;

// Mutex
pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_exit = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_susp_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_susp_blocked = PTHREAD_MUTEX_INITIALIZER;

pthread_mutex_t mutex_procesos = PTHREAD_MUTEX_INITIALIZER;

// Semáforos
sem_t sem_procesos_new;
sem_t sem_procesos_ready;
sem_t sem_procesos_susp_ready;

extern pthread_mutex_t mutex_cpus;

static int next_pid = 0;

// Proceso actualmente en ejecución
static t_pcb* pcb_en_ejecucion = NULL;


void finalizar_proceso(t_pcb* pcb, int socket_memoria) {
    log_info(logger, "## (%d) - Finaliza el proceso", pcb->pid);

    log_info(logger, "## (%d) - Métricas de estado: NEW (%d)(%dms), READY (%d)(%dms), EXEC (%d)(%dms), BLOCKED (%d)(%dms), SUSP_BLOCKED (%d)(%dms), SUSP_READY (%d)(%dms), EXIT (%d)(%dms)",
             pcb->pid,
             pcb->cantidad_veces_en_estado[ESTADO_NEW], pcb->tiempo_en_milisegundos[ESTADO_NEW],
             pcb->cantidad_veces_en_estado[ESTADO_READY], pcb->tiempo_en_milisegundos[ESTADO_READY],
             pcb->cantidad_veces_en_estado[ESTADO_EXEC], pcb->tiempo_en_milisegundos[ESTADO_EXEC],
             pcb->cantidad_veces_en_estado[ESTADO_BLOCKED], pcb->tiempo_en_milisegundos[ESTADO_BLOCKED],
             pcb->cantidad_veces_en_estado[ESTADO_SUSP_BLOCKED], pcb->tiempo_en_milisegundos[ESTADO_SUSP_BLOCKED],
             pcb->cantidad_veces_en_estado[ESTADO_SUSP_READY], pcb->tiempo_en_milisegundos[ESTADO_SUSP_READY],
             pcb->cantidad_veces_en_estado[ESTADO_EXIT], pcb->tiempo_en_milisegundos[ESTADO_EXIT]);

    // Enviar FINALIZAR_PROCESO a Memoria y esperar confirmación (bloqueante por simplicidad)
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = FINALIZAR_PROCESO;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &pcb->pid, sizeof(int));

    void* stream = serializar_paquete(paquete, paquete->buffer->size + 2 * sizeof(int));
    send(socket_memoria, stream, paquete->buffer->size + 2 * sizeof(int), 0);
    log_info(logger, "[KERNEL → MEMORIA] FINALIZAR_PROCESO PID=%d", pcb->pid);

    // Esperar confirmación de Memoria (bloqueante)
    int cod_op = recibir_operacion(socket_memoria, logger);
    if (cod_op != CONFIRMACION) {
        log_error(logger, "[KERNEL] Error: Memoria no confirmó la finalización del proceso PID=%d", pcb->pid);
    } else {
        log_info(logger, "[KERNEL ← MEMORIA] Confirmación de finalización PID=%d", pcb->pid);
    }

    free(stream);
    eliminar_paquete(paquete);

    log_info(logger, "[KERNEL] Proceso PID=%d eliminado del sistema", pcb->pid);
    free(pcb);

    // Intentar inicializar procesos pendientes (SUSP_READY tiene prioridad)
    t_pcb* siguiente = NULL;

    pthread_mutex_lock(&mutex_susp_ready);
    if (!queue_is_empty(cola_susp_ready)) {
        siguiente = queue_pop(cola_susp_ready);
        pthread_mutex_unlock(&mutex_susp_ready);

        siguiente->estado = ESTADO_READY;
        pthread_mutex_lock(&mutex_ready);
        list_add(lista_ready, siguiente);
        pthread_mutex_unlock(&mutex_ready);

        log_info(logger, "## (%d) Pasa de SUSP_READY a READY", siguiente->pid);
        sem_post(&sem_procesos_ready);
        return;
    }
    pthread_mutex_unlock(&mutex_susp_ready);

    pthread_mutex_lock(&mutex_new);
    if (!list_is_empty(lista_new)) {
        t_pcb* siguiente = list_remove(lista_new, 0);
        pthread_mutex_unlock(&mutex_new);

        siguiente->estado = ESTADO_READY;
        pthread_mutex_lock(&mutex_ready);
        list_add(lista_ready, siguiente);
        pthread_mutex_unlock(&mutex_ready);

        log_info(logger, "## (%d) Pasa de NEW a READY", siguiente->pid);
        sem_post(&sem_procesos_ready);
        return;
    }
    pthread_mutex_unlock(&mutex_new);

}

void manejar_fin_io(int pid_finalizado) {
    pthread_mutex_lock(&mutex_susp_blocked);
    t_queue* temporal = queue_create();
    t_pcb* pcb_encontrado = NULL;

    while (!queue_is_empty(cola_susp_blocked)) {
        t_pcb* pcb = queue_pop(cola_susp_blocked);
        if (pcb->pid == pid_finalizado && !pcb_encontrado) {
            pcb_encontrado = pcb;
        } else {
            queue_push(temporal, pcb);
        }
    }
    while (!queue_is_empty(temporal)) {
        queue_push(cola_susp_blocked, queue_pop(temporal));
    }
    queue_destroy(temporal);
    pthread_mutex_unlock(&mutex_susp_blocked);

    if (pcb_encontrado) {
        pcb_encontrado->estado = ESTADO_SUSP_READY;
        pthread_mutex_lock(&mutex_susp_ready);
        queue_push(cola_susp_ready, pcb_encontrado);
        pthread_mutex_unlock(&mutex_susp_ready);

        log_info(logger, "## (%d) finalizó IO y pasa a SUSP_READY", pcb_encontrado->pid);
    } else {
        log_error(logger, "[KERNEL] No se encontró el proceso PID=%d en SUSP_BLOCKED", pid_finalizado);
    }
}



void iniciar_planificadores() {
    lista_new = list_create();
    lista_ready = list_create();
    cola_exit = queue_create();
    cola_susp_ready = queue_create();
    cola_susp_blocked = queue_create();

    sem_init(&sem_procesos_new, 0, 0);
    sem_init(&sem_procesos_ready, 0, 0);
    sem_init(&sem_procesos_susp_ready, 0, 0);

    log_info(logger, "voy a iniciar los planificadores");

    pthread_t hilo_plp, hilo_pcp;
    pthread_create(&hilo_plp, NULL, planificador_largo_plazo, NULL);
    pthread_detach(hilo_plp);
    
    pthread_create(&hilo_pcp, NULL, planificador_corto_plazo, NULL);
    pthread_detach(hilo_pcp);
}

void crear_proceso(int pid, int tamanio, char* ruta_archivo) {

    t_pcb* pcb = malloc(sizeof(t_pcb));
    pcb->pid = pid;
    pcb->tamanio = tamanio;
    pcb->program_counter = 0;
    pcb->estado = ESTADO_NEW;
    pcb->estimacion_rafaga = (double)kernel_config.estimacion_inicial;
    pcb->tiempo_inicio_exec = 0;
    pcb->path = strdup(ruta_archivo); 


    memset(pcb->cantidad_veces_en_estado, 0, sizeof(pcb->cantidad_veces_en_estado));
    memset(pcb->tiempo_en_milisegundos, 0, sizeof(pcb->tiempo_en_milisegundos));
    
    pthread_mutex_lock(&mutex_new);
    list_add(lista_new, pcb);
    pthread_mutex_unlock(&mutex_new);

    pthread_mutex_lock(&mutex_procesos);
    list_add(lista_global_procesos, pcb);
    pthread_mutex_unlock(&mutex_procesos);

    sem_post(&sem_procesos_new);
    log_info(logger, "Nuevo proceso creado: PID=%d TAM=%d", pid, tamanio);
}

void crear_proceso_con_pseudocodigo(char* path, int tamanio) {
    int pid = next_pid++;
    crear_proceso(pid, tamanio, path);
}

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

    *size = tam;
    return buffer;
}

t_pcb deserializar_pcb(void* buffer) {
    t_pcb pcb;
    int offset = 0;

    memcpy(&(pcb.pid), buffer + offset, sizeof(int)); offset += sizeof(int);
    memcpy(&(pcb.tamanio), buffer + offset, sizeof(int)); offset += sizeof(int);
    memcpy(&(pcb.program_counter), buffer + offset, sizeof(int)); offset += sizeof(int);
    memcpy(&(pcb.estado), buffer + offset, sizeof(estado_proceso_t));

    return pcb;
}

t_pcb* recibir_pcb(int socket_cpu, t_log* logger) {
    int size_buffer;
    void* buffer = recibir_buffer(&size_buffer, socket_cpu);
    if (!buffer) return NULL;

    t_pcb* pcb = malloc(sizeof(t_pcb));
    int offset = 0;
    memcpy(&(pcb->pid), buffer + offset, sizeof(int)); offset += sizeof(int);
    memcpy(&(pcb->tamanio), buffer + offset, sizeof(int)); offset += sizeof(int);
    memcpy(&(pcb->program_counter), buffer + offset, sizeof(int)); offset += sizeof(int);
    memcpy(&(pcb->estado), buffer + offset, sizeof(estado_proceso_t));

    log_info(logger, "Se recibió PCB PID=%d, TAM=%d, PC=%d, ESTADO=%d",
             pcb->pid, pcb->tamanio, pcb->program_counter, pcb->estado);

    free(buffer);
    return pcb;
}

void enviar_pcb(t_pcb* pcb, int socket, t_log* logger) {
    int size;
    void* buffer = serializar_pcb(pcb, &size);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = EJECUTAR_CONTEXTO;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = size;
    paquete->buffer->stream = buffer;

    void* a_enviar = serializar_paquete(paquete, size + 2 * sizeof(int));
    send(socket, a_enviar, size + 2 * sizeof(int), 0);

    log_info(logger, "KERNEL → CPU: Enviado PCB PID=%d", pcb->pid);

    free(a_enviar);
    eliminar_paquete(paquete);
}

t_pcb* buscar_pcb_por_pid(int pid_buscado) {
    pthread_mutex_lock(&mutex_procesos);
    for (int i = 0; i < list_size(lista_global_procesos); i++) {
        t_pcb* pcb = list_get(lista_global_procesos, i);
        if (pcb->pid == pid_buscado) {
            pthread_mutex_unlock(&mutex_procesos);
            return pcb;
        }
    }
    pthread_mutex_unlock(&mutex_procesos);
    return NULL; // no encontrado
}


void enviar_interrupcion_cpu(int socket_interrupt) {
    int signal = 1;
    send(socket_interrupt, &signal, sizeof(int), 0);
    log_info(logger, "[KERNEL → CPU] Interrupción enviada por SRT");
}




int timestamp_milisegundos(){
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)(tv.tv_sec * 1000 + tv.tv_usec / 1000);
}

bool comparar_por_tamanio(void* a, void* b) {
    t_pcb* pcb_a = (t_pcb*)a;
    t_pcb* pcb_b = (t_pcb*)b;
    return pcb_a->tamanio < pcb_b->tamanio;
}

bool comparar_estimaciones(void* a, void* b) {
    t_pcb* pcb_a = (t_pcb*)a;
    t_pcb* pcb_b = (t_pcb*)b;
    return pcb_a->estimacion_rafaga < pcb_b->estimacion_rafaga;
}

void* temporizador_suspension(void* arg) {
    t_pcb* pcb = (t_pcb*)arg;
    usleep(tiempo_suspension * 1000); // tiempo viene en milisegundos

    if (pcb->estado == ESTADO_BLOCKED) {
        pcb->estado = ESTADO_SUSP_BLOCKED;
        pthread_mutex_lock(&mutex_susp_blocked);
        queue_push(cola_susp_blocked, pcb);
        pthread_mutex_unlock(&mutex_susp_blocked);

        log_info(logger, "## (%d) Pasa de BLOCKED a SUSP_BLOCKED", pcb->pid);

        // FALTA: avisar a Memoria (sacar de RAM y pasar a SWAP)
        avisar_suspension_a_memoria(pcb);
    }

    return NULL;
}

void avisar_suspension_a_memoria(t_pcb* pcb) {
    int socket_memoria = crear_conexion(ip_memoria, puerto_memoria);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = SUSPENDER_PROCESO;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &(pcb->pid), sizeof(int));

    void* a_enviar = serializar_paquete(paquete, paquete->buffer->size + 2 * sizeof(int));
    send(socket_memoria, a_enviar, paquete->buffer->size + 2 * sizeof(int), 0);

    log_info(logger, "[KERNEL → MEMORIA] SUSPENDER_PROCESO PID=%d", pcb->pid);

    free(a_enviar);
    eliminar_paquete(paquete);
    liberar_conexion(socket_memoria);
}

t_cpu_conectada* seleccionar_cpu_libre() {
    pthread_mutex_lock(&mutex_cpus);
    for (int i = 0; i < list_size(lista_cpus); i++) {
        t_cpu_conectada* cpu = list_get(lista_cpus, i);
        if (cpu->libre && cpu->socket_dispatch != -1 && cpu->socket_interrupt != -1) {
            cpu->libre = false;
            pthread_mutex_unlock(&mutex_cpus);
            return cpu;
        }
    }
    pthread_mutex_unlock(&mutex_cpus);
    return NULL;
}

void marcar_cpu_libre(char* id_cpu) {
    pthread_mutex_lock(&mutex_cpus);
    for (int i = 0; i < list_size(lista_cpus); i++) {
        t_cpu_conectada* cpu = list_get(lista_cpus, i);
        if (strcmp(cpu->id_cpu, id_cpu) == 0) {
            cpu->libre = true;
            break;
        }
    }
    pthread_mutex_unlock(&mutex_cpus);
}
