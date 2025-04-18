#include "threads_kernel.h"
#include <utils/include/socket_utils.h>
#include <stdlib.h>
#include <string.h>

void* crear_atender_IO(void* args){
    t_args_threads* data = (t_args_threads*) args;
    int socket_io = iniciar_servidor(data->puerto, data->logger);
    log_info(data->logger,"--[%s]ESCUCHANDO EN EL PUERTO %d--",data->nombre,data->puerto);
    int cliente_io = esperar_cliente(socket_io, data->logger);

    while (1) {
    int cod_op = recibir_operacion(cliente_io,data->logger);
    switch (cod_op) {
        case MENSAJE: {
            recibir_mensaje(cliente_io,data->logger);
            break;
        }
        case -1:
            log_error(data->logger, "Se desconectó el IO");
            return NULL;

        default:
            log_warning(data->logger, "Operacion desconocida en IO");
            break;
    }
}

    free(data);
    return NULL;
}

