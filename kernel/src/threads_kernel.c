#include <threads_kernel.h>
#include <socket_utils.h>
#include <stdlib.h>
#include <string.h>

t_contexto_kernel kernel_ctx = {
    .socket_io = -1,
    .socket_dispatch = -1,
    .socket_interrupt = -1,
    .lock_io = PTHREAD_MUTEX_INITIALIZER,
    .lock_dispatch = PTHREAD_MUTEX_INITIALIZER,
    .lock_interrupt = PTHREAD_MUTEX_INITIALIZER
};

// variable global 


void* thread_escucha_modulo(void* args){
    t_args_escucha* data = (t_args_escucha*) args;

    log_info(data->logger,"[%s] Escuchando en el puerto %d",data->nombre,data->puerto);
    int servidor = iniciar_servidor(data->puerto,data->logger);
    int cliente = esperar_cliente(servidor,data->logger);
    log_info(data->logger, "[%s] Cliente conectado en socket %d", data->nombre, cliente);

    pthread_mutex_lock(data->lock);
    *(data->socket_destino) = cliente; // para asegurarse de que no se sobreescriba el socket
    pthread_mutex_unlock(data->lock);

    free(data);
    return NULL;
}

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

void* escuchar_io(void* args) {
while (1) {
int cod_op = recibir_operacion(kernel_ctx.socket_io, kernel_ctx.logger);
    if (cod_op == FIN_IO) {
        int pid;
        recv(kernel_ctx.socket_io, &pid, sizeof(int), MSG_WAITALL);
        log_info(kernel_ctx.logger, "[IO] Proceso PID=%d finalizó IO, lo pasamos a READY", pid);

        // Acá deberías buscar el PCB y pasarlo a READY, por ahora solo logeamos
        // En una implementación real: buscar PCB, cambiar estado, encolar en READY, etc.

    } else if (cod_op == -1) {
        log_error(kernel_ctx.logger, "[IO] Se cerró la conexión con IO");
        break;
    } else {
        log_warning(kernel_ctx.logger, "[IO] Código de operación desconocido: %d", cod_op);
    }
}
return NULL;
}
