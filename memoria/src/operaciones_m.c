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
//t_list* lista_entradas_swap;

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
    t_proceso_arch proceso_archivo;

    proceso_archivo = recibir_proceso(socket_cliente);

    int pid = proceso_archivo.pid;
    int tamanio = proceso_archivo.tamanio;
    char* archivo = strdup(proceso_archivo.arch);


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
    int pid;
    int pc;
    int size;

    // Recibir PID y PC en un mismo buffer
    void* buffer = recibir_buffer(&size, socket_cliente);
    int desplazamiento = 0;

    memcpy(&pid, buffer + desplazamiento, sizeof(int));
    desplazamiento += sizeof(int);
    memcpy(&pc, buffer + desplazamiento, sizeof(int));
    free(buffer);

    log_info(logger, "Memoria: Recibí FETCH con PID = %d y PC = %d", pid, pc);

    // Obtener lista de instrucciones mock (en una versión real buscarías por PID)
    t_list* instrucciones = crear_mock_instrucciones(); // !cambiar por las reales asociadas al PID! IMPORTANTRE

    if (pc >= list_size(instrucciones)) {
        log_warning(logger, "PC fuera de rango");
        list_destroy_and_destroy_elements(instrucciones, free);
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
            t_instruc_write* w = (t_instruc_write*)inst->instruccion;
            buffer_size = sizeof(int) + strlen(w->datos) + 1;
            buffer_serializado = serializar_instruct_write(w);
            break;
        }

        case IO: {
        t_instruc_io* io = (t_instruc_io*)inst->instruccion;
        buffer_size = sizeof(int) + strlen(io->dispositivo) + 1;
        buffer_serializado = serializar_instruct_io(io);
        break;
        }

        case INIT_PROC: {
            t_instruc_init_proc* init = (t_instruc_init_proc*)inst->instruccion;
            buffer_serializado = serializar_instruc_init_proc(init, &buffer_size);
            break;
        }

        case EXIT:
        case DUMP_MEMORY:
            buffer_size = 0;
            buffer_serializado = NULL;
            break;

        default:
            log_error(logger, "Operación no soportada en FETCH");
            list_destroy_and_destroy_elements(instrucciones, free);
            return;
    } // dependiendo del cod_op elige como serializar y desp metemos en el buffer

    paquete->buffer->size = buffer_size;
    paquete->buffer->stream = buffer_serializado;

    int total_size = sizeof(int) * 2 + buffer_size;
    void* a_enviar = serializar_paquete(paquete, total_size);
    send(socket_cliente, a_enviar, total_size, 0);

    log_info(logger, "Memoria: Envie instruccion tipo %d en respuesta al FETCH para PID %d", inst->codigo, pid);

    free(a_enviar);
    eliminar_paquete(paquete);
    list_destroy_and_destroy_elements(instrucciones, free);
}

void handshake_memoria(t_log* logger, int socket_cliente, int tam_pagina, int entradas_por_tabla, int cant_niveles) {
	log_info(logger, "Recibi handshake desde CPU");

	t_hand_inicial_cpu_mem datos;
	datos.tamanio_pag = tam_pagina;
	datos.entradas_por_tabla = entradas_por_tabla;
	datos.cant_niveles = cant_niveles;

	enviar_datos_iniciales_cpu(HANDSHAKE_RESPUESTA, datos, socket_cliente);

	log_info(logger, "Memoria → CPU: Enviado tamaño de pagina = %d, entradas por tabla = %d, niveles = %d", datos.tamanio_pag, datos.entradas_por_tabla, datos.cant_niveles);
}


void dump_memoria(uint32_t pid, t_log* logger) {
    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "PID %d no encontrado para dump", pid);
        return;
    }

    time_t ahora = time(NULL);
    char nombre_archivo[64];
    snprintf(nombre_archivo, sizeof(nombre_archivo), "%d-%ld.dmp", pid, ahora);

    FILE* dump = fopen(nombre_archivo, "wb");
    if (!dump) {
        log_error(logger, "Error al crear archivo de dump");
        return;
    }

    for (int i = 0; i < list_size(proceso->paginas); i++) {
        t_pagina* pagina = list_get(proceso->paginas, i);
        if (pagina->presente && pagina->marco != -1) {
            void* origen = memoria_usuario + (pagina->marco * tam_pagina);
            fwrite(origen, tam_pagina, 1, dump);
        }
    }

    fclose(dump);
    log_info(logger, "## PID: %d - Memory Dump generado en: %s", pid, nombre_archivo);
}

void finalizar_proceso(uint32_t pid, t_log* logger) {
    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "PID %d no encontrado en finalizar_proceso", pid);
        return;
    }

    int paginas_liberadas = 0;

    for (int i = 0; i < list_size(proceso->paginas); i++) {
        t_pagina* pagina = list_get(proceso->paginas, i);
        if (pagina->presente && pagina->marco != -1) {
            bitmap_marcos[pagina->marco] = false;
            paginas_liberadas++;
        }
        free(pagina);
    }

    list_destroy(proceso->paginas);

    // Eliminar proceso de lista
    for (int i = 0; i < list_size(lista_procesos); i++) {
        t_proceso* p = list_get(lista_procesos, i);
        if (p->pid == pid) {
            list_remove(lista_procesos, i);
            free(p);
            break;
        }
    }

    log_info(logger, "## PID: %d - Proceso destruido - Páginas liberadas: %d", pid, paginas_liberadas);
}

void desuspender_proceso(uint32_t pid, t_log* logger) {
    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "PID %d no encontrado en desuspender_proceso", pid);
        return;
    }

    int paginas_a_cargar = 0;
    for (int i = 0; i < list_size(proceso->paginas); i++) {
        t_pagina* pagina = list_get(proceso->paginas, i);
        if (!pagina->presente)
            paginas_a_cargar++;
    }

    // Verificar si hay suficientes marcos libres
    int libres = 0;
    for (int i = 0; i < cantidad_marcos; i++) {
        if (!bitmap_marcos[i]) libres++;
    }

    if (libres < paginas_a_cargar) {
        log_warning(logger, "No hay marcos suficientes para restaurar PID %d", pid);
        return;
    }

    FILE* swap = fopen("swapfile.bin", "rb");
    if (!swap) {
        log_error(logger, "No se pudo abrir swapfile.bin para lectura");
        return;
    }

    uint32_t reg_pid, nro_pagina;
    void* buffer = malloc(tam_pagina);
    int restauradas = 0;

    while (fread(&reg_pid, sizeof(uint32_t), 1, swap) == 1 &&
           fread(&nro_pagina, sizeof(uint32_t), 1, swap) == 1 &&
           fread(buffer, tam_pagina, 1, swap) == 1) {

        if (reg_pid == pid) {
            t_pagina* pagina = list_get(proceso->paginas, nro_pagina);

            // Asignar nuevo marco
            int marco = -1;
            for (int i = 0; i < cantidad_marcos; i++) {
                if (!bitmap_marcos[i]) {
                    marco = i;
                    bitmap_marcos[i] = true;
                    break;
                }
            }

            if (marco == -1) {
                log_error(logger, "Error interno: sin marcos disponibles durante restauración");
                break;
            }

            uint32_t dir_fisica = marco * tam_pagina;
            memcpy(memoria_usuario + dir_fisica, buffer, tam_pagina);

            pagina->marco = marco;
            pagina->presente = true;
            pagina->uso = false;
            pagina->modificada = false;

            restauradas++;
        }
    }

    fclose(swap);
    free(buffer);

    log_info(logger, "## PID: %d - Proceso des-suspendido - Páginas restauradas: %d", pid, restauradas);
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
