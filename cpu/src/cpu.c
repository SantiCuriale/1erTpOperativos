#include "cpu.h"
#include <tlb.h>
#include <cache.h>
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
extern bool cache_activada;
extern bool tlb_activada;

//todo esto nos lo pasa memoria x hanshake o funcion aparte
extern int TAM_PAGINA;
extern int ENTRADAS_POR_TABLA;
extern int CANT_NIVELES;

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


void decode_and_execute(int cod_op, int socket_mem ,int socket_kernel, t_log* logger, t_pcb* pcb) {
    switch (cod_op) {
        case NOOP: {
            log_info(logger,"1 entre a noop");
            int cantidad = recibir_instruccion_con_int(socket_mem);
            ejecutar_noop(cantidad,cod_op,logger,pcb);
            break;
        }        
        case GOTO: {
            log_info(logger,"2 entre a goto");
            int pc_nuevo = recibir_instruccion_con_int(socket_mem);
            ejecutar_goto(pc_nuevo,cod_op,logger,pcb);
            return;
        }
        case READ: {
            log_info(logger,"3 entre a read");
            t_instruc_read readin = recibir_instruc_read(socket_mem);
            ejecutar_read(&readin, logger, pcb, socket_mem);
            // t_instruc_read soli = recibir_instruc_read(socket);
            break; 
        }
        case WRITE: {
            log_info(logger,"4 entre a write");
            t_instruc_write writin = recibir_instruc_write(socket_mem);
            ejecutar_write(&writin, logger, pcb, socket_mem);
            break;
        }
        case IO: {
            log_info(logger, "5 entre a IO");

            t_peticion_io peticion = recibir_peticion_IO(socket_mem);

            // actualizo el estado del PCB a bloqueado
            pcb->estado = ESTADO_BLOCKED;

            // envio el PCB y la soli de IO al Kernel
            enviar_pcb(pcb, socket_kernel, logger);
            enviar_peticion_IO(&peticion, socket_kernel);

            log_info(logger, "## PID: %d - Ejecutando: IO - %d",pcb->pid,peticion.tiempo_io);
            break;
        }
        case INIT_PROC:{
            //nosotros aca recibiriamos 2 parametros, el aRcHivO de pSeUdOcOdIgO y el tamaño del proceso en memoria y lse lo mandamos devuelta a kernel al toque
            break;
        }
        case DUMP_MEMORY:{
            ejecutar_dump_memory(logger,pcb,socket_mem);
            break;
        }
        case EXIT:{
            ejecutar_exit(logger,pcb,socket_kernel);
            break;
        }
        default:
            log_warning(logger, "Instruccion desconocida!!!!!!!!!!!!!!!!!!!!!");
            break;
    }


}

void ejecutar_dump_memory(t_log* logger, t_pcb* pcb, int socket_memoria) {
    log_info(logger, "## PID: %d - Ejecutando: DUMP_MEMORY", pcb->pid);

    // enviar el PID a memoria  para el dump memory
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = DUMP_MEMORY;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &(pcb->pid), sizeof(int));

    int size_total = sizeof(int) * 3; // op_code + size + pid
    void* a_enviar = serializar_paquete(paquete, size_total);
    send(socket_memoria, a_enviar, size_total, 0);

    free(a_enviar);
    eliminar_paquete(paquete);
}

void ejecutar_exit (t_log* logger,t_pcb* pcb, int socket_kernel) {
    pcb->estado = ESTADO_EXIT;
    log_info(logger, "## PID: %d - Ejecutando: EXIT", pcb->pid );
    enviar_pcb(pcb,socket_kernel,logger);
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



void ejecutar_read(t_instruc_read* readin,t_log* logger, t_pcb* pcb, int* socket_memoria){
    
    int direccion_logica = readin->direccion;
    int tamanio =  readin->tamanio;

    log_info(logger, "## PID: %d - Ejecutando: READ - %d %d", pcb->pid, direccion_logica, tamanio);

    int direccion_fisica = mmu_traduccion(direccion_logica, logger, pcb, socket_memoria);
    
    // Enviar a Memoria
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = READ;
    paquete->buffer = malloc(sizeof(t_buffer));

    int payload_size = sizeof(int) * 2;
    void* buffer = malloc(payload_size);
    int offset = 0;
    memcpy(buffer + offset, &direccion_fisica, sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, &tamanio, sizeof(int));

    paquete->buffer->stream = buffer;
    paquete->buffer->size = payload_size;

    void* a_enviar = serializar_paquete(paquete, payload_size + sizeof(int) * 2);
    send(socket_memoria, a_enviar, payload_size + sizeof(int) * 2, 0);

    log_info(logger, "PID: %d - Acción: LEER - Dirección Física: %d", pcb->pid, direccion_fisica);

    // Recibir dato
    int size_valor;
    char* valor = recibir_buffer(&size_valor, socket_memoria);
    log_info(logger, "PID: %d - Valor Leído: %s", pcb->pid, valor);

    free(valor);
    free(a_enviar);
    eliminar_paquete(paquete);
} // Memoria tiene que devolver el valor y lo leemos en el ultimno log_info




void ejecutar_write(t_instruc_write* writin, t_log* logger, t_pcb* pcb , int socket_memoria){
    int direccion_logica = writin->direccion;
    char* datos = writin->datos;

    log_info(logger, "## PID: %d - Ejecutando: WRITE - Dirección: %d - Datos: %s",
                        pcb->pid,                       direccion_logica,   datos);

    int direccion_fisica = mmu_traduccion(direccion_logica, logger, pcb, socket_memoria);

    // Enviar a Memoria
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = WRITE;
    paquete->buffer = malloc(sizeof(t_buffer));

    int size_datos = strlen(datos) + 1; // +1 por el \0
    int payload_size = sizeof(int) + size_datos;
    void* buffer = malloc(payload_size);

    int offset = 0;
    memcpy(buffer + offset, &direccion_fisica, sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, datos, size_datos); // copia string completo

    paquete->buffer->stream = buffer;
    paquete->buffer->size = payload_size;

    void* a_enviar = serializar_paquete(paquete, payload_size + sizeof(int)*2);
    send(socket_memoria, a_enviar, payload_size + sizeof(int)*2, 0);

    log_info(logger, "PID: %d - Acción: ESCRIBIR - Dirección Física: %d - Datos: %s", 
             pcb->pid, direccion_fisica, datos);

    // Esperar respuesta de mem (un tipo mensaje literal "OK")
    int size_respuesta;
    char* respuesta = recibir_buffer(&size_respuesta, socket_memoria);
    log_info(logger, "PID: %d - Respuesta de Memoria: %s", pcb->pid, respuesta);

    free(respuesta);
    free(a_enviar);
    eliminar_paquete(paquete);
} // Le mandamos donde escribir, memoria escribe y nos confirma la escritura con el mensaje "OK"





int mmu_traduccion(int direccion_logica, t_log* logger, t_pcb* pcb, int socket_memoria) {
    int nro_pagina = direccion_logica / TAM_PAGINA;
    int desplazamiento = direccion_logica % TAM_PAGINA;

    // Buscar en TLB
    bool hit = false;
    int marco = consultar_tlb(pcb->pid, nro_pagina, logger, &hit);
    if (hit) {
        log_info(logger, "PID: %d - TLB HIT - Pagina: %d", pcb->pid, nro_pagina);
        return marco * TAM_PAGINA + desplazamiento;
    }

    log_info(logger, "PID: %d - TLB MISS - Pagina: %d", pcb->pid, nro_pagina);

    // Pedir marco a Memoria
    marco = pedir_marco_a_memoria(pcb->pid, nro_pagina, socket_memoria);

    // Agregar a TLB
    agregar_a_tlb(pcb->pid, nro_pagina, marco, logger);

    log_info(logger, "PID: %d - OBTENER MARCO - Página: %d - Marco: %d", pcb->pid, nro_pagina, marco);

    return marco * TAM_PAGINA + desplazamiento;
    
} 

int pedir_marco_a_memoria(int pid, int nro_pagina, int socket_memoria) {
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = PEDIR_MARCO;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int) * 2;

    void* stream = malloc(paquete->buffer->size);
    memcpy(stream, &pid, sizeof(int));
    memcpy(stream + sizeof(int), &nro_pagina, sizeof(int));
    paquete->buffer->stream = stream;

    int size_total = sizeof(int) * 2 + paquete->buffer->size;
    void* serializado = serializar_paquete(paquete, size_total);
    send(socket_memoria, serializado, size_total, 0);

    int size;
    void* buffer = recibir_buffer(&size, socket_memoria);
    int marco;
    memcpy(&marco, buffer, sizeof(int));

    free(buffer);
    free(serializado);
    eliminar_paquete(paquete);
    return marco;
}

void handshake_de_cpu(int socket_memoria, t_log* logger, int* TAM_PAGINA){
    int op = HANDSHAKE_CPU;
    send(socket_memoria, &op, sizeof(int), 0);

    // Esperar la respuesta
    int cod_op = recibir_operacion(socket_memoria, logger);
    if (cod_op != HANDSHAKE_RESPUESTA) {
        log_error(logger, "No recibí handshake de Memoria");
        exit(EXIT_FAILURE);
    }

    t_hand_inicial_cpu_mem variables = recibir_datos_iniciales_cpu(socket_memoria);

    TAM_PAGINA = variables.tamanio_pag;
    CANT_NIVELES = variables.cant_niveles;
    ENTRADAS_POR_TABLA = variables.entradas_por_tabla;

    log_info(logger, "TAM_PAGINA : %d | CANT_NIVELES : %d | ENTRADAS_POR_TABLA : %d", TAM_PAGINA,CANT_NIVELES,ENTRADAS_POR_TABLA);
}


// Creo que es la funcion mas AL PEDO que hice jamas
// void traducir_direccion_logica(int dir_logica, int tam_pagina, int entradas_por_tabla, int niveles, t_log* logger) {
//     int nro_pagina = dir_logica / tam_pagina;
//     int desplazamiento = dir_logica % tam_pagina;

//     log_info(logger, "Dirección lógica: %d", dir_logica);
//     for (int nivel = 1; nivel <= niveles; nivel++) {
//         int entrada = (nro_pagina / (int)pow(entradas_por_tabla, niveles - nivel)) % entradas_por_tabla;
//         log_info(logger, "Nivel %d - Entrada: %d", nivel, entrada);
//     }

//     log_info(logger, "Desplazamiento: %d", desplazamiento);
// }
