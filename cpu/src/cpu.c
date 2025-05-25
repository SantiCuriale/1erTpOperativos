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


t_pcb recibir_pcb(int socket_dispatch, t_log* logger){
    t_pcb pcb;

    int buffer[2];
    recv(socket_dispatch, buffer, sizeof(buffer), MSG_WAITALL);

    pcb.pid = buffer[0];
    pcb.program_counter = buffer[1];

    log_info(logger, "Recibí PCB: PID=%d, PC=%d", pcb.pid, pcb.program_counter);

    return pcb;
}

void enviar_pcb(t_pcb* pcb, int socket_dispatch) {
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = DEVOLVER_CONTEXTO;

    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->size = sizeof(int) * 3 + sizeof(estado_proceso_t);
    buffer->stream = malloc(buffer->size);

    int offset = 0;
    memcpy(buffer->stream + offset, &(pcb->pid), sizeof(int));
    offset += sizeof(int);
    int tamanio_fake = 64; // O un valor que kernel use — solo por compatibilidad
    memcpy(buffer->stream + offset, &tamanio_fake, sizeof(int));
    offset += sizeof(int);
    memcpy(buffer->stream + offset, &(pcb->program_counter), sizeof(int));
    offset += sizeof(int);
    memcpy(buffer->stream + offset, &(pcb->estado), sizeof(estado_proceso_t));

    paquete->buffer = buffer;

    int bytes = buffer->size + 2 * sizeof(int);
    void* a_enviar = serializar_paquete(paquete, bytes);
    send(socket_dispatch, a_enviar, bytes, 0);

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
