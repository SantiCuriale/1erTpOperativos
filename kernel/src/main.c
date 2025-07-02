#include <hello.h>
#include <string.h>
#include <op_code.h>
#include <commons/config.h>
#include <commons/log.h>
#include <socket_utils.h>
#include <protocolo.h>
#include <planificador_corto_plazo.h>
#include <planificador_largo_plazo.h>
#include <kernel_syscalls.h>
#include <threads_kernel.h>
#include <planificador.h>
#include <stdlib.h>

// === Variables globales ===
t_log* logger;
int tiempo_suspension;
int puerto_memoria;
char* ip_memoria;
t_kernel_config kernel_config;
extern t_contexto_kernel kernel_ctx;
extern t_list* lista_cpus;
extern t_dictionary* dispositivos_io;
extern t_list* lista_global_procesos;
int puerto_io;
int puerto_interrupt;
int puerto_dispatch;
char* ingreso_ready;
char* log_level_str;
t_log_level info_log;

// === Prototipos ===
void cargar_configuracion(t_config* config);
void inicializar_estructuras_globales();

// === Main ===
int main(int argc, char* argv[]){

    if (argc < 3) {
        printf("Uso: ./bin/kernel <archivo_pseudocodigo> <tamanio_proceso>\n");
        return EXIT_FAILURE;
    }

    char* archivo_pseudocodigo = argv[1];
    int tamanio_proceso = atoi(argv[2]);

    t_log* logger_inicio = iniciar_logger("kernel.log", "KERNEL", LOG_LEVEL_INFO);

    t_config* config = leer_config("configK.cfg", logger_inicio);
    if (config == NULL) {
        log_error(logger_inicio, "Error al leer el archivo de configuración.");
        return EXIT_FAILURE;
    }
    log_destroy(logger_inicio);

    // Leer valores de configuración
    cargar_configuracion(config);
    inicializar_estructuras_globales();

    logger = iniciar_logger("kernel.log", "KERNEL", info_log);
    kernel_ctx.logger = logger;

    iniciar_hilos_escucha(puerto_io, puerto_dispatch, puerto_interrupt);

    // Iniciar planificadores (Largo/Mediano/Corto Plazo)
    iniciar_planificadores();

    crear_proceso_con_pseudocodigo(archivo_pseudocodigo, tamanio_proceso);

    while (1) {
        sleep(1); // o usleep(100000);
    }

    // config_destroy(config);
    // log_destroy(logger);
    // liberar_conexion(socket_memoria);

    return EXIT_SUCCESS;
}

// === Cargar configuración ===
void cargar_configuracion(t_config* config){
    ip_memoria = config_get_string_value(config, "IP_MEMORIA");
    puerto_memoria = config_get_int_value(config, "PUERTO_MEMORIA");
    puerto_dispatch = config_get_int_value(config, "PUERTO_ESCUCHA_DISPATCH");
    puerto_interrupt = config_get_int_value(config, "PUERTO_ESCUCHA_INTERRUPT");
    puerto_io = config_get_int_value(config, "PUERTO_ESCUCHA_IO");
    kernel_config.algoritmo_planificacion = config_get_string_value(config, "ALGORITMO_PLANIFICACION");
    ingreso_ready = config_get_string_value(config, "ALGORITMO_INGRESO_A_READY");
    kernel_config.alfa = config_get_string_value(config, "ALFA");
    kernel_config.estimacion_inicial = config_get_int_value(config, "ESTIMACION_INICIAL");
    tiempo_suspension = config_get_int_value(config, "TIEMPO_SUSPENSION");
    log_level_str = config_get_string_value(config, "LOG_LEVEL");

    info_log = log_level_from_string(log_level_str);
}

// === Inicialización de estructuras ===
void inicializar_estructuras_globales(){
    lista_cpus = list_create();
    dispositivos_io = dictionary_create();
    lista_global_procesos = list_create();
}