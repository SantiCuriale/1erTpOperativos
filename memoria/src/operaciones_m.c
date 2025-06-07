#include "operaciones_m.h"
#include <stdlib.h>
#include <protocolo.h>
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
        enviar_mensaje(instruccion[i], socket_cliente, logger);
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


void manejar_fetch(int socket_cliente, t_log* logger) {
    int pc;
    int size;
    
    // Recibir el program counter como int
    void* buffer = recibir_buffer(&size, socket_cliente);
    memcpy(&pc, buffer, sizeof(int));
    free(buffer);

    log_info(logger, "Memoria: Recibí FETCH con PC = %d", pc);

    // Mock de instrucción: devolvemos NOOP con cantidad = 3
    int cantidad = 3;

    // Enviar op_code primero
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = NOOP;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &cantidad, sizeof(int));

    void* a_enviar = serializar_paquete(paquete, sizeof(int) * 2 + paquete->buffer->size);
    send(socket_cliente, a_enviar, sizeof(int) * 2 + paquete->buffer->size, 0);

    log_info(logger, "Envié instrucción NOOP con cantidad = %d", cantidad);

    free(a_enviar);
    eliminar_paquete(paquete);
}




//     old manejar fetch (uso correcto de funcion hay q cporbar)    
//     recv(socket_cliente, &pc, sizeof(int), 0); // recibís el PC
//     log_info(logger, "Memoria recibió FETCH para PC=%d", pc);


//     enviar_instruccion_a_cpu(socket_cliente, logger);
//     // Simulamos que la instrucción es NOOP 3
//     int cantidad_noop = 3;

//     // 1. Enviamos el opcode NOOP
//     op_code cod_op = NOOP;
//     send(socket_cliente, &cod_op, sizeof(op_code), 0);

//     // 2. Enviamos el entero con el parámetro de la instrucción
//     send(socket_cliente, &cantidad_noop, sizeof(int), 0);

//     log_info(logger, "Memoria → CPU: enviado NOOP con cantidad=%d", cantidad_noop);
// 
