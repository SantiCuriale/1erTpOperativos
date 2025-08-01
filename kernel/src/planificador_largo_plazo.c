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
#include "planificador_largo_plazo.h"

extern t_log* logger;
extern int tiempo_suspension;
extern int puerto_memoria;
extern char* ip_memoria;
extern char* ingreso_ready;
extern char* algoritmo_planificacion;
extern float alfa;
extern int estimacion_inicial;

// Colas
extern t_list* lista_new;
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

void* planificador_largo_plazo(void* args) {
    // 1. Inicio bloqueado hasta que el usuario presione ENTER
    log_info(logger, "Presione ENTER para iniciar planificación...");
    getchar();

    while (1) {
        // 2. Prioridad a procesos en cola SUSP_READY antes que NEW
        if (!queue_is_empty(cola_susp_ready)) {
            log_debug(logger, "[PLP] Priorizando proceso en SUSP_READY");
            sem_wait(&sem_procesos_susp_ready);
            
            pthread_mutex_lock(&mutex_susp_ready);
            t_pcb* pcb = queue_pop(cola_susp_ready);
            pthread_mutex_unlock(&mutex_susp_ready);
            
            // Intentar desuspender en memoria
            int socket_memoria = crear_conexion(ip_memoria, puerto_memoria);
            if (socket_memoria == -1) {
                log_error(logger, "[PLP] No se pudo conectar con Memoria para desuspender PID=%d", pcb->pid);
                // Devolver a SUSP_READY
                pthread_mutex_lock(&mutex_susp_ready);
                queue_push(cola_susp_ready, pcb);
                pthread_mutex_unlock(&mutex_susp_ready);
                sem_post(&sem_procesos_susp_ready);
                sleep(1);
                continue;
            }
            
            avisar_desuspension_a_memoria(pcb, socket_memoria);
            int cod_op = recibir_operacion(socket_memoria, logger);
            
            if (cod_op == RESPUESTA_OK) {
                // Desuspensión exitosa
                cambiar_estado_con_metricas(pcb, ESTADO_READY);
                log_info(logger, "## (%d) Pasa del estado SUSP_READY al estado READY", pcb->pid);
                
                pthread_mutex_lock(&mutex_ready);
                list_add(lista_ready, pcb);  // Al final para mantener orden
                
                // DEBUG: Mostrar estado de READY después de agregar
                log_debug(logger, "[PLP] Proceso %d agregado a READY desde SUSP_READY. Total en READY: %d", 
                         pcb->pid, list_size(lista_ready));
                for (int i = 0; i < list_size(lista_ready); i++) {
                    t_pcb* temp = list_get(lista_ready, i);
                    log_debug(logger, "[PLP] READY[%d] = PID %d", i, temp->pid);
                }
                
                pthread_mutex_unlock(&mutex_ready);
                sem_post(&sem_procesos_ready);
            } else {
                // Memoria rechazó la desuspensión - devolver a SUSP_READY
                log_info(logger, "## (%d) Memoria rechazó desuspensión. Vuelve a SUSP_READY", pcb->pid);
                pthread_mutex_lock(&mutex_susp_ready);
                queue_push(cola_susp_ready, pcb);
                pthread_mutex_unlock(&mutex_susp_ready);
                sem_post(&sem_procesos_susp_ready);
            }
            
            liberar_conexion(socket_memoria);
            continue;
        }
    
        // 3. Procesar procesos en NEW solo si no hay SUSP_READY
        if (!list_is_empty(lista_new) && queue_is_empty(cola_susp_ready)) {    
            sem_wait(&sem_procesos_new);
            
            pthread_mutex_lock(&mutex_new);
            
            // DEBUG: Mostrar estado de NEW antes de sacar proceso
            log_debug(logger, "[PLP] Estado de NEW antes de sacar proceso:");
            for (int i = 0; i < list_size(lista_new); i++) {
                t_pcb* temp = list_get(lista_new, i);
                log_debug(logger, "[PLP] NEW[%d] = PID %d", i, temp->pid);
            }
            
            t_pcb* pcb = NULL;

            if (strcmp(ingreso_ready, "FIFO") == 0) {
                // FIFO: Tomar el PRIMERO (el que llegó primero)
                pcb = list_remove(lista_new, 0);
                log_debug(logger, "[PLP] FIFO: Sacando proceso %d (era el primero de NEW)", pcb->pid);
            } 
            else if (strcmp(ingreso_ready, "PMCP") == 0) {
                // PMCP: Ordenar por tamaño y tomar el menor
                list_sort(lista_new, comparar_por_tamanio);
                pcb = list_remove(lista_new, 0);
                log_debug(logger, "[PLP] PMCP: Sacando proceso %d (menor tamaño)", pcb->pid);
            }

            // DEBUG: Mostrar estado de NEW después del remove
            log_debug(logger, "[PLP] Procesos restantes en NEW: %d", list_size(lista_new));
            for (int i = 0; i < list_size(lista_new); i++) {
                t_pcb* temp = list_get(lista_new, i);
                log_debug(logger, "[PLP] NEW[%d] = PID %d", i, temp->pid);
            }

            pthread_mutex_unlock(&mutex_new);

            // 4. Intentar iniciar el proceso en Memoria
            t_proceso_arch* proceso = malloc(sizeof(t_proceso_arch));
            proceso->pid = pcb->pid;
            proceso->tamanio = pcb->tamanio;
            proceso->arch = strdup(pcb->path);

            int socket_memoria = crear_conexion(ip_memoria, puerto_memoria);
            if (socket_memoria == -1) {
                log_error(logger, "[PLP] No se pudo conectar con Memoria para iniciar PID=%d", pcb->pid);
                // Devolver a NEW manteniendo orden FIFO
                pthread_mutex_lock(&mutex_new);
                if (strcmp(ingreso_ready, "FIFO") == 0) {
                    list_add_in_index(lista_new, 0, pcb);  // Al principio para mantener su turno
                } else {
                    list_add(lista_new, pcb);  // Al final para PMCP
                }
                pthread_mutex_unlock(&mutex_new);
                
                free(proceso->arch);
                free(proceso);
                sleep(1);
                continue;
            }

            enviar_proceso(proceso, socket_memoria, INICIAR_PROCESO);
            int cod_op = recibir_operacion(socket_memoria, logger);

            if (cod_op == RESPUESTA_OK) {
                // 5. Memoria aceptó: pasa a READY
                cambiar_estado_con_metricas(pcb, ESTADO_READY);
                log_info(logger, "## (%d) Pasa del estado NEW al estado READY", pcb->pid);
                
                pthread_mutex_lock(&mutex_ready);
                list_add(lista_ready, pcb);  // Al final para mantener orden FIFO
                
                // DEBUG: Mostrar estado de READY después de agregar
                log_debug(logger, "[PLP] Proceso %d agregado a READY. Total en READY: %d", pcb->pid, list_size(lista_ready));
                for (int i = 0; i < list_size(lista_ready); i++) {
                    t_pcb* temp = list_get(lista_ready, i);
                    log_debug(logger, "[PLP] READY[%d] = PID %d", i, temp->pid);
                }
                
                pthread_mutex_unlock(&mutex_ready);
                sem_post(&sem_procesos_ready);
            } else {
                // 6. Memoria rechazó: vuelve a NEW
                pthread_mutex_lock(&mutex_new);
                
                if (strcmp(ingreso_ready, "FIFO") == 0) {
                    // Para FIFO: va al principio para mantener su turno original
                    list_add_in_index(lista_new, 0, pcb);
                    log_debug(logger, "[PLP] FIFO: Proceso %d devuelto al PRINCIPIO de NEW (rechazado por memoria)", pcb->pid);
                } else {
                    // Para PMCP: va al final, se reordenará en el próximo ciclo
                    list_add(lista_new, pcb);
                    log_debug(logger, "[PLP] PMCP: Proceso %d devuelto al FINAL de NEW (rechazado por memoria)", pcb->pid);
                }
                
                pthread_mutex_unlock(&mutex_new);

                log_warning(logger, "## (%d) Memoria rechazó el ingreso a READY. Se mantiene en NEW", pcb->pid);
                sleep(1); // Para evitar bucles de CPU alta
            }

            liberar_conexion(socket_memoria);
            free(proceso->arch);
            free(proceso);
        } else {
            // No hay procesos en NEW o hay procesos en SUSP_READY esperando
            usleep(50000); // Esperar 50ms antes de verificar nuevamente
        }
    }
    return NULL;
}