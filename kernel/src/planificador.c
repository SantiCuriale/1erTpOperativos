#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <semaphore.h>
#include <commons/collections/queue.h>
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

extern t_log* logger;
extern int tiempo_suspension;
extern int socket_memoria;

// Estructura global para configuración del Kernel
extern t_kernel_config kernel_config;
extern t_contexto_kernel kernel_ctx;

// Colas
t_queue* cola_new;
t_list* lista_ready;
t_queue* cola_exit;
t_queue* cola_susp_ready;
t_queue* cola_susp_blocked;

// Mutex
pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_exit = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_susp_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_susp_blocked = PTHREAD_MUTEX_INITIALIZER;

// Semáforos
sem_t sem_procesos_new;
sem_t sem_procesos_ready;
sem_t sem_procesos_susp_ready;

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
    if (!queue_is_empty(cola_new)) {
        siguiente = queue_pop(cola_new);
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

bool comparar_por_tamanio(void* a, void* b) {
    t_pcb* pcb_a = (t_pcb*)a;
    t_pcb* pcb_b = (t_pcb*)b;
    return pcb_a->tamanio < pcb_b->tamanio;
}


bool comparar_estimaciones(void* a, void* b) {
    t_pcb* pcb_a = (t_pcb*)a;
    t_pcb* pcb_b = (t_pcb*)b;
    return pcb_a->estimacion_rafaga > pcb_b->estimacion_rafaga;
}

void* temporizador_suspension(void* arg) {
    t_pcb* pcb = (t_pcb*)arg;
    usleep(tiempo_suspension * 1000);

    if (pcb->estado == ESTADO_BLOCKED) {
        pcb->estado = ESTADO_SUSP_BLOCKED;
        pthread_mutex_lock(&mutex_susp_blocked);
        queue_push(cola_susp_blocked, pcb);
        pthread_mutex_unlock(&mutex_susp_blocked);
        log_info(logger, "## (%d) Pasa de BLOCKED a SUSP_BLOCKED", pcb->pid);
    }
    return NULL;
}


void iniciar_planificadores() {
    cola_new = queue_create();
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

void* planificador_largo_plazo(void* args) {
    log_info(logger, "buenas soy el planificador a largo plazo");

    // 1. Inicio bloqueado hasta que el usuario presione ENTER
    log_info(logger, "Presione ENTER para iniciar planificación...");
    getchar();

    while (1) {
        // 2. Prioridad a procesos en cola SUSP_READY antes que NEW
        if (!queue_is_empty(cola_susp_ready)) {
            pthread_mutex_lock(&mutex_susp_ready);
            t_pcb* pcb = queue_pop(cola_susp_ready);
            pthread_mutex_unlock(&mutex_susp_ready);

            pcb->estado = ESTADO_READY;
            pthread_mutex_lock(&mutex_ready);
            list_add(lista_ready, pcb);
            list_sort(lista_ready, comparar_estimaciones); // Ordena si algoritmo lo requiere
            pthread_mutex_unlock(&mutex_ready);

            sem_post(&sem_procesos_ready);
            continue;
        }

        // 3. Esperar un proceso nuevo en la cola NEW
        sem_wait(&sem_procesos_new);
        pthread_mutex_lock(&mutex_new);
        t_pcb* pcb = queue_pop(cola_new);
        pthread_mutex_unlock(&mutex_new);

        // 4. Intentar iniciar el proceso en Memoria
        log_info(logger, "[PLP] Intentando inicializar proceso PID=%d en Memoria", pcb->pid);
        t_proceso_arch* proceso = malloc(sizeof(t_proceso_arch));
        proceso->pid = pcb->pid;
        proceso->tamanio = pcb->tamanio;
        proceso->arch = strdup(pcb->path);

        enviar_proceso(proceso, socket_memoria, INICIAR_PROCESO);
        int cod_op = recibir_operacion(socket_memoria, logger);

        if (cod_op == RESPUESTA_OK) {
            // 5. Memoria aceptó: pasa a READY
            pcb->estado = ESTADO_READY;
            pthread_mutex_lock(&mutex_ready);
            list_add(lista_ready, pcb);
            list_sort(lista_ready, comparar_estimaciones); // Ordena si corresponde
            pthread_mutex_unlock(&mutex_ready);

            sem_post(&sem_procesos_ready);
        } else {
            // 6. Memoria rechazó: vuelve a NEW y se intentará luego
            pthread_mutex_lock(&mutex_new);
            queue_push(cola_new, pcb);
            pthread_mutex_unlock(&mutex_new);

            log_warning(logger, "## (%d) Memoria rechazó INIT_PROC. Se mantiene en NEW", pcb->pid);
            sleep(1); // Para evitar bucles de CPU alta
        }

        free(proceso->arch);
        free(proceso);
    }
    return NULL;
}


void* planificador_corto_plazo(void* args) {
    log_info(logger, "buenas soy el planificador a corto plazo");
    while (1) {
        sem_wait(&sem_procesos_ready);

        pthread_mutex_lock(&mutex_ready);

        if (strcmp(kernel_config.algoritmo_planificacion, "SJF") == 0) {
            list_sort(lista_ready, comparar_estimaciones);
            log_debug(logger, "READY ordenado por estimación (SJF)");
        } else if (strcmp(kernel_config.algoritmo_planificacion, "SRT") == 0) {
            list_sort(lista_ready, comparar_estimaciones);
            log_debug(logger, "READY ordenado por estimación (SRT)");
        } else if (strcmp(kernel_config.algoritmo_planificacion, "FIFO") == 0) {
            log_debug(logger, "READY sin ordenar (FIFO)");
            // No se ordena la lista
        }

        t_pcb* pcb = list_remove(lista_ready, 0);
        pthread_mutex_unlock(&mutex_ready);

        // Si hay otro proceso en ejecución y usamos SRT, evaluamos si hay desalojo
        if (strcmp(kernel_config.algoritmo_planificacion, "SRT") == 0 && pcb_en_ejecucion != NULL) {
            if (pcb->estimacion_rafaga < pcb_en_ejecucion->estimacion_rafaga) {
                log_info(logger, "## (%d) - Desalojado por algoritmo SJF/SRT", pcb_en_ejecucion->pid);
                enviar_interrupcion_cpu();
                pthread_mutex_lock(&mutex_ready);
                list_add(lista_ready, pcb_en_ejecucion);
                list_sort(lista_ready, comparar_estimaciones);
                pthread_mutex_unlock(&mutex_ready);
                pcb_en_ejecucion = pcb;
            } else {
                pthread_mutex_lock(&mutex_ready);
                list_add(lista_ready, pcb);
                pthread_mutex_unlock(&mutex_ready);
                sem_post(&sem_procesos_ready);
                continue;
            }
        } else {
            pcb_en_ejecucion = pcb;
        }

        pcb_en_ejecucion->estado = ESTADO_EXEC;
        pcb_en_ejecucion->tiempo_inicio_exec = timestamp_milisegundos();
        log_info(logger, "[PCP] Ejecutando proceso PID=%d", pcb_en_ejecucion->pid);

        enviar_pcb(pcb_en_ejecucion, kernel_ctx.socket_dispatch, logger);

        int cod_op = recibir_operacion(kernel_ctx.socket_dispatch, logger);
        if (cod_op == DEVOLVER_CONTEXTO) {
            log_info(logger, "recibi el DEVOLVER_CONTEXTO PAPUYUU");
            int tamanio;
            void* buffer_recibido = recibir_buffer(&tamanio, kernel_ctx.socket_dispatch);

            t_pcb* pcb_devuelto = malloc(sizeof(t_pcb));
            *pcb_devuelto = deserializar_pcb(buffer_recibido);
            free(buffer_recibido);

            int fin = timestamp_milisegundos();
            int rafaga_real = fin - pcb_devuelto->tiempo_inicio_exec;
            double alfa_real = atof(kernel_config.alfa);
            pcb_devuelto->estimacion_rafaga = alfa_real * rafaga_real + (1 - alfa_real) * pcb_devuelto->estimacion_rafaga;

            log_info(logger, "## (%d) Ráfaga real: %lu ms | Nueva estimación: %.2f ms",
                     pcb_devuelto->pid, rafaga_real, pcb_devuelto->estimacion_rafaga);

            pcb_devuelto->estado = ESTADO_EXIT;
            pthread_mutex_lock(&mutex_exit);
            queue_push(cola_exit, pcb_devuelto);
            pthread_mutex_unlock(&mutex_exit);

            pcb_en_ejecucion = NULL;
        }
    }
    return NULL;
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
    queue_push(cola_new, pcb);
    pthread_mutex_unlock(&mutex_new);

    sem_post(&sem_procesos_new);
    log_info(logger, "Nuevo proceso creado: PID=%d TAM=%d", pid, tamanio);
}

void crear_proceso_con_pseudocodigo(char* path, int tamanio) {
    log_info(logger, "el error esta antes del pid??");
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

void enviar_interrupcion_cpu() {
    int signal = 1;
    send(kernel_ctx.socket_interrupt, &signal, sizeof(int), 0);
    log_info(logger, "[KERNEL → CPU] Interrupción enviada por SRT");
}


int timestamp_milisegundos(){
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)(tv.tv_sec * 1000 + tv.tv_usec / 1000);
}