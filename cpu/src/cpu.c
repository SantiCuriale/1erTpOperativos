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



char* fetch(int socket_memoria, int program_counter, t_log* logger, t_pcb pcb) {
    // Mando solicitud a Memoria
    log_info(logger, "## PID: %d - FETCH - Program Counter: %d", pcb.pid, program_counter);
    enviar_mensaje((char*)&program_counter, socket_memoria, logger);
    log_info(logger, "Pedido instrucción para PC=%d", program_counter);

    // Recibo instrucción
    int cod_op = recibir_operacion(socket_memoria, logger);

    if (cod_op != MENSAJE) {
        log_error(logger, "Esperaba MENSAJE, recibí otro código: %d", cod_op);
        return NULL;
    }

    int size;
    char* instruccion = recibir_buffer(&size, socket_memoria);

    log_info(logger, "Instrucción recibida: %s", instruccion);
    return instruccion;
}

void decode_and_execute(char* instruccion, t_log* logger, t_pcb* pcb) {
    char instruccion_copia[256];
    strcpy(instruccion_copia, instruccion);

    char* comando = strtok(instruccion_copia, " ");
    char* arg1 = strtok(NULL, " ");
    char* arg2 = strtok(NULL, " ");

    log_info(logger, "## PID: %d - Ejecutando: %s %s %s", pcb->pid, comando, arg1 ? arg1 : "", arg2 ? arg2 : "");

    if (strcmp(comando, "NO_OP") == 0) {
        sleep(1);
    }
    else if (strcmp(comando, "GOTO") == 0 && arg1 != NULL) {
        int nuevo_pc = atoi(arg1);
        pcb->program_counter = nuevo_pc;
        return; // no sumar 1 al final del ciclo
    }
    else if (strcmp(comando, "EXIT") == 0) {
        pcb->estado = ESTADO_EXIT;
    }
    else if (strcmp(comando, "IO") == 0 && arg2 != NULL) {
        pcb->estado = ESTADO_BLOCKED;
        log_info(logger, "Simulando IO: %s %s", arg1, arg2);
    }
    else {
        log_warning(logger, "Instrucción desconocida: %s", comando);
    }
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
