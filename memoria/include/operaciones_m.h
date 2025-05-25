#ifndef OPERACIONES_M_H
#define OPERACIONES_M_H

#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>
#include <socket_utils.h>

t_list* crear_mock_list();

// typedef enum {
//     MENSAJE,
//     PAQUETE,
//     INICIAR_PROCESO,
//     FINALIZAR_PROCESO,
//     SUSPENDER_PROCESO,
//     LEER_PAGINA,
//     ESCRIBIR_PAGINA,
//     OBTENER_MARCO,
//     MEMORY_DUMP,
//     CONSULTAR_ESPACIO_LIBRE 
// } op_code;

void manejar_iniciar_proceso(int socket_cliente, t_log* logger);
void manejar_espacio_libre(int socket_cliente, t_log* logger);
void manejar_fetch(int socket_cliente, t_log* logger);

#endif