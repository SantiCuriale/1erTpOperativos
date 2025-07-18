#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <semaphore.h>
#include <commons/collections/queue.h>
#include <commons/log.h>
#include <commons/collections/list.h>
#include <commons/collections/dictionary.h>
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
extern char* ingreso_ready;
extern char* algoritmo_planificacion;
extern float alfa;
extern int estimacion_inicial;

// Colas
extern t_list* cola_new;
extern t_list* lista_ready;
extern t_queue* cola_susp_ready;
extern t_queue* cola_susp_blocked;

// Mutex
extern pthread_mutex_t mutex_new;
extern pthread_mutex_t mutex_ready;
extern pthread_mutex_t mutex_susp_ready;
extern pthread_mutex_t mutex_susp_blocked;

// Semáforos
extern sem_t sem_procesos_new;
extern sem_t sem_procesos_ready;
extern sem_t sem_procesos_susp_ready;
extern sem_t sem_desalojo;

void* planificador_corto_plazo(void* args) {
    while (1) {
        sem_wait(&sem_procesos_ready);

        pthread_mutex_lock(&mutex_ready);
        
        if (strcmp(algoritmo_planificacion, "SJF") == 0) {
            list_sort(lista_ready, comparar_estimaciones);
            log_debug(logger, "READY ordenado por estimación (SJF)");
        } else if (strcmp(algoritmo_planificacion, "SRT") == 0) {
            list_sort(lista_ready, comparar_estimaciones);
            log_debug(logger, "READY ordenado por estimación (SRT)");
        } else if (strcmp(algoritmo_planificacion, "FIFO") == 0) {
            log_debug(logger, "READY sin ordenar (FIFO)");
            // No se ordena la lista
        }

        t_pcb* pcb = list_remove(lista_ready, 0);
        pthread_mutex_unlock(&mutex_ready);

        if (strcmp(algoritmo_planificacion, "SRT") == 0) {

            t_pcb* pcb_en_cpu_mas_lenta = obtener_pcb_con_mayor_estimacion();

            if (pcb->estimacion_rafaga < pcb_en_cpu_mas_lenta->estimacion_rafaga) {

                log_info(logger, "## (%d) - Desalojado por algoritmo SRT", pcb_en_cpu_mas_lenta->pid);
                
                enviar_interrupcion_a_cpu_de_pid(pcb_en_cpu_mas_lenta->pid);
                
                sem_wait(&sem_desalojo);
                log_info(logger, "## (%d) Desalojado el proceso", pcb_en_cpu_mas_lenta->pid);
            } else {
                pthread_mutex_lock(&mutex_ready);
                list_add(lista_ready, pcb);
                pthread_mutex_unlock(&mutex_ready);
                sem_post(&sem_procesos_ready);
                continue;
            }
        } 

        t_cpu_conectada* cpu_destino = seleccionar_cpu_libre();
        if (cpu_destino == NULL) {
            log_warning(logger, "[PCP] No hay CPUs libres, reintentando...");
            pthread_mutex_lock(&mutex_ready);
            list_add(lista_ready, pcb); // lo volvés a ready
            pthread_mutex_unlock(&mutex_ready);
            sem_post(&sem_procesos_ready);
            usleep(15000);
            continue;
        }

        cambiar_estado_con_metricas(pcb, ESTADO_EXEC);

        log_info(logger, "[PCP] Ejecutando proceso PID=%d en CPU=%s", pcb->pid, cpu_destino->id_cpu);

        // Registramos la ejecución
        registrar_ejecucion(pcb, cpu_destino->socket_dispatch, cpu_destino->socket_interrupt);

        // Enviás el PCB al dispatch de la CPU seleccionada
        enviar_pcb(pcb, cpu_destino->socket_dispatch, logger);
    
    }
    return NULL;
}