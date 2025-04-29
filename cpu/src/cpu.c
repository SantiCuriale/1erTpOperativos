#include "cpu.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <protocolo.h>
#include <op_code.h>
#include <commons/log.h>

t_pcb recibir_pcb(int socket_dispatch, t_log* logger){
    t_pcb pcb;

    int buffer[2];
    recv(socket_dispatch, buffer, sizeof(buffer), MSG_WAITALL);

    pcb.pid = buffer[0];
    pcb.program_counter = buffer[1];

    log_info(logger, "Recibí PCB: PID=%d, PC=%d", pcb.pid, pcb.program_counter);

    return pcb;
}

char* fetch(int socket_memoria, int program_counter, t_log* logger) {
    // Mando solicitud a Memoria
    enviar_mensaje((char*)&program_counter, socket_memoria, logger); // Esto puede variar dependiendo del protocolo real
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
    log_info(logger, "Decodificando y ejecutando: %s", instruccion);

    if (strcmp(instruccion, "NO_OP") == 0) {
        sleep(1); // Simula hacer nada 1 segundo
    }
    else if (strcmp(instruccion, "EXIT") == 0) {
        log_info(logger, "EXIT: Proceso terminado");
        // En el proyecto real deberías avisar al Kernel
    }
    else if (strncmp(instruccion, "IO", 2) == 0) {
        log_info(logger, "Simulando IO...");
        // Podrías parsear el tiempo del IO y simularlo
    }
    else {
        log_warning(logger, "Instrucción no reconocida: %s", instruccion);
    }
}

bool check_interrupt(int socket_interrupt, t_log* logger) {
    int cod_op;
    int result = recv(socket_interrupt, &cod_op, sizeof(int), MSG_DONTWAIT);

    if (result > 0) {
        log_warning(logger, "¡Interrupción recibida! Código: %d", cod_op);
        return true;
    }

    return false;
}