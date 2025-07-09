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
#include <pthread.h>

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

extern t_dictionary* metricas_por_pid;
extern t_dictionary* swap_map;

extern pthread_mutex_t mutex_memoria;
extern pthread_mutex_t mutex_swap;
extern pthread_mutex_t mutex_lista_procesos;
extern pthread_mutex_t mutex_lista_scripts;

t_tabla_nivel* crear_tabla(int nivel_actual, int nivel_final, int entradas_por_tabla) {
    t_tabla_nivel* tabla = malloc(sizeof(t_tabla_nivel));
    tabla->es_nivel_final = (nivel_actual == nivel_final);
    tabla->entradas = list_create();

    for (int i = 0; i < entradas_por_tabla; i++) {
        if (tabla->es_nivel_final) {
            list_add(tabla->entradas, NULL); // Página aún no creada
        } else {
            t_tabla_nivel* subtabla = crear_tabla(nivel_actual + 1, nivel_final, entradas_por_tabla);
            list_add(tabla->entradas, subtabla);
        }
    }

    return tabla;
}


t_proceso* buscar_proceso(int pid) {
    //pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* resultado = NULL;

    for (int i = 0; i < list_size(lista_procesos); i++) {
        t_proceso* p = list_get(lista_procesos, i);
        if (p->pid == pid) {
            resultado = p;
            break;
        }
    }

    //pthread_mutex_unlock(&mutex_lista_procesos);
    return resultado;
}



void manejar_iniciar_proceso(int socket_cliente, t_log* logger) {
    t_proceso_arch proceso_archivo;

    proceso_archivo = recibir_proceso(socket_cliente);

    int pid = proceso_archivo.pid;
    int tamanio = proceso_archivo.tamanio;
    char* archivo = strdup(proceso_archivo.arch);

    usleep(retardo_memoria * 1000); // Retardo simulado

    int paginas_necesarias = ceil((double)tamanio / tam_pagina);

    // Verificar marcos disponibles protegido
    //pthread_mutex_lock(&mutex_memoria);
    int libres = 0;
    for (int i = 0; i < cantidad_marcos; i++) {
        if (!bitmap_marcos[i]) libres++;
    }
    //pthread_mutex_unlock(&mutex_memoria);

    if (libres < paginas_necesarias) {
        log_warning(logger, "No hay marcos suficientes para PID %d", pid);

        t_paquete* paquete = malloc(sizeof(t_paquete));
        paquete->codigo_operacion = RESPUESTA_ERROR;
        paquete->buffer = malloc(sizeof(t_buffer));
        paquete->buffer->size = 0;
        paquete->buffer->stream = NULL;

        void* a_enviar = serializar_paquete(paquete, sizeof(int) * 2);
        send(socket_cliente, a_enviar, sizeof(int) * 2, 0);

        free(a_enviar);
        eliminar_paquete(paquete);
        free(archivo);
        return;
    }

    // Crear proceso
    t_proceso* proceso = malloc(sizeof(t_proceso));
    proceso->pid = pid;
    proceso->tamanio = tamanio;
    proceso->tabla_1er_nivel = crear_tabla(1, cantidad_niveles, entradas_por_tabla);
    proceso->metricas = calloc(1, sizeof(t_metricas));

    // Asignar páginas y marcos protegido
    //pthread_mutex_lock(&mutex_memoria);
    for (int i = 0; i < paginas_necesarias; i++) {
        int marco = -1;
        for (int j = 0; j < cantidad_marcos; j++) {
            if (!bitmap_marcos[j]) {
                marco = j;
                bitmap_marcos[j] = true;
                break;
            }
        }

        if (marco == -1) break; // No debería pasar porque ya se validó antes

        t_pagina* pagina = malloc(sizeof(t_pagina));
        pagina->marco = marco;
        pagina->presente = true;
        pagina->uso = false;
        pagina->modificada = false;

        t_tabla_nivel* tabla_actual = proceso->tabla_1er_nivel;
        int nivel = 1;

        while (!tabla_actual->es_nivel_final) {
            int indice = (i / (int)pow(entradas_por_tabla, cantidad_niveles - nivel)) % entradas_por_tabla;
            tabla_actual = list_get(tabla_actual->entradas, indice);
            nivel++;
        }

        int indice_final = i % entradas_por_tabla;
        list_replace(tabla_actual->entradas, indice_final, pagina);
    }
    //pthread_mutex_unlock(&mutex_memoria);

    // Agregar proceso a la lista protegida
    //pthread_mutex_lock(&mutex_lista_procesos);
    list_add(lista_procesos, proceso);
    //pthread_mutex_unlock(&mutex_lista_procesos);

    char ruta_completa[256];
    snprintf(ruta_completa, sizeof(ruta_completa), "%s%s", ruta_base_scripts, archivo);

    FILE* archivo_pseudo = fopen(ruta_completa, "r");
    if (!archivo_pseudo) {      
        log_error(logger, "No se pudo abrir el archivo de pseudocódigo %s", ruta_completa);

        t_paquete* paquete_fail = malloc(sizeof(t_paquete));
        paquete_fail->codigo_operacion = RESPUESTA_ERROR;   
        paquete_fail->buffer = malloc(sizeof(t_buffer));
        paquete_fail->buffer->size = 0;
        paquete_fail->buffer->stream = NULL;
        usleep(retardo_memoria * 1000);
        void* fail_serializado = serializar_paquete(paquete_fail, sizeof(int) * 2);
        send(socket_cliente, fail_serializado, sizeof(int) * 2, 0);

        free(fail_serializado);
        eliminar_paquete(paquete_fail);
        free(archivo);
        return;
    }
    
    t_script* script = malloc(sizeof(t_script));
    script->pid = pid;
    script->instrucciones = list_create();

    char* linea = NULL;
    size_t len = 0;
    ssize_t read;

    while ((read = getline(&linea, &len, archivo_pseudo)) != -1) {
        string_trim_right(&linea);
        t_instruccion* instruccion = parsear_linea(linea, logger);
        if (instruccion != NULL) {
            list_add(script->instrucciones, instruccion);
        } else {
            log_warning(logger, "Instrucción inválida o línea vacía: '%s'", linea);
        }
    }

    fclose(archivo_pseudo);
    free(linea);
    free(archivo);

    // Agregar script protegido
    //pthread_mutex_lock(&mutex_lista_scripts);
    if (!lista_scripts){
        lista_scripts = list_create();
    }
    list_add(lista_scripts, script);
    //pthread_mutex_unlock(&mutex_lista_scripts);

    log_info(logger, "## PID: %d - Proceso Creado - Tamaño: %d", pid, tamanio);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = RESPUESTA_OK;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = 0;
    paquete->buffer->stream = NULL;

    void* a_enviar = serializar_paquete(paquete, sizeof(int) * 2);
    send(socket_cliente, a_enviar, sizeof(int) * 2, 0);

    free(a_enviar);
    eliminar_paquete(paquete);
}



t_pagina* obtener_pagina(t_proceso* proceso, int nro_pagina) {
    //pthread_mutex_lock(&mutex_memoria);
    t_tabla_nivel* tabla_actual = proceso->tabla_1er_nivel;
    int nivel = 1;

    // Vamos calculando los índices para cada nivel de la jerarquía
    while (!tabla_actual->es_nivel_final) {
        int indice = (nro_pagina / (int)pow(entradas_por_tabla, cantidad_niveles - nivel)) % entradas_por_tabla;
        tabla_actual = (t_tabla_nivel*) list_get(tabla_actual->entradas, indice);
        nivel++;
    }

    // Ya estamos en el nivel final
    int indice_final = nro_pagina % entradas_por_tabla;
    //pthread_mutex_unlock(&mutex_memoria);
    t_pagina* pagina = (t_pagina*) list_get(tabla_actual->entradas, indice_final);
    //pthread_mutex_unlock(&mutex_memoria);
    return pagina;
}


void manejar_read(int socket_cliente, t_log* logger) {
    int size;
    void* buffer = recibir_buffer(&size, socket_cliente);
    
    int pid, direccion_fisica, tamanio;
    int offset = 0;

    memcpy(&pid, buffer + offset, sizeof(int));
    offset += sizeof(int);
    memcpy(&direccion_fisica, buffer + offset, sizeof(int));
    offset += sizeof(int);
    memcpy(&tamanio, buffer + offset, sizeof(int));
    free(buffer);

    log_info(logger, "[READ] PID=%d | Dirección física: %d | Tamaño: %d", pid, direccion_fisica, tamanio);

    // Buscar proceso
    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "No se encontró el proceso PID=%d en manejar_read", pid);
        return;
    }

    // Validar dirección
    if (direccion_fisica + tamanio > tam_memoria) {
        log_error(logger, "Dirección fuera de rango en READ: PID=%d", pid);
        return;
    }

    // Leer datos desde memoria
    void* datos = malloc(tamanio + 1);
    memcpy(datos, memoria_usuario + direccion_fisica, tamanio);
    ((char*)datos)[tamanio] = '\0';  // Null-terminate el string

    proceso->metricas->lecturas++;

    // Armar y enviar paquete
    t_paquete *paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = RESPUESTA_OK;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = tamanio + 1;
    paquete->buffer->stream = malloc(paquete->buffer->size);
    memcpy(paquete->buffer->stream, datos, paquete->buffer->size);

    int bytes = paquete->buffer->size + 2 * sizeof(int);  // op_code + size + stream
    void *a_enviar = serializar_paquete(paquete, bytes);

    send(socket_cliente, a_enviar, bytes, 0);

    log_info(logger, "[READ] Valor enviado a CPU: '%s'", (char*)datos);

    // Liberar recursos
    free(a_enviar);
    eliminar_paquete(paquete);
    free(datos);
}



void manejar_write(int socket_cliente, t_log* logger) {
    int size;
    void* buffer = recibir_buffer(&size, socket_cliente);

    int offset = 0;
    int pid;
    int direccion_fisica;

    memcpy(&pid, buffer + offset, sizeof(int));
    offset += sizeof(int);

    memcpy(&direccion_fisica, buffer + offset, sizeof(int));
    offset += sizeof(int);

    char* datos = strdup(buffer + offset);  // Lee string null-terminated
    free(buffer);

    int tamanio = strlen(datos); // lo que vamos a escribir

    log_info(logger, "[WRITE] PID=%d | Dirección física: %d | Datos: %s", pid, direccion_fisica, datos);

    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "No se encontró el proceso PID=%d en manejar_write", pid);
        free(datos);
        return;
    }

    if (direccion_fisica + tamanio > tam_memoria) {
        log_error(logger, "Dirección fuera de rango en WRITE: PID=%d", pid);
        free(datos);
        return;
    }

    // Escribimos los datos en memoria protegido
    //pthread_mutex_lock(&mutex_memoria);
    memcpy(memoria_usuario + direccion_fisica, datos, tamanio);

    // Marcar página como modificada
    int nro_pagina = direccion_fisica / tam_pagina;
    t_pagina* pagina = obtener_pagina(proceso, nro_pagina);
    if (pagina) {
        pagina->modificada = true;
    }

    proceso->metricas->escrituras++;
    //pthread_mutex_unlock(&mutex_memoria);

    log_info(logger, "[WRITE] PID=%d - Escritura exitosa (%d bytes)", pid, tamanio);

    // Confirmación a CPU (puede ser un OK vacío)
    int op = RESPUESTA_OK;
    send(socket_cliente, &op, sizeof(int), 0);
    
    free(datos);
}


void suspender_proceso(int socket_cliente, t_log* logger) {
    int size;
    void* buffer = recibir_buffer(&size, socket_cliente);
    int pid;
    memcpy(&pid, buffer, sizeof(int));
    free(buffer);

    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "PID %d no encontrado en suspender_proceso", pid);
        return;
    }
    //pthread_mutex_lock(&mutex_swap);
    FILE* swap = fopen(path_swap, "ab+");  // modo binario append + read
    if (!swap) {
        log_error(logger, "No se puede abrir el archivo SWAP en %s", path_swap);
        //pthread_mutex_unlock(&mutex_swap);
        return;
    }

    int paginas_guardadas = 0;

    void guardar_paginas(t_tabla_nivel* tabla, int nivel_actual, int pagina_base) {
        int entradas = entradas_por_tabla;
        int paginas_por_nivel = pow(entradas_por_tabla, cantidad_niveles - nivel_actual);

        for (int i = 0; i < entradas; i++) {
            if (nivel_actual < cantidad_niveles) {
                t_tabla_nivel* tabla_siguiente = list_get(tabla->entradas, i);
                if (tabla_siguiente != NULL) {
                    guardar_paginas(tabla_siguiente, nivel_actual + 1, pagina_base + i * paginas_por_nivel);
                }
            } else {
                t_pagina* pagina = list_get(tabla->entradas, i);
                if (pagina != NULL && pagina->presente) {
                    int nro_pagina = pagina_base + i;

                    // Escribir en swap
                    fwrite(&pid, sizeof(int), 1, swap);
                    fwrite(&nro_pagina, sizeof(int), 1, swap);
                    long offset = ftell(swap);  // guardar el offset antes de escribir la página
                    //pthread_mutex_lock(&mutex_memoria);
                    void* datos_pagina = memoria_usuario + pagina->marco * tam_pagina;
                    //pthread_mutex_unlock(&mutex_memoria);
                    size_t escritos = fwrite(datos_pagina, tam_pagina, 1, swap);
                    if (escritos != 1) {
                        log_error(logger, "Error al escribir página %d del PID %d en swap", nro_pagina, pid);
                        continue;
                    }
                    //pthread_mutex_lock(&mutex_memoria);
                    // Liberar marco
                    bitmap_marcos[pagina->marco] = false;
                    pagina->presente = false;
                    pagina->marco = -1;

                    paginas_guardadas++;
                    proceso->metricas->swap_out++;
                    //pthread_mutex_unlock(&mutex_memoria);
                    // Guardar entrada en la lista de páginas en swap
                    t_entrada_swap* entrada = malloc(sizeof(t_entrada_swap));
                    entrada->pid = pid;
                    entrada->nro_pagina = nro_pagina;
                    entrada->offset = offset;
                    list_add(lista_entradas_swap, entrada);
                }
            }
        }
    }

    guardar_paginas(proceso->tabla_1er_nivel, 1, 0);

    fclose(swap);
    //pthread_mutex_unlock(&mutex_swap);

    log_info(logger, "## PID: %d - Proceso suspendido - Páginas guardadas: %d", pid, paginas_guardadas);
}


void desuspender_proceso(int socket_cliente, t_log* logger) {
    int size;
    void* buffer = recibir_buffer(&size, socket_cliente);
    int pid;
    memcpy(&pid, buffer, sizeof(int));
    free(buffer);

    t_proceso* proceso = buscar_proceso(pid);
    if (!proceso) {
        log_error(logger, "PID %d no encontrado en desuspender_proceso", pid);
        return;
    }

    char ruta_completa[256];
    snprintf(ruta_completa, sizeof(ruta_completa), "%sswapfile.bin", path_swap);
    
    //pthread_mutex_lock(&mutex_swap);
    FILE* swap = fopen(ruta_completa, "r+b");
    if (!swap) {
        log_error(logger, "No se pudo abrir swapfile.bin para lectura");
        //pthread_mutex_unlock(&mutex_swap);
        return;
    }

    void* pagina_datos = malloc(tam_pagina);
    int restauradas = 0;

    t_list* entradas_a_eliminar = list_create();

    //pthread_mutex_lock(&mutex_memoria);

    for (int i = 0; i < list_size(lista_entradas_swap); i++) {
        t_entrada_swap* entrada = list_get(lista_entradas_swap, i);

        if (entrada->pid == pid) {
            fseek(swap, entrada->offset, SEEK_SET);

            if (fread(pagina_datos, tam_pagina, 1, swap) != 1) {
                log_error(logger, "Error al leer datos de swap para PID %d, página %d", pid, entrada->nro_pagina);
                continue;
            }

            // Buscar página en tabla jerárquica
            t_tabla_nivel* tabla_actual = proceso->tabla_1er_nivel;
            int paginas_por_nivel = pow(entradas_por_tabla, cantidad_niveles - 1);
            int pagina_idx = entrada->nro_pagina;

            while (!tabla_actual->es_nivel_final) {
                int indice = pagina_idx / paginas_por_nivel;
                tabla_actual = list_get(tabla_actual->entradas, indice);
                pagina_idx %= paginas_por_nivel;
                paginas_por_nivel /= entradas_por_tabla;
            }

            int indice_final = pagina_idx;
            t_pagina* pagina = list_get(tabla_actual->entradas, indice_final);

            int marco = -1;
            for (int i = 0; i < cantidad_marcos; i++) {
                if (!bitmap_marcos[i]) {
                    marco = i;
                    bitmap_marcos[i] = true;
                    break;
                }
            }

            if (marco == -1) {
                log_error(logger, "No hay marcos para restaurar página");
                continue;
            }

            memcpy(memoria_usuario + marco * tam_pagina, pagina_datos, tam_pagina);

            pagina->marco = marco;
            pagina->presente = true;
            pagina->uso = false;
            pagina->modificada = false;

            proceso->metricas->swap_in++;
            restauradas++;

            list_add(entradas_a_eliminar, entrada);
        }
    }

    // Eliminar las entradas del swap usadas (solo en memoria)
    for (int i = 0; i < list_size(entradas_a_eliminar); i++) {
        t_entrada_swap* entrada = list_get(entradas_a_eliminar, i);
        list_remove_element(lista_entradas_swap, entrada);
        free(entrada);
    }

    //pthread_mutex_unlock(&mutex_memoria);

    list_destroy(entradas_a_eliminar);
    free(pagina_datos);

    fclose(swap);
    //pthread_mutex_unlock(&mutex_swap);

    log_info(logger, "## PID: %d - Proceso des-suspendido - Páginas restauradas: %d", pid, restauradas);

// Enviar aviso de carga de paginas en memoria
    uint8_t respuesta;
    if (restauradas > 0) {
        respuesta = OK;
    } else {
        log_warning(logger, "No se restauraron páginas para el PID %d", pid);
        respuesta = ERROR_SIN_ESPACIO;
    }
    send(socket_cliente, &respuesta, sizeof(uint8_t), 0);
}



void finalizar_proceso(int socket_cliente, t_log* logger){
    int size;
    void* buffer = recibir_buffer(&size, socket_cliente);
    int pid;
    memcpy(&pid, buffer, sizeof(int));
    free(buffer);

    // Bloqueo mutex_lista_procesos para buscar proceso de forma segura
    //pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* proceso = buscar_proceso(pid);
    //pthread_mutex_unlock(&mutex_lista_procesos);

    if (!proceso) {
        log_error(logger, "PID %d no encontrado en finalizar_proceso", pid);
        return;
    }

    int paginas_liberadas = 0;

    // Liberar tabla multinivel y marcos (bloqueamos mutex_memoria)
    //pthread_mutex_lock(&mutex_memoria);
    //liberar_tabla_multinivel(proceso->tabla_1er_nivel, &paginas_liberadas);
    free(proceso->tabla_1er_nivel);
    //pthread_mutex_unlock(&mutex_memoria);

    // Eliminar páginas de swap del proceso en lista_entradas_swap (blo

}


void manejar_leer_pagina_completa(int socket_cliente, t_log* logger) {
    int size;
    void* buffer = recibir_buffer(&size, socket_cliente);

    int pid, nro_pagina;
    memcpy(&pid, buffer, sizeof(int));
    memcpy(&nro_pagina, buffer + sizeof(int), sizeof(int));
    free(buffer);

    log_info(logger, "## PID: %d - Leer página completa %d", pid, nro_pagina);

    // Bloqueo para buscar proceso en lista_procesos
    //pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* proceso = buscar_proceso(pid);
    //pthread_mutex_unlock(&mutex_lista_procesos);

    if (!proceso) {
        log_error(logger, "PID %d no encontrado en manejar_leer_pagina_completa", pid);
        uint8_t error = ERROR_PROCESO_NO_ENCONTRADO;
        send(socket_cliente, &error, sizeof(uint8_t), 0);
        return;
    }

    // Bloqueo para acceder a memoria y obtener página
    //pthread_mutex_lock(&mutex_memoria);
    t_pagina* pagina = obtener_pagina(proceso, nro_pagina);
    // Validación si página existe y está presente
    if (!pagina || !pagina->presente) {
        //pthread_mutex_unlock(&mutex_memoria);
        log_warning(logger, "Página %d del PID %d no está en memoria", nro_pagina, pid);
        uint8_t error = ERROR_DIRECCION_INVALIDA;
        send(socket_cliente, &error, sizeof(uint8_t), 0);
        return;
    }

    void* datos = memoria_usuario + pagina->marco * tam_pagina;
    //pthread_mutex_unlock(&mutex_memoria);

    enviar_pagina_completa(datos, tam_pagina, socket_cliente);
    log_info(logger, "Página completa enviada: PID=%d, Página=%d, Marco=%d", pid, nro_pagina, pagina->marco);
}




void manejar_obtener_tabla_o_marco(int socket_cliente, t_log* logger) {
    t_entrada_paginacion entrada = recibir_entrada_paginacion(socket_cliente);

    int pid = entrada.entrada_actual;
    int indice = entrada.entrada;

    // Protejo acceso a lista_procesos
    //pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* proceso = buscar_proceso(pid);
    //pthread_mutex_unlock(&mutex_lista_procesos);

    if (!proceso) {
        log_error(logger, "No se encontró el proceso con PID %d", pid);
        return;
    }

    // Protejo acceso a memoria y a estructuras de paginación
    //pthread_mutex_lock(&mutex_memoria);
    t_tabla_nivel* tabla_actual = proceso->tabla_1er_nivel;
    int nivel = 1;

    while (!tabla_actual->es_nivel_final && nivel < cantidad_niveles) {
        usleep(retardo_memoria * 1000);
        proceso->metricas->acc_tp++;

        if (indice >= list_size(tabla_actual->entradas)) {
            //pthread_mutex_unlock(&mutex_memoria);
            log_error(logger, "Entrada %d inválida en nivel %d para PID %d", indice, nivel, pid);
            return;
        }

        tabla_actual = list_get(tabla_actual->entradas, indice);
        if (!tabla_actual) {
            //pthread_mutex_unlock(&mutex_memoria);
            log_error(logger, "Entrada %d NULL en nivel %d para PID %d", indice, nivel, pid);
            return;
        }

        nivel++;
    }

    usleep(retardo_memoria * 1000);
    proceso->metricas->acc_tp++;

    if (tabla_actual->es_nivel_final) {
        if (indice >= list_size(tabla_actual->entradas)) {
            //pthread_mutex_unlock(&mutex_memoria);
            log_error(logger, "Entrada %d inválida en tabla final de PID %d", indice, pid);
            return;
        }

        t_pagina* pagina = list_get(tabla_actual->entradas, indice);
        if (!pagina) {
            //pthread_mutex_unlock(&mutex_memoria);
            log_warning(logger, "Página NULL en entrada %d de PID %d", indice, pid);
            enviar_respuesta_tabla_o_marco(-1, socket_cliente);  // o valor especial
            return;
        }

        int marco = pagina->marco;
        //pthread_mutex_unlock(&mutex_memoria);

        enviar_instruccion_con_int(MARCO_O_TABLA, marco, socket_cliente);
        log_info(logger, "Marco devuelto para PID %d: %d", pid, marco);

    } else {
        int id_tabla = (int)(intptr_t)tabla_actual;
        //pthread_mutex_unlock(&mutex_memoria);

        enviar_instruccion_con_int(MARCO_O_TABLA, id_tabla, socket_cliente);
        log_info(logger, "Subtabla enviada para PID %d", pid);
    }
}




void dump_paginas(FILE* dump, t_tabla_nivel* tabla, int nivel_actual) {
    //pthread_mutex_lock(&mutex_memoria);

    int entradas = entradas_por_tabla;
    int paginas_por_nivel = (int) pow(entradas_por_tabla, cantidad_niveles - nivel_actual);

    for (int i = 0; i < entradas; i++) {
        if (nivel_actual < cantidad_niveles) {
            // Nivel medio: bajar 
            t_tabla_nivel* tabla_siguiente = list_get(tabla->entradas, i);
            if (tabla_siguiente != NULL) {
                // Liberamos mutex mientras bajamos recursivamente para no bloquear todo el dump.
                //pthread_mutex_unlock(&mutex_memoria);
                dump_paginas(dump, tabla_siguiente, nivel_actual + 1);
                //pthread_mutex_lock(&mutex_memoria);
            } else {
                // escribir páginas vacías
                char cero[tam_pagina];
                memset(cero, 0, tam_pagina);
                for (int j = 0; j < paginas_por_nivel; j++) {
                    fwrite(cero, tam_pagina, 1, dump);
                }
            }
        } else {
            // Nivel final: páginas
            t_pagina* pagina = list_get(tabla->entradas, i);
            if (pagina != NULL && pagina->presente) {
                fwrite(memoria_usuario + pagina->marco * tam_pagina, tam_pagina, 1, dump);
            } else {
                // Página no presente: escribir página vacía
                char cero[tam_pagina];
                memset(cero, 0, tam_pagina);
                fwrite(cero, tam_pagina, 1, dump);
            }
        }
    }

    //pthread_mutex_unlock(&mutex_memoria);
}




void dump_memoria(int socket_cliente, t_log* logger) {
    int size;
    void* buffer = recibir_buffer(&size, socket_cliente);
    int pid;
    memcpy(&pid, buffer, sizeof(int));
    free(buffer);

    //pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* proceso = buscar_proceso(pid);
    //pthread_mutex_unlock(&mutex_lista_procesos);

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
        int op = DUMP_ERROR;
        send(socket_cliente, &op, sizeof(int), 0);
        return;
    }

    // dump_paginas ya debe tener protección para memoria
    dump_paginas(dump, proceso->tabla_1er_nivel, 1);

    fclose(dump);
    log_info(logger, "## PID: %d - Memory Dump generado en: %s", pid, nombre_archivo);



    int op = DUMP_FINALIZADO_OK;
    send(socket_cliente, &op, sizeof(int), 0);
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

    usleep(retardo_memoria);

    log_info(logger, "Memoria: Recibí FETCH con PID = %d y PC = %d", pid, pc);

    // Acceder a lista_scripts protegido
    //pthread_mutex_lock(&mutex_lista_scripts);
    t_script* script = NULL;
    for (int i = 0; i < list_size(lista_scripts); i++) {
        t_script* s = list_get(lista_scripts, i);
        if (s->pid == pid) {
            script = s;
            break;
        }
    }
    //pthread_mutex_unlock(&mutex_lista_scripts);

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

    //pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* proceso = buscar_proceso(pid);
    //pthread_mutex_unlock(&mutex_lista_procesos);

    if (proceso) {
        //pthread_mutex_lock(&mutex_memoria);
        proceso->metricas->inst_fetch++;
        //pthread_mutex_unlock(&mutex_memoria);
    }

    t_instruccion* inst = NULL;

    // Acceso a lista de instrucciones, si querés proteger:
    // El acceso a las instrucciones en la lista_instrucciones puede ser seguro si no se modifica luego, pero si querés ser estricto:
    //pthread_mutex_lock(&mutex_lista_scripts);
    inst = list_get(script->instrucciones, pc);
    //pthread_mutex_unlock(&mutex_lista_scripts);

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
            buffer_size = sizeof(int);
            buffer_serializado = malloc(buffer_size);
            memcpy(buffer_serializado, inst->instruccion, buffer_size);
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
            buffer_serializado = serializar_instruct_io(io, &buffer_size);
            break;
        }
        case INIT_PROC: {
            log_info(logger, "INIT_PROC");
            t_instruc_init_proc* init = (t_instruc_init_proc*)inst->instruccion;
            buffer_serializado = serializar_instruc_init_proc(init, &buffer_size);
            break;
        }
        case EXIT:{
            log_info(logger, "EXIT");
            buffer_size = sizeof(int);
            buffer_serializado = malloc(buffer_size);
            memcpy(buffer_serializado, inst->instruccion, buffer_size);
            break;
        }
        case DUMP_MEMORY:{
            log_info(logger, "DUMP_MEMORY");
            buffer_size = sizeof(int);
            buffer_serializado = malloc(buffer_size);
            memcpy(buffer_serializado, inst->instruccion, buffer_size);
            break;
        }
    }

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
        int* pc = malloc(sizeof(int));
        *pc = 1;
        instruccio->instruccion = pc;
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
        char* numero_str = strtok(NULL, " \n");
        if (!numero_str) {
            log_error(logger, "GOTO mal definido, no tiene número");
            instruccio->instruccion = NULL;
        } else {
            int* pc = malloc(sizeof(int));
            *pc = atoi(numero_str);
            instruccio->instruccion = pc;
        }
    }
    else if (strcmp(codigo_str, "IO") == 0) {
        log_info(logger, "INSTRUCCION IO");
        instruccio->codigo = IO;

        t_instruc_io* io = malloc(sizeof(t_instruc_io));
        char* dispositivo = strtok(NULL, " \n");
        char* tiempo_str = strtok(NULL, " \n"); // CORREGIDO
        log_info(logger, "Buenas soy el tiempo de la IO, %s", tiempo_str);

        io->dispositivo = strdup(dispositivo);
        io->tiempo = atoi(tiempo_str);          // CONVERSIÓN CORRECTA

        instruccio->instruccion = io;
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
        int* pc = malloc(sizeof(int));
        *pc = 1;
        instruccio->instruccion = pc;
    }
    else if (strcmp(codigo_str, "DUMP_MEMORY") == 0) {
        log_info(logger, "INSTRUCCION DUMP MEMORY");
        instruccio->codigo = DUMP_MEMORY;
        int* pc = malloc(sizeof(int));
        *pc = 1;
        instruccio->instruccion = pc;
    }
    return instruccio;
}
