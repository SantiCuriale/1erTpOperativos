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



typedef struct {
    int marco;         // número de marco (si está presente)
    bool presente;     // está en memoria o en swap
    bool modificada;   // fue escrita (para CLOCK-M)
    bool uso;          // usado recientemente (CLOCK)
} t_pagina;

typedef struct {
    uint32_t pid;
    uint32_t tamanio;
    t_list* paginas; // lista de t_pagina*
} t_proceso;


#endif