#include "operaciones_m.h"
#include <stdlib.h>
#include <protocolo.h>
#include <commons/log.h>
#include <string.h>
#include <commons/collections/list.h>
#include <socket_utils.h>

//logica de operacion que maneja Memoria

t_list* crear_mock_instrucciones() {
    t_list* lista = list_create();

    // NOOP
    int* cantidad = malloc(sizeof(int));
    *cantidad = 3;
    t_instruccion* noop = malloc(sizeof(t_instruccion));
    noop->codigo = NOOP;
    noop->instruccion = cantidad;
    list_add(lista, noop);

    // GOTO
    int* nuevo_pc = malloc(sizeof(int));
    *nuevo_pc = 12;
    t_instruccion* salto = malloc(sizeof(t_instruccion));
    salto->codigo = GOTO;
    salto->instruccion = nuevo_pc;
    list_add(lista, salto);

    return lista;
}

void manejar_iniciar_proceso(int socket_cliente, t_log* logger){
    t_list* instrucciones = crear_mock_instrucciones();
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

    // Recibir PC
    void* buffer = recibir_buffer(&size, socket_cliente);
    memcpy(&pc, buffer, sizeof(int));
    free(buffer);

    log_info(logger, "Memoria: Recibí FETCH con PC = %d", pc);

    // Obtener instrucción correspondiente
    t_list* instrucciones = crear_mock_instrucciones();  // Simula tener el código cargado
    if (pc >= list_size(instrucciones)) {
        log_warning(logger, "PC fuera de rango");
        list_destroy_and_destroy_elements(instrucciones, free); // O usar una func más segura
        return;
    }

    t_instruccion* inst = list_get(instrucciones, pc);
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = inst->codigo;
    paquete->buffer = malloc(sizeof(t_buffer));

    void* buffer_serializado = NULL;
    int buffer_size = 0;

    switch (inst->codigo) {
        case NOOP:
        case GOTO:
            buffer_size = sizeof(int);
            buffer_serializado = malloc(buffer_size);
            memcpy(buffer_serializado, inst->instruccion, buffer_size);
            break;

        case READ:
            buffer_serializado = serializar_instruct_read((t_instruc_read*)inst->instruccion);
            buffer_size = sizeof(int) * 2;
            break;

        case WRITE: {
            char* datos = ((t_instruc_write*)inst->instruccion)->datos;
            buffer_size = sizeof(int) + strlen(datos) + 1;
            buffer_serializado = serializar_instruct_write((t_instruc_write*)inst->instruccion);
            break;
        }

        default:
            log_error(logger, "Operación no soportada");
            return;
    }

    paquete->buffer->size = buffer_size;
    paquete->buffer->stream = buffer_serializado;

    int total_size = sizeof(int) * 2 + buffer_size;
    void* a_enviar = serializar_paquete(paquete, total_size);
    send(socket_cliente, a_enviar, total_size, 0);

    log_info(logger, "Memoria: Envié instrucción tipo %d en respuesta al FETCH", inst->codigo);

    free(a_enviar);
    eliminar_paquete(paquete);
    list_destroy_and_destroy_elements(instrucciones, free);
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
