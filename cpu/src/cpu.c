#include "cpu.h"
#include <stdlib.h>
#include <string.h>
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


char* fetch(int socket_memoria, int program_counter, t_log* logger) {
    // Mando solicitud a Memoria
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

void decode_and_execute(char* instruccion, t_log* logger) {
    log_info(logger, "Ejecutando: %s", instruccion);

    if (strcmp(instruccion, "NO_OP") == 0) {
        sleep(1); // Simula hacer nada 1 segundo
    }
    else if (strcmp(instruccion, "EXIT") == 0) {
        log_info(logger, "EXIT: Proceso terminado");
        // Hay q avisar al Kernel
    }
    else if (strncmp(instruccion, "IO", 2) == 0) {
        log_info(logger, "Simulando IO...");
        // Podrías parsear el tiempo del IO y simularlo
    }
    else {
        log_warning(logger, "Instrucción no reconocida: %s", instruccion);
    }
}
