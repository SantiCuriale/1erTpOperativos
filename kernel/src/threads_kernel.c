#include "threads_kernel.h"
#include <socket_utils.h>
#include <stdlib.h>
#include <protocolo.h>
#include <kernel_syscalls.h>
#include <string.h>
#include <planificador.h>
#include <kernel_io.h>

t_contexto_kernel kernel_ctx = {
    .socket_io = -1,
    .socket_dispatch = -1,
    .socket_interrupt = -1,
    .lock_io = PTHREAD_MUTEX_INITIALIZER,
    .lock_dispatch = PTHREAD_MUTEX_INITIALIZER,
    .lock_interrupt = PTHREAD_MUTEX_INITIALIZER
};

// variable global 


void iniciar_hilos_escucha(int puerto_io, int puerto_dispatch, int puerto_interrupt){
    pthread_t hilo_io, hilo_dispatch, hilo_interrupt;

    // IO
    t_args_escucha* args_io = malloc(sizeof(t_args_escucha));
    args_io->puerto = puerto_io;
    args_io->nombre = "IO";
    args_io->socket_destino = &kernel_ctx.socket_io;
    args_io->lock = &kernel_ctx.lock_io;
    args_io->logger = kernel_ctx.logger;
    pthread_create(&hilo_io, NULL, thread_escucha_modulo, (void*) args_io);

    // DISPATCH
    t_args_escucha* args_dispatch = malloc(sizeof(t_args_escucha));
    args_dispatch->puerto = puerto_dispatch;
    args_dispatch->nombre = "DISPATCH";
    args_dispatch->socket_destino = &kernel_ctx.socket_dispatch;
    args_dispatch->lock = &kernel_ctx.lock_dispatch;
    args_dispatch->logger = kernel_ctx.logger;
    pthread_create(&hilo_dispatch, NULL, thread_escucha_modulo, (void*) args_dispatch);

    // INTERRUPT
    t_args_escucha* args_interrupt = malloc(sizeof(t_args_escucha));
    args_interrupt->puerto = puerto_interrupt;
    args_interrupt->nombre = "INTERRUPT";
    args_interrupt->socket_destino = &kernel_ctx.socket_interrupt;
    args_interrupt->lock = &kernel_ctx.lock_interrupt;
    args_interrupt->logger = kernel_ctx.logger;
    pthread_create(&hilo_interrupt, NULL, thread_escucha_modulo, (void*) args_interrupt);

}

void* thread_escucha_modulo(void* args){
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
            case DEVOLVER_CONTEXTO:{
                t_pcb* pcb = recibir_pcb(cliente, data->logger);

                log_info(data->logger, "## (%d) - Devuelto por CPU - Estado: %d", pcb->pid, pcb->estado);

                switch (pcb->estado){
                    case ESTADO_BLOCKED: {
                        log_info(data->logger, "## (%d) - Pasa a BLOCKED", pcb->pid);
                        //codigo
                        break;
                    }
                

                    case ESTADO_EXIT: {
                        log_info(data->logger, "## (%d) - Finaliza el proceso", pcb->pid);
                        //syscall_exit();
                        break;
                    }
                
                    case ESTADO_READY: {
                        //codigo
                    }

                    default:
                        break;
                }
            }
            case DUMP_MEMORY:{
                log_info(data->logger, "## (<PID>) - Solicitó syscall: <NOMBRE_SYSCALL>");
                //syscall_dump_memory();
                break;
            }
            case INIT_PROC: {
                char* path;
                int tamanio;

                // recibir parámetros desde CPU (ej: recibir cadena y entero)
                //path = recibir_string(cliente); CNO SE QUE ES ESTA FUNCION BLDO
                recv(cliente, &tamanio, sizeof(int), MSG_WAITALL);

                syscall_init_proc(path, tamanio);
                free(path);
                break;
            }

            case IO:{
                t_pcb* pcb; //ESTO PARA QUE COMPILE LRPM
                int pid, tiempo_io;
                recv(cliente, &pid, sizeof(int), MSG_WAITALL);
                recv(cliente, &tiempo_io, sizeof(int), MSG_WAITALL);
                // Buscar PCB en EXEC (falta función buscar_pcb(pid))
                syscall_io(pcb, tiempo_io, data->logger);
                break;
            }
            case PAQUETE:{
                log_error(data->logger, "error, conexion cpu distpach cerrada");
                break;
            } 
            case RESPUESTA_OK:{
                enviar_a_io(5, 10);
            }
            case FIN_IO: {
                int pid;
                recv(cliente, &pid, sizeof(int), MSG_WAITALL);
                log_info(data->logger, "[%s] Proceso PID=%d finalizó IO, pasarlo a READY", data->nombre, pid);

            // FUTURO: buscar PCB, cambiar estado y mover a READY
            }
        }
    }
    

    free(data);
    return NULL;
}

