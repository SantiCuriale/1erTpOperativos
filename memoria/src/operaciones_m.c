#include "operaciones_m.h"
#include <stdlib.h>
#include <protocolo.h>
#include <commons/log.h>
#include <string.h>
#include <math.h>
#include <commons/collections/list.h>
#include <socket_utils.h>


extern int tam_pagina;
extern int entradas_por_tabla;
extern int cantidad_niveles;
extern void* memoria_usuario;
extern bool* bitmap_marcos;
extern int cantidad_marcos;
extern t_list* lista_procesos;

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

t_proceso* buscar_proceso(int pid) {
    for (int i = 0; i < list_size(lista_procesos); i++) {
        t_proceso* p = list_get(lista_procesos, i);
        if (p->pid == pid)
            return p;
    }
    return NULL;
}

void manejar_iniciar_proceso(int socket_cliente, t_log* logger) {
    int pid;
    int tamanio;

    if (recv(socket_cliente, &pid, sizeof(int), 0) <= 0) {
        log_error(logger, "Fallo al recibir PID");
        return;
    }

    if (recv(socket_cliente, &tamanio, sizeof(int), 0) <= 0) {
        log_error(logger, "Fallo al recibir tamaño del proceso");
        return;
    }

    log_info(logger, "## PID: %d - Proceso Creado - Tamaño: %d", pid, tamanio);

    int paginas_necesarias = ceil((double)tamanio / tam_pagina);

    // Verificar marcos disponibles
    int libres = 0;
    for (int i = 0; i < cantidad_marcos; i++) {
        if (!bitmap_marcos[i]) libres++;
    }

    if (libres < paginas_necesarias) {
        log_warning(logger, "No hay marcos suficientes para PID %d", pid);
        char* msg = "FAIL";
        send(socket_cliente, msg, strlen(msg) + 1, 0);
        return;
    }

    // Crear proceso
    t_proceso* proceso = malloc(sizeof(t_proceso));
    proceso->pid = pid;
    proceso->tamanio = tamanio;
    proceso->paginas = list_create();

    for (int i = 0; i < paginas_necesarias; i++) {
        t_pagina* pagina = malloc(sizeof(t_pagina));

        // Buscar marco libre
        int marco = -1;
        for (int j = 0; j < cantidad_marcos; j++) {
            if (!bitmap_marcos[j]) {
                marco = j;
                bitmap_marcos[j] = true;
                break;
            }
        }

        pagina->marco = marco;
        pagina->presente = true;
        pagina->modificada = false;
        pagina->uso = false;

        list_add(proceso->paginas, pagina);
    }

    list_add(lista_procesos, proceso);

    char* mensaje_ok = "OK";
    send(socket_cliente, mensaje_ok, strlen(mensaje_ok) + 1, 0);
}


void leer_memoria(int pid, int direccion_logica, void* destino, int tamanio, t_log* logger) {
    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "PID %d no encontrado en leer_memoria", pid);
        return;
    }

    int nro_pagina = direccion_logica / tam_pagina;
    int desplazamiento = direccion_logica % tam_pagina;

    t_pagina* pagina = list_get(proceso->paginas, nro_pagina);

    if (!pagina->presente) {
        log_warning(logger, "PID %d - Página %d no presente", pid, nro_pagina);
        return;
    }

    int marco = pagina->marco;
    int direccion_fisica = marco * tam_pagina + desplazamiento;

    memcpy(destino, memoria_usuario + direccion_fisica, tamanio);

    log_info(logger, "## PID: %d - Lectura - Dir. Fisica: %d", pid, direccion_fisica);
}


void escribir_memoria(int pid, int direccion_logica, void* origen, int tamanio, t_log* logger) {
    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "PID %d no encontrado en escribir_memoria", pid);
        return;
    }

    int nro_pagina = direccion_logica / tam_pagina;
    int desplazamiento = direccion_logica % tam_pagina;

    t_pagina* pagina = list_get(proceso->paginas, nro_pagina);

    if (!pagina->presente) {
        log_warning(logger, "PID %d - Página %d no presente", pid, nro_pagina);
        return;
    }

    int marco = pagina->marco;
    int direccion_fisica = marco * tam_pagina + desplazamiento;

    memcpy(memoria_usuario + direccion_fisica, origen, tamanio);
    pagina->modificada = true;

    log_info(logger, "## PID: %d - Escritura - Dir. Fisica: %d", pid, direccion_fisica);
} // FALTA QUE DEVUELVA UN MENSAJE DE "OK" PRA CONFIRMAR ESCRITURA, (A CPU)



void manejar_espacio_libre(int socket_cliente, t_log* logger){
    int espacio_mock = 2048; //valor mock
    send(socket_cliente, &espacio_mock, sizeof(int), 0);
    log_info(logger, "Respondí espacio libre: %d", espacio_mock);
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

void handshake_memoria(t_log* logger, int socket_cliente, int tam_pagina){
	log_info(logger, "Recibí handshake desde CPU");

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = HANDSHAKE_RESPUESTA;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &tam_pagina, sizeof(int));

    int size_total = sizeof(int) * 2 + sizeof(int); // cod_op + size + int
    void* a_enviar = serializar_paquete(paquete, size_total);
    send(socket_cliente, a_enviar, size_total, 0);

    log_info(logger, "Memoria → CPU: Enviado tamaño de página = %d", tam_pagina);

    free(a_enviar);
    eliminar_paquete(paquete);
}


// PARA EL MEMORY DUMP, RECIBEN EL OP_CODE, EL INT DEL PID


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
