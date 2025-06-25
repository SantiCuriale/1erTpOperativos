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
#include <planificador.h>
#include <protocolo.h>
#include <socket_utils.h>
#include <op_code.h>
#include "planificador_corto_plazo.h"

// Globals
extern t_log* logger;
extern int tiempo_suspension;
extern int socket_memoria;

// Estructura global para configuración del Kernel
extern t_kernel_config kernel_config;
extern t_contexto_kernel kernel_ctx;

// Colas
extern t_list* cola_new;
extern t_list* lista_ready;
extern t_queue* cola_exit;
extern t_queue* cola_susp_ready;
extern t_queue* cola_susp_blocked;

// Mutex
extern pthread_mutex_t mutex_new;
extern pthread_mutex_t mutex_ready;
extern pthread_mutex_t mutex_exit;
extern pthread_mutex_t mutex_susp_ready;
extern pthread_mutex_t mutex_susp_blocked;

// Semáforos
extern sem_t sem_procesos_new;
extern sem_t sem_procesos_ready;
extern sem_t sem_procesos_susp_ready;

// Proceso actualmente en ejecución
static t_pcb* pcb_en_ejecucion = NULL;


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
                log_info(logger, "## (%d) - Desalojado por algoritmo SRT", pcb_en_ejecucion->pid);
                enviar_interrupcion_cpu(kernel_ctx.socket_interrupt);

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

        t_cpu_conectada* cpu_destino = seleccionar_cpu_libre();
        if (cpu_destino == NULL) {
            log_warning(logger, "[PCP] No hay CPUs libres, reintentando...");
            pthread_mutex_lock(&mutex_ready);
            list_add(lista_ready, pcb_en_ejecucion); // lo volvés a ready
            pthread_mutex_unlock(&mutex_ready);
            sem_post(&sem_procesos_ready);
            continue;
        }

        pcb_en_ejecucion->estado = ESTADO_EXEC;
        pcb_en_ejecucion->tiempo_inicio_exec = timestamp_milisegundos();

        log_info(logger, "[PCP] Ejecutando proceso PID=%d en CPU=%s", pcb_en_ejecucion->pid, cpu_destino->id_cpu);

        // Enviás el PCB al dispatch de la CPU seleccionada
        enviar_pcb(pcb_en_ejecucion, cpu_destino->socket_dispatch, logger);

        // Guardás referencia si querés usarla después
        t_cpu_conectada* cpu_usada = cpu_destino;

        int cod_op = recibir_operacion(cpu_usada->socket_dispatch, logger);
    }
    return NULL;
}