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
        
        // Verificar si hay procesos en READY
        if (list_is_empty(lista_ready)) {
            pthread_mutex_unlock(&mutex_ready);
            continue;
        }
        
        // DEBUG: Mostrar estado ANTES de verificar CPU
        log_debug(logger, "[DEBUG PCP] Estado de READY antes de verificar CPU:");
        for (int i = 0; i < list_size(lista_ready); i++) {
            t_pcb* temp = list_get(lista_ready, i);
            log_debug(logger, "[DEBUG PCP] READY[%d] = PID %d", i, temp->pid);
        }
        
        // CRÍTICO: Verificar CPU disponible ANTES de sacar proceso
        t_cpu_conectada* cpu_destino = seleccionar_cpu_libre();
        
        if (cpu_destino == NULL) {
            log_debug(logger, "[DEBUG PCP] No hay CPU libre");
            
            if (strcmp(algoritmo_planificacion, "SRT") == 0) {
                // Lógica especial para SRT: intentar desalojar
                t_pcb* pcb_en_cpu_mas_lenta = obtener_pcb_con_mayor_estimacion();
                
                if (pcb_en_cpu_mas_lenta != NULL) {
                    t_pcb* primer_proceso = list_get(lista_ready, 0);
                    
                    if (primer_proceso->estimacion_rafaga < pcb_en_cpu_mas_lenta->estimacion_rafaga) {
                        log_info(logger, "## (%d) - Desalojando proceso por SRT (estimación: %.2f < %.2f)", 
                                pcb_en_cpu_mas_lenta->pid, primer_proceso->estimacion_rafaga, 
                                pcb_en_cpu_mas_lenta->estimacion_rafaga);

                        pthread_mutex_unlock(&mutex_ready);
                        
                        // Enviar interrupción
                        enviar_interrupcion_a_cpu_de_pid(pcb_en_cpu_mas_lenta->pid);
                        
                        // Esperar confirmación del desalojo
                        sem_wait(&sem_desalojo);
                        
                        log_info(logger, "## (%d) Desalojado por SRT", pcb_en_cpu_mas_lenta->pid);
                        
                        // Intentar obtener CPU nuevamente
                        cpu_destino = seleccionar_cpu_libre();
                        
                        pthread_mutex_lock(&mutex_ready);
                        
                        if (cpu_destino == NULL) {
                            // Aún no hay CPU, seguir esperando
                            pthread_mutex_unlock(&mutex_ready);
                            usleep(15000);
                            sem_post(&sem_procesos_ready);
                            continue;
                        }
                    } else {
                        // No conviene desalojar
                        pthread_mutex_unlock(&mutex_ready);
                        usleep(15000);
                        sem_post(&sem_procesos_ready);
                        continue;
                    }
                } else {
                    // No hay procesos ejecutando para desalojar
                    pthread_mutex_unlock(&mutex_ready);
                    usleep(15000);
                    sem_post(&sem_procesos_ready);
                    continue;
                }
            } else {
                // Para FIFO y SJF: simplemente esperar
                pthread_mutex_unlock(&mutex_ready);
                usleep(15000);
                sem_post(&sem_procesos_ready);
                continue;
            }
        }
        
        // AQUÍ YA TENEMOS CPU DISPONIBLE - Sacar proceso según algoritmo
        t_pcb* pcb = NULL;
        
        if (strcmp(algoritmo_planificacion, "FIFO") == 0) {
            // FIFO: No se ordena, se toma el primero
            pcb = list_remove(lista_ready, 0);
            log_debug(logger, "READY usando FIFO - ejecutando PID %d", pcb->pid);
        } 
        else if (strcmp(algoritmo_planificacion, "SJF") == 0) {
            // SJF: Ordenar por estimación y tomar el menor
            list_sort(lista_ready, comparar_estimaciones);
            pcb = list_remove(lista_ready, 0);
            log_debug(logger, "READY ordenado por estimación (SJF) - ejecutando PID %d", pcb->pid);
        } 
        else if (strcmp(algoritmo_planificacion, "SRT") == 0) {
            // SRT: Ordenar por estimación y tomar el menor
            list_sort(lista_ready, comparar_estimaciones);
            pcb = list_remove(lista_ready, 0);
            log_debug(logger, "READY ordenado por estimación (SRT) - ejecutando PID %d", pcb->pid);
        }
        
        pthread_mutex_unlock(&mutex_ready);

        // IMPORTANTE: Marcar tiempo de inicio de ejecución ANTES del cambio de estado
        pcb->tiempo_inicio_exec = timestamp_milisegundos();
        
        // Cambiar estado a EXEC
        cambiar_estado_con_metricas(pcb, ESTADO_EXEC);
        log_info(logger, "## (%d) Pasa del estado READY al estado EXEC", pcb->pid);
        log_info(logger, "## (%d) - Pasa de READY a EXEC (CPU: %s, Estimación: %.2f)", 
                 pcb->pid, cpu_destino->id_cpu, pcb->estimacion_rafaga);
        
        // Registrar la ejecución
        registrar_ejecucion(pcb, cpu_destino->socket_dispatch, cpu_destino->socket_interrupt);

        // Enviar PCB al dispatch de la CPU seleccionada
        enviar_pcb(pcb, cpu_destino->socket_dispatch, logger);
    }
    return NULL;
}