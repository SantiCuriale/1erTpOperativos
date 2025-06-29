#include "operaciones_m.h"
#include <stdlib.h>
#include <protocolo.h>
#include <op_code.h>
#include <commons/log.h>
#include <string.h>
#include <math.h>
#include <commons/string.h>
#include <commons/collections/list.h>
#include <socket_utils.h>

extern int tam_pagina;
extern int entradas_por_tabla;
extern int cantidad_niveles;
extern int tam_memoria;
extern char* path_swap;
extern int retardo_swap;
extern void* memoria_usuario;
extern bool* bitmap_marcos;
extern int cantidad_marcos;
extern t_list* lista_procesos;
extern t_list* lista_entradas_swap;
extern t_list* lista_scripts; // lista de t_script*
extern t_log* logger;
extern char* ruta_base_scripts;
extern int retardo_memoria;

t_dictionary* metricas_por_pid;
t_dictionary* swap_map;

t_tabla_nivel* crear_tabla(int nivel_actual, int nivel_final, int entradas_por_tabla) {
    t_tabla_nivel* tabla = malloc(sizeof(t_tabla_nivel));
    tabla->es_nivel_final = (nivel_actual == nivel_final);
    tabla->entradas = malloc(sizeof(void*) * entradas_por_tabla);

    for (int i = 0; i < entradas_por_tabla; i++) {
        tabla->entradas[i] = tabla->es_nivel_final ? NULL : crear_tabla(nivel_actual + 1, nivel_final, entradas_por_tabla);
    }

    return tabla;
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

    usleep(retardo_memoria * 1000); // Retardo simulado

    int paginas_necesarias = ceil((double)tamanio / tam_pagina);

    // Verificar marcos disponibles
    int libres = 0;
    for (int i = 0; i < cantidad_marcos; i++) {
        if (!bitmap_marcos[i]) libres++;
    }

    if (libres < paginas_necesarias) {
        log_warning(logger, "No hay marcos suficientes para PID %d", pid);

        t_paquete* paquete = malloc(sizeof(t_paquete));
        paquete->codigo_operacion = RESPUESTA_ERROR;
        paquete->buffer = malloc(sizeof(t_buffer));
        paquete->buffer->size = 0; // No hay payload
        paquete->buffer->stream = NULL;

        void* a_enviar = serializar_paquete(paquete, sizeof(int) * 2);
        send(socket_cliente, a_enviar, sizeof(int) * 2, 0);

        free(a_enviar);
        eliminar_paquete(paquete);
        return;
    }

    
    // Crear proceso
    t_proceso* proceso = malloc(sizeof(t_proceso));
    proceso->pid = pid;
    proceso->tamanio = tamanio;
    proceso->tabla_1er_nivel = crear_tabla(1, cantidad_niveles, entradas_por_tabla);
    proceso->metricas = calloc(1, sizeof(t_metricas));


    // Insertar cada t_pagina en su lugar jerárquico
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
        pagina->uso = false;
        pagina->modificada = false;

        // Insertar en tabla jerárquica
        int nivel_1 = i / entradas_por_tabla;
        int nivel_2 = i % entradas_por_tabla;

        t_tabla_nivel* tabla_n2 = (t_tabla_nivel*) proceso->tabla_1er_nivel->entradas[nivel_1];
        tabla_n2->entradas[nivel_2] = pagina;
    }

    list_add(lista_procesos, proceso);

    char ruta_completa[256];
    snprintf(ruta_completa, sizeof(ruta_completa), "%s%s", ruta_base_scripts, archivo);

    // Leer el archivo de pseudocódigo
    FILE* archivo_pseudo = fopen(ruta_completa, "r");
    if (!archivo_pseudo) {      
        log_error(logger, "No se pudo abrir el archivo de pseudocódigo %s", ruta_completa);

        t_paquete* paquete_fail = malloc(sizeof(t_paquete));
        paquete_fail->codigo_operacion = RESPUESTA_ERROR;   
        paquete_fail->buffer = malloc(sizeof(t_buffer));
        paquete_fail->buffer->size = 0;
        paquete_fail->buffer->stream = NULL;

        void* fail_serializado = serializar_paquete(paquete_fail, sizeof(int) * 2);
        send(socket_cliente, fail_serializado, sizeof(int) * 2, 0);

        free(fail_serializado);
        eliminar_paquete(paquete_fail);
        return;

    }
    
    t_script* script = malloc(sizeof(t_script));
    script->pid = pid;
    script->instrucciones = list_create();

    char* linea = NULL;
    size_t len = 0;
    ssize_t read;
    log_info(logger, "hice la lista de archivos");

    while ((read = getline(&linea, &len, archivo_pseudo)) != -1) {
        
        // Eliminar el \n final si hay
        string_trim_right(&linea);
        t_instruccion* instruccion = parsear_linea(linea, logger);  // NUEVO
        if (instruccion != NULL) {
            list_add(script->instrucciones, instruccion);
        } else {
            log_warning(logger, "Instrucción inválida o línea vacía: '%s'", linea);
        }       
        //list_add(script->instrucciones, instruccion);       // BIEN, es t_instruccion*

    }

    fclose(archivo_pseudo);
    free(linea);
    free(archivo);

    log_info(logger, "cerre el archivo omg");
    if (!lista_scripts){
        lista_scripts = list_create();
    }
        
    list_add(lista_scripts, script);

    log_info(logger, "## PID: %d - Proceso Creado - Tamaño: %d", pid, tamanio);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = RESPUESTA_OK;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = 0; // No hay payload
    paquete->buffer->stream = NULL;

    void* a_enviar = serializar_paquete(paquete, sizeof(int) * 2);
    send(socket_cliente, a_enviar, sizeof(int) * 2, 0);

    free(a_enviar);
    eliminar_paquete(paquete);
}


t_pagina* obtener_pagina(t_proceso* proceso, int nro_pagina) {
    int nivel_1 = nro_pagina / entradas_por_tabla;
    int nivel_2 = nro_pagina % entradas_por_tabla;

    t_tabla_nivel* tabla_n2 = (t_tabla_nivel*) proceso->tabla_1er_nivel->entradas[nivel_1];
    return (t_pagina*) tabla_n2->entradas[nivel_2];
}


void leer_memoria(int pid, int direccion_logica, void* destino, int tamanio, t_log* logger) {
    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "PID %d no encontrado en leer_memoria", pid);
        return;
    }

    int nro_pagina = direccion_logica / tam_pagina;
    int desplazamiento = direccion_logica % tam_pagina;

    t_pagina* pagina = obtener_pagina(proceso, nro_pagina);
    proceso->metricas->acc_tp++;
    
    if (!pagina->presente) {
        log_warning(logger, "PID %d - Página %d no presente", pid, nro_pagina);
        return;
    }

    int marco = pagina->marco;
    int direccion_fisica = marco * tam_pagina + desplazamiento;

    memcpy(destino, memoria_usuario + direccion_fisica, tamanio);
    proceso->metricas->lecturas++;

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

    t_pagina* pagina = obtener_pagina(proceso, nro_pagina);

    if (!pagina->presente) {
        log_warning(logger, "PID %d - Página %d no presente", pid, nro_pagina);
        return;
    }

    int marco = pagina->marco;
    int direccion_fisica = marco * tam_pagina + desplazamiento;

    memcpy(memoria_usuario + direccion_fisica, origen, tamanio);
    pagina->modificada = true;
    proceso->metricas->escrituras++;

    log_info(logger, "## PID: %d - Escritura - Dir. Fisica: %d", pid, direccion_fisica);
} // FALTA QUE DEVUELVA UN MENSAJE DE "OK" PRA CONFIRMAR ESCRITURA, (A CPU)

void suspender_proceso(uint32_t pid, t_log* logger) {

    t_proceso* proceso = buscar_proceso(pid);
    if(!proceso) {
        log_error(logger, "PID %d no encontrado en suspender_proceso", pid);
        return;
    }

    FILE* swap = fopen("swapfile.bin", "ab+");
    if(!swap){
        log_error(logger, "No se puede abrir swapfile.bin");
        return;
    }
        int paginas_guardadas = 0;

        for(int i = 0; i < list_size(proceso->paginas); i++){
            t_pagina* pagina = list_get(proceso->paginas, i);
    
            if(pagina->presente){
                uint32_t marco = pagina-> marco;
                uint32_t dir_fisica = marco * tam_pagina;

                void* contenido = malloc(tam_pagina);
                memcpy(contenido, memoria_usuario + dir_fisica, tam_pagina);

                //Escribimos: primero PID, luego num de pagina, luego contenido
                fwrite(&pid, sizeof(uint32_t), 1, swap);
                fwrite(&i, sizeof(uint32_t), 1, swap);
                fwrite(contenido, tam_pagina, 1, swap);

                free(contenido);

                //Liberar marco
                bitmap_marcos[marco] = false;
                pagina->presente = false;
                pagina->marco =-1;
                paginas_guardadas++;
                proceso->metricas->swap_out++;
            }
        }
    fclose(swap);
    log_info(logger, "## PID: %d - Proceso suspendido - Páginas guardadas: %d", pid, paginas_guardadas);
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
            proceso->metricas->swap_in++;
            restauradas++;
        }
    }

    fclose(swap);
    free(buffer);

    log_info(logger, "## PID: %d - Proceso des-suspendido - Páginas restauradas: %d", pid, restauradas);
}

void finalizar_proceso(int socket_cliente, t_log* logger) {

    //DESERIALIZAR EL PROCESO (SOLO RECIBE PID)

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
    t_metricas* m = proceso->metricas;

    log_info(logger, "## PID: %d - Proceso Destruido - Métricas - Acc.T.Pag: %d; Inst.Sol.: %d; SWAP_IN: %d; SWAP_OUT: %d; Lec.Mem: %d; Esc.Mem: %d", pid, m->acc_tp, m->inst_fetch, m->swap_in, m->swap_out, m->lecturas, m->escrituras);

    log_info(logger, "## PID: %d - Proceso destruido - Páginas liberadas: %d", pid, paginas_liberadas);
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
    t_script* script = NULL;
    for (int i = 0; i < list_size(lista_scripts); i++) {
        t_script* s = list_get(lista_scripts, i);
        if (s->pid == pid) {
            script = s;
            break;
        }
    }

    log_info(logger, "no se si encontre la posta");
    
    // Chequeo 1: existe el script?
    if (!script) {
        log_error(logger, "No se encontró script para PID %d", pid);
        return;
    }

    // Chequeo 2: pc válido?
    if (pc < 0 || pc >= list_size(script->instrucciones)) {
        log_error(logger, "PC fuera de rango para PID %d. PC=%d, instrucciones=%d", pid, pc, list_size(script->instrucciones));
        return;
    }


    t_instruccion* inst = list_get(script->instrucciones, pc);
    t_proceso* proceso = buscar_proceso(pid);
    if (proceso) proceso->metricas->inst_fetch++;
    if (!inst) {
        log_error(logger, "Instrucción nula en PC=%d", pc);
        return;
    }


    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = inst->codigo;
    paquete->buffer = malloc(sizeof(t_buffer));

    void* buffer_serializado = NULL;
    int buffer_size = 0;

    switch (inst->codigo) {
        case NOOP:{
            log_info(logger, "NOOP");
            buffer_size = 0;
            buffer_serializado = NULL;
            break;
        }
        case GOTO:{
            log_info(logger, "GOTO");
            buffer_size = sizeof(int);
            buffer_serializado = malloc(buffer_size);
            memcpy(buffer_serializado, inst->instruccion, buffer_size);
            break;
        }
        case READ: {
            log_info(logger, "READ");
            buffer_serializado = serializar_instruct_read((t_instruc_read*)inst->instruccion);
            buffer_size = sizeof(int) * 2;
            break;
        }            
        case WRITE: {
            log_info(logger, "WRITE");
            t_instruc_write* w = (t_instruc_write*)inst->instruccion;
            buffer_size = sizeof(int) + strlen(w->datos) + 1;
            buffer_serializado = serializar_instruct_write(w);
            break;
        }
        case IO: {
            log_info(logger, "IO");
            t_instruc_io* io = (t_instruc_io*)inst->instruccion;
            buffer_size = sizeof(int) + strlen(io->dispositivo) + 1;
            buffer_serializado = serializar_instruct_io(io);
            break;
        }

        case INIT_PROC: {
            log_info(logger, "INIT_PROC");
            t_instruc_init_proc* init = (t_instruc_init_proc*)inst->instruccion;
            buffer_serializado = serializar_instruc_init_proc(init, &buffer_size);
            break;
        }
        case EXIT:
        case DUMP_MEMORY:{
            log_info(logger, "DUMP_MEMORY");
            buffer_size = 0;
            buffer_serializado = NULL;
            break;
        }
        default:
            log_error(logger, "Operación no soportada en FETCH");
            list_destroy_and_destroy_elements(script->instrucciones, free);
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

t_instruccion* parsear_linea(char* linea, t_log* logger) {
    
    t_instruccion* instruccio = malloc(sizeof(t_instruccion));
    
    char* codigo_str = strtok(linea, " \n");
    
    if (strcmp(codigo_str, "NOOP") == 0) {
        log_info(logger, "INSTRUCCION NOOP");
        instruccio->codigo = NOOP;
        instruccio->instruccion = NULL;
    }

    else if (strcmp(codigo_str, "IO") == 0) {
        log_info(logger, "INSTRUCCION IO");
        instruccio->codigo = IO;
        t_instruc_io* io = malloc(sizeof(t_instruc_io));
        char* dispositivo = strtok(NULL, " \n");
        int tiempo_str = strtok(NULL, " \n");
        io->dispositivo = strdup(dispositivo);
        io->tiempo = atoi(tiempo_str);
        instruccio->instruccion = io;
    }

    else if (strcmp(codigo_str, "READ") == 0) {
        log_info(logger, "INSTRUCCION READ");
        instruccio->codigo = READ;
        t_instruc_read* r = malloc(sizeof(t_instruc_read));
        r->direccion = atoi(strtok(NULL, " \n"));
        r->tamanio = atoi(strtok(NULL, " \n"));
        instruccio->instruccion = r;
    }
    else if (strcmp(codigo_str, "WRITE") == 0) {
        log_info(logger, "INSTRUCCION WRITE");
        instruccio->codigo = WRITE;
        t_instruc_write* w = malloc(sizeof(t_instruc_write));
        w->direccion = atoi(strtok(NULL, " \n"));
        char* texto = strtok(NULL, "\n");  // todo el resto es el string
        w->datos = strdup(texto);
        instruccio->instruccion = w;
    }
    else if (strcmp(codigo_str, "GOTO") == 0) {
        log_info(logger, "INSTRUCCION GOTO");
        instruccio->codigo = GOTO;
        int* pc = malloc(sizeof(int));
        *pc = atoi(strtok(NULL, " \n"));
        instruccio->instruccion = pc;
    }
    else if (strcmp(codigo_str, "INIT_PROC") == 0) {
        log_info(logger, "INSTRUCCION INIT_PROC");
        instruccio->codigo = INIT_PROC;
        t_instruc_init_proc* init = malloc(sizeof(t_instruc_init_proc));
        init->archivo_pseudo = strdup(strtok(NULL, " \n"));
        init->tamanio = atoi(strtok(NULL, " \n"));
        instruccio->instruccion = init;
    }
    else if (strcmp(codigo_str, "EXIT") == 0) {
        log_info(logger, "INSTRUCCION EXIT");
        instruccio->codigo = EXIT;
        instruccio->instruccion = NULL;
    }
    else if (strcmp(codigo_str, "DUMP_MEMORY") == 0) {
        log_info(logger, "INSTRUCCION DUMP MEMORY");
        instruccio->codigo = DUMP_MEMORY;
        instruccio->instruccion = NULL;
    }
    return instruccio;
}





// PARA EL MEMORY DUMP, RECIBEN EL OP_CODE, EL INT DEL PID
