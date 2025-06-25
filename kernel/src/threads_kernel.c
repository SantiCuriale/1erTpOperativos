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
extern sem_t sem_procesos_ready;
extern sem_t sem_procesos_susp_ready;
extern t_list* cola_new;
extern t_list* lista_ready;
extern t_queue* cola_exit;
extern t_queue* cola_susp_ready;
extern t_queue* cola_susp_blocked;

static t_pcb* pcb_en_ejecucion;

void iniciar_hilos_escucha(int puerto_io, int puerto_dispatch, int puerto_interrupt){
    pthread_t hilo_io, hilo_dispatch, hilo_interrupt;

    // IO
    t_args_escucha* args_io = malloc(sizeof(t_args_escucha));
    args_io->puerto = puerto_io;
    args_io->nombre = "IO";
    args_io->socket_destino = &kernel_ctx.socket_io;
    args_io->lock = &kernel_ctx.lock_io;
    args_io->logger = kernel_ctx.logger;
    pthread_create(&hilo_io, NULL, thread_escucha_io, (void*) args_io);

    // DISPATCH
    t_args_escucha* args_dispatch = malloc(sizeof(t_args_escucha));
    args_dispatch->puerto = puerto_dispatch;
    args_dispatch->nombre = "DISPATCH";
    args_dispatch->socket_destino = &kernel_ctx.socket_dispatch;
    args_dispatch->lock = &kernel_ctx.lock_dispatch;
    args_dispatch->logger = kernel_ctx.logger;
    pthread_create(&hilo_dispatch, NULL, thread_escucha_dispatch, (void*) args_dispatch);

    // INTERRUPT
    t_args_escucha* args_interrupt = malloc(sizeof(t_args_escucha));
    args_interrupt->puerto = puerto_interrupt;
    args_interrupt->nombre = "INTERRUPT";
    args_interrupt->socket_destino = &kernel_ctx.socket_interrupt;
    args_interrupt->lock = &kernel_ctx.lock_interrupt;
    args_interrupt->logger = kernel_ctx.logger;
    pthread_create(&hilo_interrupt, NULL, thread_escucha_interrupt, (void*) args_interrupt);

}

void* thread_escucha_dispatch(void* args){
    t_args_escucha* data = (t_args_escucha*) args;

    log_info(data->logger,"[%s] Escuchando en el puerto %d",data->nombre,data->puerto);
    int servidor = iniciar_servidor(data->puerto,data->logger);
    int cliente = esperar_cliente(servidor,data->logger);
    log_info(data->logger, "[%s] Cliente conectado en socket %d", data->nombre, cliente);

    pthread_mutex_lock(data->lock);
    *(data->socket_destino) = cliente; // para asegurarse de que no se sobreescriba el socket
    pthread_mutex_unlock(data->lock);

    while (1){
        int cod_op = recibir_operacion(cliente, data->logger);

        if(cod_op == -1){
            log_error(data->logger, "[%s] Se cerró la conexión con DISPATCH", data->nombre);
            break;
        }

        switch (cod_op){
            case DEVOLVER_CONTEXTO:{
            log_info(data->logger, "[PCP] Recibido DEVOLVER_CONTEXTO desde CPU");

            int tamanio;
            void* buffer_recibido = recibir_buffer(&tamanio, cliente);

            t_pcb* pcb_devuelto = malloc(sizeof(t_pcb));
            *pcb_devuelto = deserializar_pcb(buffer_recibido);
            free(buffer_recibido);

            int fin = timestamp_milisegundos();
            int rafaga_real = fin - pcb_devuelto->tiempo_inicio_exec;
            double alfa_real = atof(kernel_config.alfa);

            double nueva_estimacion = alfa_real * rafaga_real + (1 - alfa_real) * pcb_devuelto->estimacion_rafaga;
            pcb_devuelto->estimacion_rafaga = nueva_estimacion;

            log_info(data->logger, "## (%d) Ráfaga real: %d ms | Nueva estimación: %.2f ms", pcb_devuelto->pid, rafaga_real, nueva_estimacion);
            
            switch (pcb_devuelto->estado){
            case ESTADO_BLOCKED:{
                //CODIGO
                break;
            }
            case ESTADO_EXIT:{

                pthread_mutex_lock(&mutex_exit);
                queue_push(cola_exit, pcb_devuelto);
                pthread_mutex_unlock(&mutex_exit);
                break;
            }

            }
            pcb_devuelto->estado = ESTADO_EXIT;

            

            marcar_cpu_libre(cpu_usada->id_cpu);
            log_info(data->logger, "## (%d) Terminado. CPU '%s' liberada", pcb_devuelto->pid, cpu_usada->id_cpu);

            pcb_en_ejecucion = NULL;
        }
            
        //HANDSHAKE CON CPU DISPATCH
            case HANDSHAKE_CPU:{

                char* id_cpu = recibir_nombre(cliente, data->logger);

                if (id_cpu == NULL) {
                	log_error(data->logger, "El id recibido de CPU es NULL. Cerrando hilo.");
	                pthread_exit(NULL); // o return;
                }
                
                log_info(data->logger, "[%s] Recibí handshake de CPU: %s", data->nombre, id_cpu);

                t_cpu_conectada* cpu = malloc(sizeof(t_cpu_conectada));
                cpu->id_cpu = strdup(id_cpu);
                cpu->socket_dispatch = cliente;
                cpu->socket_interrupt = -1;
                cpu->libre = true;


                pthread_mutex_lock(&mutex_cpus);
                list_add(lista_cpus, cpu);
                pthread_mutex_unlock(&mutex_cpus);
                
                free(id_cpu);
                break;
            }
            
            //SYSCALLS
            case DUMP_MEMORY:{
                log_info(data->logger, "## (<PID>) - Solicitó syscall: <NOMBRE_SYSCALL>");
                //syscall_dump_memory();
                break;
            }
            case INIT_PROC: {
                char* path;
                int tamanio;

                // recibir parámetros desde CPU (ej: recibir cadena y entero)
                //path = recibri_string(cliente); CNO SE QUE ES ESTA FUNCION BLDO
                recv(cliente, &tamanio, sizeof(int), MSG_WAITALL);

                syscall_init_proc(path, tamanio);
                free(path);
                break;
            }
            case EXIT:{
                //syscall_exit();
                break;
            }
            case IO: {
                t_instruc_io instruccion = recibir_instruct_io(cliente);
                syscall_io(instruccion, data->logger, pcb_en_ejecucion);
                pcb_en_ejecucion = NULL;
                break;
            }
        }
    }
    

    free(data);
    return NULL;
}

void* thread_escucha_interrupt(void* args){
    t_args_escucha* data = (t_args_escucha*) args;

    log_info(data->logger,"[%s] Escuchando en el puerto %d",data->nombre,data->puerto);
    int servidor = iniciar_servidor(data->puerto,data->logger);
    int cliente = esperar_cliente(servidor,data->logger);
    log_info(data->logger, "[%s] Cliente conectado en socket %d", data->nombre, cliente);

    pthread_mutex_lock(data->lock);
    *(data->socket_destino) = cliente; // para asegurarse de que no se sobreescriba el socket
    pthread_mutex_unlock(data->lock);

    while (1){
       int cod_op = recibir_operacion(cliente, data->logger);

        if(cod_op == -1){
            log_error(data->logger, "[%s] Se cerró la conexión con INTERRUPT", data->nombre);
            break;
        }

        switch (cod_op){
            //HADNSHAKE CPU INTERRUPT
            case HANDSHAKE_CPU:{
                char* id_cpu = recibir_nombre(cliente, data->logger);
                log_info(data->logger, "[%s] Recibí handshake de CPU: %s", data->nombre, id_cpu);


                pthread_mutex_lock(&mutex_cpus);
                bool encontrado = false;
                for (int i = 0; i < list_size(lista_cpus); i++)
                {
                    t_cpu_conectada* cpu = list_get(lista_cpus, i);
                    if (strcmp(cpu->id_cpu, id_cpu) == 0)
                    {
                        cpu->socket_interrupt = cliente;
                        encontrado = true;
                        log_info(data->logger, "Handshake INTERRUPT CPU '%s' conectado en socket %d", id_cpu, cliente);
                        break;
                    }
                    
                }
                pthread_mutex_unlock(&mutex_cpus);

                free(id_cpu);
            }
        }

    }
    

    free(data);
    return NULL;
}

void* thread_escucha_io(void* args){
    t_args_escucha* data = (t_args_escucha*) args;

    log_info(data->logger,"[%s] Escuchando en el puerto %d",data->nombre,data->puerto);
    int servidor = iniciar_servidor(data->puerto,data->logger);
    int cliente = esperar_cliente(servidor,data->logger);
    log_info(data->logger, "[%s] Cliente conectado en socket %d", data->nombre, cliente);

    pthread_mutex_lock(data->lock);
    *(data->socket_destino) = cliente; // para asegurarse de que no se sobreescriba el socket
    pthread_mutex_unlock(data->lock);

    while (1){
       int cod_op = recibir_operacion(cliente, data->logger);

        if(cod_op == -1){
            log_error(data->logger, "[%s] Se cerró la conexión con IO", data->nombre);
            break;
        }

        switch (cod_op){
            case HANDSHAKE_IO:{
                char* nombre_io = recibir_nombre(cliente, data->logger); // handshake: recibe nombre

                t_dispositivo_io* disp = malloc(sizeof(t_dispositivo_io));
                disp->socket = cliente;
                disp->cola_bloqueados = queue_create();
                disp->ocupado = false;

                pthread_mutex_lock(&mutex_io);
                dictionary_put(dispositivos_io, nombre_io, disp);
                pthread_mutex_unlock(&mutex_io);

                log_info(data->logger, "Registrado dispositivo IO '%s' en socket %d", nombre_io, cliente);
                free(nombre_io);
                break;
            }
            case FIN_IO: {
                int pid;
                recv(cliente, &pid, sizeof(int), MSG_WAITALL);

                // Falta que le llegue el char* y que lo habilite en el diccionario de dispositivos de IO

                log_info(data->logger, "[%s] Proceso PID=%d finalizó IO, pasarlo a READY", data->nombre, pid);

                t_pcb* pcb = buscar_pcb_por_pid(pid);
                if(pcb == NULL){
                    log_error(data->logger, "PCB no encontrada para PID %d", pid);
                    break;
                }

                if (pcb->estado == ESTADO_SUSP_BLOCKED) {
                    pcb->estado = ESTADO_SUSP_READY;
                    pthread_mutex_lock(&mutex_susp_ready);
                    queue_push(cola_susp_ready, pcb);
                    pthread_mutex_unlock(&mutex_susp_ready);
                    log_info(data->logger, "## (%d) IO terminado, pasa a SUSP_READY", pid);
                } else if (pcb->estado == ESTADO_BLOCKED) {
                    pcb->estado = ESTADO_READY;
                    pthread_mutex_lock(&mutex_ready);
                    list_add(lista_ready, pcb);
                    pthread_mutex_unlock(&mutex_ready);
                    sem_post(&sem_procesos_ready);
                    log_info(data->logger, "## (%d) IO terminado, pasa a READY", pid);
                }
                break;
            }
        }
    }
    

    free(data);
    return NULL;
}