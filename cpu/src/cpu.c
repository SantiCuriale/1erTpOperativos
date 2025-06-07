#include "cpu.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <protocolo.h>
#include <op_code.h>
#include <commons/log.h>
#include <stdio.h>
#include <netdb.h>

int T_CICLO = 5000; // ????????? (a chequear)



void* serializar_pcb(t_pcb* pcb, int* size) {
    int tam = sizeof(int) * 3 + sizeof(estado_proceso_t);
    void* buffer = malloc(tam);
    int offset = 0;

    memcpy(buffer + offset, &(pcb->pid), sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &(pcb->tamanio), sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &(pcb->program_counter), sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &(pcb->estado), sizeof(estado_proceso_t));
    offset += sizeof(estado_proceso_t);

    *size = tam;
    return buffer;
}

// Función auxiliar: deserializar PCB
t_pcb deserializar_pcb(void* buffer) {
    t_pcb pcb;
    int offset = 0;

    memcpy(&(pcb.pid), buffer + offset, sizeof(int));
    offset += sizeof(int);

    memcpy(&(pcb.tamanio), buffer + offset, sizeof(int));
    offset += sizeof(int);

    memcpy(&(pcb.program_counter), buffer + offset, sizeof(int));
    offset += sizeof(int);

    memcpy(&(pcb.estado), buffer + offset, sizeof(estado_proceso_t));

    return pcb;
}


t_pcb recibir_pcb(int socket_dispatch, t_log* logger){
    int size;

    int cod_op = recibir_operacion(socket_dispatch, logger);

    if (cod_op != EJECUTAR_CONTEXTO) {
        log_error(logger, "Código inesperado recibido en CPU: %d", cod_op);
        t_pcb pcb_error = { .pid = -1, .program_counter = 0, .estado = ESTADO_NEW };
        return pcb_error;
    }

    void* buffer = recibir_buffer(&size, socket_dispatch);

    if (buffer == NULL) {
        log_error(logger, "CPU: Error al recibir buffer del PCB");
        t_pcb pcb_error = { .pid = -1, .program_counter = 0, .estado = ESTADO_NEW };
        return pcb_error;
    }

    t_pcb pcb = deserializar_pcb(buffer);
    free(buffer);

    log_info(logger, "Recibí PCB: PID=%d, PC=%d, ESTADO=%d", pcb.pid, pcb.program_counter, pcb.estado);
    return pcb;
}



void enviar_pcb(t_pcb* pcb, int socket_dispatch, t_log* logger) {
    int size;
    void* buffer = serializar_pcb(pcb, &size); // usamos la función correcta

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = DEVOLVER_CONTEXTO;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = size;
    paquete->buffer->stream = buffer;

    int total_bytes = size + sizeof(int) * 2;
    void* a_enviar = serializar_paquete(paquete, total_bytes);
    send(socket_dispatch, a_enviar, total_bytes, 0);

    log_info(logger, "CPU → Kernel: PCB PID=%d devuelto con estado %d", pcb->pid, pcb->estado);

    free(a_enviar);
    eliminar_paquete(paquete);
}



int fetch(int socket_memoria, int program_counter, t_log* logger, t_pcb* pcb) {
    log_info(logger, "## PID: %d - FETCH - Program Counter: %d", pcb->pid, program_counter);

    // Armar el paquete
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = FETCH;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &program_counter, sizeof(int));

    // Serializar y enviar
    int bytes = sizeof(int) * 2 + sizeof(int); // header + buffer size + data
    void* a_enviar = serializar_paquete(paquete, bytes);
    send(socket_memoria, a_enviar, bytes, 0);

    log_info(logger, "Pedido instrucción para PC=%d", program_counter);

    free(a_enviar);
    eliminar_paquete(paquete);

    // Ahora esperar la instrucción
    int cod_op = recibir_operacion(socket_memoria, logger);

    return cod_op; // decode_and_execute lo interpretará
}


void decode_and_execute(int cod_op, int socket , t_log* logger, t_pcb* pcb) {
    log_info(logger,"entre al decode");
    switch (cod_op) {
        case NOOP: {
            log_info(logger,"1 entre a noop");
            int cantidad = recibir_instruccion_con_int(socket);
            ejecutar_noop(cantidad,cod_op,logger,pcb);
            break;
        }        
        case GOTO: {
            log_info(logger,"2 entre a goto");
            int pc_nuevo = recibir_instruccion_con_int(socket);
            ejecutar_goto(pc_nuevo,cod_op,logger,pcb);
            return;
        }
        case READ: {
            log_info(logger,"3 entre a read");
            // t_instruc_read soli = recibir_instruc_read(socket);
            break;
        }
        case WRITE: {
            log_info(logger,"4 entre a write");
            break;
        }

        default:
            log_warning(logger, "Instruccion desconocida!!!!!!!!!!!!!!!!!!!!!");
            break;
    }


}

void ejecutar_noop (int cantidad,int cod_op ,t_log* logger,t_pcb* pcb){
    for (int i = 0; i < cantidad; i++) {
        usleep(T_CICLO);
    }
    log_info(logger, "## PID: %d - Ejecutando: NOOP - %d ", pcb->pid , cantidad);
    return;
}

void ejecutar_goto(int pc_nuevo,int cod_op ,t_log* logger,t_pcb* pcb){
    pcb->program_counter = pc_nuevo;
    log_info(logger, "## PID: %d - Ejecutando: GOTO - %d ", pcb->pid, pc_nuevo);
    return;
}

void traducir_direccion_logica(int dir_logica, int tam_pagina, int entradas_por_tabla, int niveles, t_log* logger) {
    int nro_pagina = dir_logica / tam_pagina;
    int desplazamiento = dir_logica % tam_pagina;

    log_info(logger, "Dirección lógica: %d", dir_logica);
    for (int nivel = 1; nivel <= niveles; nivel++) {
        int entrada = (nro_pagina / (int)pow(entradas_por_tabla, niveles - nivel)) % entradas_por_tabla;
        log_info(logger, "Nivel %d - Entrada: %d", nivel, entrada);
    }

    log_info(logger, "Desplazamiento: %d", desplazamiento);
}
