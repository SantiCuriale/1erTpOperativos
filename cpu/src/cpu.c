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

    // Armar el paquete con PID y PC
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = FETCH;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int) * 2;
    paquete->buffer->stream = malloc(paquete->buffer->size);

    int offset = 0;
    memcpy(paquete->buffer->stream + offset, &(pcb->pid), sizeof(int));
    offset += sizeof(int);
    memcpy(paquete->buffer->stream + offset, &program_counter, sizeof(int));

    // Serializar y enviar
    int total_bytes = sizeof(int) * 2 + paquete->buffer->size; // op_code + size + data
    void* a_enviar = serializar_paquete(paquete, total_bytes);
    send(socket_memoria, a_enviar, total_bytes, 0);

    log_info(logger, "CPU → Memoria: FETCH enviado para PID=%d, PC=%d", pcb->pid, program_counter);

    free(a_enviar);
    eliminar_paquete(paquete);

    // Esperar el código de operación de la instrucción que responde Memoria
    int cod_op = recibir_operacion(socket_memoria, logger);
    return cod_op;
}

//  int pid, pc;
//  void* buffer = recibir_buffer(&size, socket_cpu);
//  memcpy(&pid, buffer, sizeof(int));
//  memcpy(&pc, buffer + sizeof(int), sizeof(int));

// esto es para recibirlo desde memoria

void decode_and_execute(int cod_op, int socket_mem ,int socket_kernel, t_log* logger, t_pcb* pcb) {
    switch (cod_op) {
        case NOOP: {
            log_info(logger,"1 entre a noop");
            //int cantidad = recibir_instruccion_con_int(socket_mem);
            ejecutar_noop(1,cod_op,logger,pcb);
            return;
        }        
        case GOTO: {
            log_info(logger,"2 entre a goto");
            int pc_nuevo = recibir_instruccion_con_int(socket_mem);
            ejecutar_goto(pc_nuevo,cod_op,logger,&pcb);
            return;
        }
        case READ: {
            log_info(logger,"3 entre a read");
            t_instruc_read readin = recibir_instruc_read(socket_mem);
            ejecutar_read(&readin, logger, pcb, socket_mem);
            return; 
        }
        case WRITE: {
            log_info(logger,"4 entre a write");
            t_instruc_write writin = recibir_instruc_write(socket_mem);
            ejecutar_write(&writin, logger, pcb, socket_mem);
            return;
        }
        case IO: {
            log_info(logger, "5 entre a IO");

            t_instruc_io instruccion = recibir_instruct_io(socket_mem);

            pcb->estado = ESTADO_BLOCKED;

            // Enviar PCB a Kernel
            enviar_pcb(pcb, socket_kernel, logger);

            // Enviar la instruccion IO tal cual
            enviar_instruct_io(&instruccion, socket_kernel);

            log_info(logger, "## PID: %d - Ejecutando: IO - Dispositivo: %s - Tiempo: %d",
                    pcb->pid, instruccion.dispositivo, instruccion.tiempo);

            free(instruccion.dispositivo); 
            break;
        }
        case INIT_PROC:{
            log_info(logger, "6 entre a INIT_PROC");
            t_instruc_init_proc proc = recibir_instruc_init_proc(socket_mem);
            ejecutar_init_proc(proc, socket_kernel, logger, pcb);
            break;
        }
        case DUMP_MEMORY:{
            log_info(logger, "7 entre a DUMP_MEMORY");            
            ejecutar_dump_memory(logger,pcb,socket_mem);
            break;
        }
        case EXIT:{
            log_info(logger, "8 entre a EXIT");
            ejecutar_exit(logger,pcb,socket_kernel, socket_mem);
            break;
        }
        default:
            log_warning(logger, "Instruccion desconocida!!!!!!!!!!!!!!!!!!!!!");
            break;
    }
}

// ejecutar_init_proc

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

void ejecutar_exit (t_log* logger,t_pcb* pcb, int socket_kernel, int socket_memoria) {
    pcb->estado = ESTADO_EXIT;
    log_info(logger, "## PID: %d - Ejecutando: EXIT", pcb->pid );

    if(cache_activada){
        limpiar_cache_de_proceso(pcb->pid, logger, socket_memoria);
    }

    if(tlb_activada){
        limpiar_tlb_de_proceso(pcb->pid, logger);
    }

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

void ejecutar_init_proc(t_instruc_init_proc proc, int socket_kernel, t_log* logger, t_pcb* pcb){
    log_info(logger, "## PID: %d - Ejecutando: INIT_PROC - %s - %d", pcb->pid, proc.archivo_pseudo, proc.tamanio);
    enviar_instruc_init_proc(&proc, socket_kernel);
}

void ejecutar_read(t_instruc_read* readin,t_log* logger, t_pcb* pcb, int socket_memoria){
    
    int direccion_logica = readin->direccion;
    int tamanio = readin->tamanio;

    log_info(logger, "## PID: %d - Ejecutando: READ - %d %d", pcb->pid, direccion_logica, tamanio);

    int numero_pagina = floor(direccion_logica / TAM_PAGINA);
    int desplazamiento = direccion_logica % TAM_PAGINA;


    if(cache_activada){
        bool hit_cache = false;
        void* contenido = leer_de_cache(pcb->pid, numero_pagina, &hit_cache);

        if(hit_cache){
            log_info(logger, "CACHE HIT - PID: %d - Página: %d", pcb->pid, numero_pagina);

            char* valor_leido = malloc(tamanio + 1);
            memcpy(valor_leido, contenido + desplazamiento, tamanio);
            valor_leido[tamanio] = '\0';

            log_info(logger, "PID: %d - Valor Leído desde CACHE: %s", pcb->pid, valor_leido);
            free(valor_leido);
            return;
        }
    }

    int direccion_fisica = mmu_traduccion(direccion_logica, logger, &pcb, socket_memoria);

    // Enviar a Memoria: PID + Dirección Física + Tamaño
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = READ;
    paquete->buffer = malloc(sizeof(t_buffer));

    int payload_size = sizeof(int) * 3;
    void* buffer = malloc(payload_size);
    int offset = 0;
    memcpy(buffer + offset, &pcb->pid, sizeof(int));
    offset += sizeof(int);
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

    
    if (cache_activada) {
        // Para poder escribir en cache, necesitamos los datos de toda la página
        // Entonces pedimos explícitamente a memoria el contenido completo de la página

        int direccion_fisica_base = direccion_fisica - desplazamiento;

        // Enviar solicitud especial tipo "DAME_PAGINA"
        t_paquete* pedir_pagina = malloc(sizeof(t_paquete));
        pedir_pagina->codigo_operacion = LEER_PAGINA_COMPLETA;
        pedir_pagina->buffer = malloc(sizeof(t_buffer));
        pedir_pagina->buffer->size = sizeof(int); // dirección física base
        pedir_pagina->buffer->stream = malloc(sizeof(int));
        memcpy(pedir_pagina->buffer->stream, &direccion_fisica_base, sizeof(int));

        void* serializado = serializar_paquete(pedir_pagina, sizeof(int)*3);
        send(socket_memoria, serializado, sizeof(int)*3, 0);

        free(serializado);
        eliminar_paquete(pedir_pagina);

        int size_pagina;
        void* pagina_completa = recibir_buffer(&size_pagina, socket_memoria);

        escribir_en_cache(pcb->pid, numero_pagina, pagina_completa, logger, socket_memoria);

        free(pagina_completa);
    }

    free(valor);
    free(a_enviar);
    eliminar_paquete(paquete);
} // Memoria tiene que devolver el valor y lo leemos en el ultimno log_info


void ejecutar_write(t_instruc_write* writin, t_log* logger, t_pcb* pcb , int socket_memoria) {
    int direccion_logica = writin->direccion;
    char* datos = writin->datos;

    log_info(logger, "## PID: %d - Ejecutando: WRITE - Dirección: %d - Datos: %s",
             pcb->pid, direccion_logica, datos);

    int nro_pagina = direccion_logica / TAM_PAGINA;
    int desplazamiento = direccion_logica % TAM_PAGINA;

    if (cache_activada) {
        bool hit = false;
        void* contenido = leer_de_cache(pcb->pid, nro_pagina, &hit);

        if (hit) {
            memcpy((char*)contenido + desplazamiento, datos, strlen(datos) + 1);
            log_info(logger, "PID: %d - WRITE en caché - Página: %d - Offset: %d - Dato: %s",
                     pcb->pid, nro_pagina, desplazamiento, datos);
            return;
        }
    }

    // Traducción
    int direccion_fisica = mmu_traduccion(direccion_logica, logger, pcb, socket_memoria);

    // Serialización del paquete
    int size_datos = strlen(datos) + 1; // Incluye el '\0'
    int payload_size = sizeof(int) + sizeof(int) + size_datos; // pid + dir física + datos

    void* buffer = malloc(payload_size);
    int offset = 0;

    memcpy(buffer + offset, &pcb->pid, sizeof(int));
    offset += sizeof(int);

    memcpy(buffer + offset, &direccion_fisica, sizeof(int));
    offset += sizeof(int);

    memcpy(buffer + offset, datos, size_datos);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = WRITE;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->stream = buffer;
    paquete->buffer->size = payload_size;

    void* a_enviar = serializar_paquete(paquete, payload_size + sizeof(int)*2);
    send(socket_memoria, a_enviar, payload_size + sizeof(int)*2, 0);

    log_info(logger, "PID: %d - Acción: ESCRIBIR - Dirección Física: %d - Datos: %s",
             pcb->pid, direccion_fisica, datos);

    // Recibir confirmación de Memoria
    int size_respuesta;
    char* respuesta = recibir_buffer(&size_respuesta, socket_memoria);
    log_info(logger, "PID: %d - Respuesta de Memoria: %s", pcb->pid, respuesta);

    // Escribir en cache si corresponde
    if (cache_activada) {
        escribir_en_cache(pcb->pid, nro_pagina, datos, logger, socket_memoria);
    }

    // Liberar recursos
    free(respuesta);
    free(a_enviar);
    eliminar_paquete(paquete);
}


int mmu_traduccion(int direccion_logica, t_log* logger, t_pcb* pcb, int socket_memoria) {
    int nro_pagina = floor(direccion_logica / TAM_PAGINA);
    int desplazamiento = direccion_logica % TAM_PAGINA;

    // Buscar en TLB
    if(tlb_activada){
        bool hit = false;
        int marco = consultar_tlb(pcb->pid, nro_pagina, logger, &hit);
        if (hit) {
            log_info(logger, "PID: %d - TLB HIT - Pagina: %d", pcb->pid, nro_pagina);
            return marco * TAM_PAGINA + desplazamiento;
        }

    log_info(logger, "PID: %d - TLB MISS - Pagina: %d", pcb->pid, nro_pagina);

    }
    
    // Pag. multinivel
    int entrada = 0;
    int tabla_actual = pcb->pid;  // Memoria espera el PID como tabla raíz

    for (int nivel = 0; nivel < CANT_NIVELES; nivel++) {
        entrada = (nro_pagina / (int)pow(ENTRADAS_POR_TABLA, (CANT_NIVELES - nivel - 1))) % ENTRADAS_POR_TABLA; 

        // Armar paquete
        t_paquete* paquete = malloc(sizeof(t_paquete));
        paquete->codigo_operacion = OBTENER_TABLA_O_MARCO;
        paquete->buffer = malloc(sizeof(t_buffer));
        paquete->buffer->size = sizeof(int) * 2;
        void* stream = malloc(paquete->buffer->size);

        memcpy(stream, &tabla_actual, sizeof(int));
        memcpy(stream + sizeof(int), &entrada, sizeof(int));

        paquete->buffer->stream = stream;

        // Enviar
        int size_total = sizeof(int) * 2 + paquete->buffer->size;
        void* a_enviar = serializar_paquete(paquete, size_total);
        send(socket_memoria, a_enviar, size_total, 0);

        // Recibir respuesta
        int size_resp;
        void* respuesta = recibir_buffer(&size_resp, socket_memoria);
        int resultado;
        memcpy(&resultado, respuesta, sizeof(int));

        free(a_enviar);
        free(respuesta);
        eliminar_paquete(paquete);

        tabla_actual = resultado;
    }

    int marco = tabla_actual;

    // Agregar a TLB
    if (tlb_activada){
        agregar_a_tlb(pcb->pid, nro_pagina, marco, logger);
    }

    log_info(logger, "PID: %d - OBTENER MARCO - Página: %d - Marco: %d", pcb->pid, nro_pagina, marco);

    return marco * TAM_PAGINA + desplazamiento;
    
} 

void handshake_de_cpu_memoria(int socket_memoria, t_log* logger, int* TAM_PAGINA){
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

void handshake_de_cpu_kernel(int socket_cliente, t_log* logger, char* identificador){
    t_paquete *paquete = malloc(sizeof(t_paquete));

	paquete->codigo_operacion = HANDSHAKE_CPU;
	paquete->buffer = malloc(sizeof(t_buffer));
	paquete->buffer->size = strlen(identificador) + 1;
	paquete->buffer->stream = malloc(paquete->buffer->size);
	memcpy(paquete->buffer->stream, identificador, paquete->buffer->size);

	int bytes = paquete->buffer->size + 2 * sizeof(int);

	void *a_enviar = serializar_paquete(paquete, bytes);

	send(socket_cliente, a_enviar, bytes, 0);

	free(a_enviar);
	eliminar_paquete(paquete);
}

void escribir_en_memoria_fisica(int pid, int pagina, void* datos, int socket_memoria, t_log* logger) {
    int direccion_logica = pagina * TAM_PAGINA;

    // Usamos la MMU para obtener la dirección física
    int direccion_fisica = mmu_traduccion(direccion_logica, logger, &(t_pcb){ .pid = pid }, socket_memoria);

    // Armar el paquete WRITE
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = WRITE;
    paquete->buffer = malloc(sizeof(t_buffer));

    int size_datos = TAM_PAGINA; // Se asume que 'datos' es el contenido completo de la página
    int payload_size = sizeof(int) + size_datos;
    void* buffer = malloc(payload_size);

    int offset = 0;
    memcpy(buffer + offset, &direccion_fisica, sizeof(int));
    offset += sizeof(int);
    memcpy(buffer + offset, datos, size_datos);

    paquete->buffer->stream = buffer;
    paquete->buffer->size = payload_size;

    void* a_enviar = serializar_paquete(paquete, payload_size + sizeof(int) * 2);
    send(socket_memoria, a_enviar, payload_size + sizeof(int) * 2, 0);

    log_info(logger, "CACHE ➜ MEMORIA - Escritura final - PID: %d, Página: %d, Dirección Física: %d", pid, pagina, direccion_fisica);

    // Esperamos el OK de Memoria
    int size_respuesta;
    char* respuesta = recibir_buffer(&size_respuesta, socket_memoria);
    log_info(logger, "Memoria respondió a escritura final: %s", respuesta);

    free(respuesta);
    free(a_enviar);
    eliminar_paquete(paquete);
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
