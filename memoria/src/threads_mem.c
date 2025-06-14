#include "threads_mem.h"
#include <operaciones_m.h>
#include <socket_utils.h>
#include <commons/log.h>
#include <stdlib.h>
#include <string.h>
#include <protocolo.h>

//acepta conexiones, inicia un hilo por cliente

void iniciar_servidor_memoria(t_log* logger, int puerto) {
    int socket_servidor = iniciar_servidor(puerto, logger);
    log_info(logger, "Servidor de Memoria escuchando en el puerto %d", puerto);

    while (1) {
        int socket_cliente = esperar_cliente(socket_servidor, logger);

        if (socket_cliente == -1) {
            log_error(logger, "Error aceptando cliente");
            continue;
        }

        t_args_server* args = malloc(sizeof(t_args_server));
        args->socket_cliente = socket_cliente;
        args->logger = logger;

        pthread_t hilo_cliente;
        pthread_create(&hilo_cliente, NULL, atender_cliente, (void*)args);
        pthread_detach(hilo_cliente); 
    }
}

void* atender_cliente(void* args) {
    t_args_server* datos = (t_args_server*) args;
    int socket_cliente = datos->socket_cliente;
    t_log* logger = datos->logger;
    free(datos); // ya copie los datos, puedo liberar

    while (1) {
        
        int cod_op = recibir_operacion(socket_cliente, logger);
        
        switch (cod_op) {

            case HANDSHAKE_CPU: {
                log_info(logger, "Recibí handshake desde CPU");

                int tam_pagina = 256; // O lo que estés usando como TAM_PAGINA

                t_paquete* paquete = malloc(sizeof(t_paquete));
                paquete->codigo_operacion = HANDSHAKE_RESPUESTA;
                paquete->buffer = malloc(sizeof(t_buffer));
                paquete->buffer->size = sizeof(int);
                paquete->buffer->stream = malloc(sizeof(int));
                memcpy(paquete->buffer->stream, &tam_pagina, sizeof(int));

                int size_total = sizeof(int) * 2 + sizeof(int); // cod_op + size + int
                void* a_enviar = serializar_paquete(paquete, size_total);
                send(socket_cliente, a_enviar, size_total, 0);

                log_info(logger, "Memoria → CPU: Enviado tamaño de página = %d", tam_pagina);

                free(a_enviar);
                eliminar_paquete(paquete);
                break;
            } 
            case INICIAR_PROCESO:
                manejar_iniciar_proceso(socket_cliente, logger);
                break;

            case CONSULTAR_ESPACIO_LIBRE:
                manejar_espacio_libre(socket_cliente, logger);
                break;

            case FETCH:
                manejar_fetch(socket_cliente, logger);
                break;

            case -1:
                log_info(logger, "Cliente desconectado");
                close(socket_cliente);
                return NULL;

            default:
                log_warning(logger, "Operacion desconocida: %d", cod_op);
                break;
        }
    }
    return NULL;
}