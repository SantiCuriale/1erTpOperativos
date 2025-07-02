#include "threads_kernel.h"
#include <socket_utils.h>
#include <stdlib.h>
#include <op_code.h>
#include <protocolo.h>
#include <kernel_syscalls.h>
#include <string.h>
#include <planificador.h>
#include <commons/collections/dictionary.h>
#include <pthread.h>
#include <protocolo.h>
#include <semaphore.h>

t_contexto_kernel kernel_ctx = {
    .socket_io = -1,
    .socket_dispatch = -1,
    .socket_interrupt = -1,
    .lock_io = PTHREAD_MUTEX_INITIALIZER,
    .lock_dispatch = PTHREAD_MUTEX_INITIALIZER,
    .lock_interrupt = PTHREAD_MUTEX_INITIALIZER
};

// variable global 
t_list* lista_cpus = NULL;
t_dictionary* dispositivos_io = NULL; // clave: nombre, valor: t_dispositivo_io*
pthread_mutex_t mutex_io = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_cpus = PTHREAD_MUTEX_INITIALIZER;
extern pthread_mutex_t mutex_ready;
extern pthread_mutex_t mutex_susp_ready;
extern pthread_mutex_t mutex_susp_blocked;
extern pthread_mutex_t mutex_exit;
extern sem_t sem_procesos_ready;
extern sem_t sem_procesos_susp_ready;
extern t_list* cola_new;
extern t_list* lista_ready;
extern t_queue* cola_exit;
extern t_queue* cola_susp_ready;
extern t_queue* cola_susp_blocked;
extern char* ingreso_ready;
extern char* algoritmo_planificacion;
extern int alfa;
extern int estimacion_inicial;

extern t_pcb* pcb_en_ejecucion;

void iniciar_hilos_escucha(int puerto_io, int puerto_dispatch, int puerto_interrupt){
    pthread_t hilo_io, hilo_dispatch, hilo_interrupt;

    int* arg_io = malloc(sizeof(int));
    int* arg_dispatch = malloc(sizeof(int));
    int* arg_interrupt = malloc(sizeof(int));

    *arg_io = puerto_io;
    *arg_dispatch = puerto_dispatch;
    *arg_interrupt = puerto_interrupt;

    pthread_create(&hilo_io, NULL, thread_escucha_io, arg_io);
    pthread_create(&hilo_dispatch, NULL, thread_escucha_dispatch, arg_dispatch);
    pthread_create(&hilo_interrupt, NULL, thread_escucha_interrupt, arg_interrupt);
}

// ----------- Dispatch -----------

void* thread_escucha_dispatch(void* arg){
    int puerto = *(int*)arg;
    free(arg);
    int servidor = iniciar_servidor(puerto, kernel_ctx.logger);
    log_info(kernel_ctx.logger, "[DISPATCH] Escuchando en el puerto %d", puerto);

    while (1){
        int cliente = esperar_cliente(servidor, kernel_ctx.logger);
        log_info(kernel_ctx.logger, "[DISPATCH] Cliente conectado: socket %d", cliente);

        int* socket_cliente = malloc(sizeof(int));
        *socket_cliente = cliente;
        pthread_t hilo;
        pthread_create(&hilo, NULL, atender_cpu_dispatch, socket_cliente);
        pthread_detach(hilo);
    }
    return NULL;
}

void* atender_cpu_dispatch(void* arg){
    int socket_dispatch = *(int*)arg;
    free(arg);

    while (1){
        int cod_op = recibir_operacion(socket_dispatch, kernel_ctx.logger);
        if(cod_op == -1) break;

        switch (cod_op){
            case HANDSHAKE_CPU: {
                char* id = recibir_nombre(socket_dispatch, kernel_ctx.logger);
                log_info(kernel_ctx.logger, "[DISPATCH] Handshake CPU: %s", id);

                t_cpu_conectada* cpu = malloc(sizeof(t_cpu_conectada));
                cpu->id_cpu = strdup(id);
                cpu->socket_dispatch = socket_dispatch;
                cpu->socket_interrupt = -1;
                cpu->libre = true;

                pthread_mutex_lock(&mutex_cpus);
                list_add(lista_cpus, cpu);
                pthread_mutex_unlock(&mutex_cpus);
                free(id);
                break;
            }
            case DEVOLVER_CONTEXTO: {
                log_info(kernel_ctx.logger, "[DISPATCH] Recibí DEVOLVER_CONTEXTO");

                int tamanio;
                void* buffer_recibido = recibir_buffer(&tamanio, socket_dispatch);

                if (pcb_en_ejecucion != NULL) {
                    log_warning(kernel_ctx.logger, "Ya hay una PCB en ejecución. ¿No se liberó antes?");
                    free(pcb_en_ejecucion);
                }

                pcb_en_ejecucion = malloc(sizeof(t_pcb));
                *pcb_en_ejecucion = deserializar_pcb(buffer_recibido);
                free(buffer_recibido);

                int fin = timestamp_milisegundos();
                int rafaga_real = fin - pcb_en_ejecucion->tiempo_inicio_exec;
                double alfa_real = atof(alfa);

                double nueva_estimacion = alfa_real * rafaga_real + (1 - alfa_real) * pcb_en_ejecucion->estimacion_rafaga;
                pcb_en_ejecucion->estimacion_rafaga = nueva_estimacion;

                log_info(kernel_ctx.logger, "## (%d) Ráfaga real: %d ms | Nueva estimación: %.2f ms", pcb_en_ejecucion->pid, rafaga_real, nueva_estimacion);
    
                break;
            }
            case IO: {
                if(pcb_en_ejecucion == NULL){
                    log_error(kernel_ctx.logger, "[DISPATCH] Se recibió IO pero no hay PCB devuelta");
                    break;
                }

                t_instruc_io inst = recibir_instruct_io(socket_dispatch);
                syscall_io(inst, kernel_ctx.logger, pcb_en_ejecucion);

                //MARCAR CPU Libre
                marcar_cpu_libre_por_socket(socket_dispatch);
                pcb_en_ejecucion = NULL;
                break;
            }
            case EXIT: {
                //REVISAR SYSCALL EXIT XQ CREO Q ESTA MAL
                if (pcb_en_ejecucion == NULL) {
                    log_error(kernel_ctx.logger, "[DISPATCH] Se recibió EXIT pero no hay PCB devuelta");
                    break;
                }

                pcb_en_ejecucion->estado = ESTADO_EXIT;
                pthread_mutex_lock(&mutex_exit);
                queue_push(cola_exit, pcb_en_ejecucion);
                pthread_mutex_unlock(&mutex_exit);

                marcar_cpu_libre_por_socket(socket_dispatch);
                log_info(kernel_ctx.logger, "## (%d) Terminado y enviado a EXIT", pcb_en_ejecucion->pid);

                pcb_en_ejecucion = NULL;
                break;
            }
            case DUMP_MEMORY: {
                syscall_dump_memory(pcb_en_ejecucion);
                break;
            }
            case INIT_PROC:{
                t_instruc_init_proc init_proces = recibir_instruc_init_proc(socket_dispatch);
                
                syscall_init_proc(init_proces.archivo_pseudo, init_proces.tamanio);

                break;
            }
        }
    }
    return NULL;
}

// ----------- Interrupt -----------

void* thread_escucha_interrupt(void* arg){
    int puerto = *(int*)arg;
    free(arg);
    int servidor = iniciar_servidor(puerto, kernel_ctx.logger);
    log_info(kernel_ctx.logger, "[INTERRUPT] Escuchando en puerto %d", puerto);

    while (1){
        int cliente = esperar_cliente(servidor, kernel_ctx.logger);
        log_info(kernel_ctx.logger, "[INTERRUPT] Cliente conectado: socket %d", cliente);

        int* socket_cliente = malloc(sizeof(int));
        *socket_cliente = cliente;
        pthread_t hilo;
        pthread_create(&hilo, NULL, atender_cpu_interrupt, socket_cliente);
        pthread_detach(hilo);
    }
    return NULL;
}

void* atender_cpu_interrupt(void* arg){
    int socket_interrupt = *(int*)arg;
    free(arg);

    int cod_op = recibir_operacion(socket_interrupt, kernel_ctx.logger);
    if (cod_op == HANDSHAKE_CPU){
        char* id = recibir_nombre(socket_interrupt, kernel_ctx.logger);
        log_info(kernel_ctx.logger, "[INTERRUPT] Handshake CPU: %s", id);

        pthread_mutex_lock(&mutex_cpus);
        for (int i = 0; i < list_size(lista_cpus); i++){
            t_cpu_conectada* cpu = list_get(lista_cpus, i);
            if (strcmp(cpu->id_cpu, id) == 0){
                cpu->socket_interrupt = socket_interrupt;
                break;
            }
        }
        pthread_mutex_unlock(&mutex_cpus);
        free(id);
    }
    return NULL;
}

// ----------- IO -----------

void* thread_escucha_io(void* arg){
    int puerto = *(int*)arg;
    free(arg);
    int servidor = iniciar_servidor(puerto, kernel_ctx.logger);
    log_info(kernel_ctx.logger, "[IO] Escuchando en puerto %d", puerto);

    while (1){
        int cliente = esperar_cliente(servidor, kernel_ctx.logger);
        log_info(kernel_ctx.logger, "[IO] Cliente IO conectado: socket %d", cliente);

        int* socket_cliente = malloc(sizeof(int));
        *socket_cliente = cliente;
        pthread_t hilo;
        pthread_create(&hilo, NULL, atender_dispositivo_io, socket_cliente);
        pthread_detach(hilo);
    }
    return NULL;
}

void* atender_dispositivo_io(void* arg){
    int cliente = *(int*)arg;
    free(arg);
  
    while (1){
        int cod_op = recibir_operacion(cliente, kernel_ctx.logger);
        if (cod_op == -1) break;

        switch (cod_op){
            case HANDSHAKE_IO: {
                char* nombre = recibir_nombre(cliente, kernel_ctx.logger);

                t_dispositivo_io* disp = malloc(sizeof(t_dispositivo_io));
                disp->socket = cliente;
                disp->cola_bloqueados = queue_create();
                disp->ocupado = false;

                pthread_mutex_lock(&mutex_io);
                dictionary_put(dispositivos_io, nombre, disp);
                pthread_mutex_unlock(&mutex_io);

                log_info(kernel_ctx.logger, "[IO] Dispositivo registrado: %s", nombre);
                free(nombre);
                break;
            }
            case FIN_IO: {
                t_fin_io datos = recibir_fin_io(cliente);

                log_info(kernel_ctx.logger, "[IO] Fin de IO para PID=%d en dispositivo %s", datos.pid, datos.dispositivo);

                pthread_mutex_lock(&mutex_io);
                t_dispositivo_io* disp = dictionary_get(dispositivos_io, datos.dispositivo);

                if (disp == NULL) {
                    pthread_mutex_unlock(&mutex_io);
                    log_error(kernel_ctx.logger, "[IO] Dispositivo %s no encontrado", datos.dispositivo);
                    break;
                }

                // Marcar como libre
                disp->ocupado = false;

                // Si hay más procesos esperando en cola, atender al siguiente
                if (!queue_is_empty(disp->cola_bloqueados)) {
                    t_pcb* siguiente = queue_pop(disp->cola_bloqueados);

                    t_peticion_io peticion;
                    peticion.pid = siguiente->pid;
                    peticion.tiempo_io = siguiente->tiempo_io_pendiente; // O de algún lugar

                    enviar_peticion_IO(&peticion, disp->socket);
                    disp->ocupado = true;

                    log_info(kernel_ctx.logger, "IO %s: Atendiendo a PID=%d (%d ms)", datos.dispositivo, peticion.pid, peticion.tiempo_io);
                }

                pthread_mutex_unlock(&mutex_io);

                // Luego pasás el proceso que terminó su IO a READY o SUSP_READY
                t_pcb* pcb = buscar_pcb_por_pid(datos.pid);
                if (!pcb) break;

                if (pcb->estado == ESTADO_BLOCKED) {
                    pcb->estado = ESTADO_READY;
                    pthread_mutex_lock(&mutex_ready);
                    list_add(lista_ready, pcb);
                    pthread_mutex_unlock(&mutex_ready);
                    sem_post(&sem_procesos_ready);
                } else if (pcb->estado == ESTADO_SUSP_BLOCKED) {
                    manejar_fin_io(datos.pid);
                }

                free(datos.dispositivo);
                break;

            }
        }
    }
    return NULL;
}
