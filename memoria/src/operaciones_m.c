#include "operaciones_m.h"
#include <stdlib.h>
#include <commons/log.h>
#include <string.h>
#include <commons/collections/list.h>
#include <socket_utils.h>

//logica de operacion que maneja Memoria

t_peticion_io* peticionIO;

t_list* crear_mock_list(){
    t_list* instrucciones = list_create();

    list_add(instrucciones, NOOP );
    list_add(instrucciones, NOOP );
    list_add(instrucciones, SYSCALL_EXIT );

    return instrucciones;
}

void manejar_iniciar_proceso(int socket_cliente, t_log* logger){
    t_list* instrucciones = crear_mock_list();
    int cantidad_instrucciones = list_size(instrucciones);


    for (int i=0 ; i < cantidad_instrucciones; i++){
        char* instruccion = list_get(instrucciones, i);
        enviar_mensaje(instruccion[i], socket_cliente);
        log_info(logger, "Envié instrucción: %s", instrucciones[i]);       
    }
    list_destroy_and_destroy_elements(instrucciones, free);
}

void manejar_espacio_libre(int socket_cliente, t_log* logger){
    int espacio_mock = 2048; //valor mock
    send(socket_cliente, &espacio_mock, sizeof(int), 0);
    log_info(logger, "Respondí espacio libre: %d", espacio_mock);
}

// ejemplo 

void enviar_instruccion_a_cpu(int socket_cpu, t_log* logger) {
    int cantidad = 3; // Por ejemplo, NOOP 3
    enviar_instruccion_con_int(NOOP, cantidad, socket_cpu);
    log_info(logger, "Le envié a CPU: NO_OP %d", cantidad);
}

//

void manejar_fetch(int socket_cliente, t_log* logger) {
    int pc;
    recv(socket_cliente, &pc, sizeof(int), 0); // recibís el PC
    char* instruccion = strdup("NO_OP"); // respuesta mockeada

    enviar_instruccion_a_cpu(socket_cliente,logger);

    enviar_mensaje(instruccion, socket_cliente, logger);
    log_info(logger, "Envié instrucción para PC=%d: %s", pc, instruccion);
    free(instruccion);
}
