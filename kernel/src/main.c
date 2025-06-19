#include <hello.h>
#include <string.h>
#include <op_code.h>
#include <commons/config.h>
#include <commons/log.h>
#include <socket_utils.h>
#include <protocolo.h>
#include <threads_kernel.h>
#include <planificador.h>
#include <stdlib.h>

// Declaración global de logger
t_log* logger;
int tiempo_suspension; // lo usás en otros módulos

int main(int argc, char* argv[]) {
    // Validación de argumentos
    if (argc < 3) {
        printf("Uso: ./bin/kernel <archivo_pseudocodigo> <tamanio_proceso>\n");
        return EXIT_FAILURE;
    }

    char* archivo_pseudocodigo = argv[1];
    int tamanio_proceso = atoi(argv[2]);

    // Inicialización del logger
    t_log_level nivel_log = LOG_LEVEL_INFO;
    logger = iniciar_logger("kernel.log", "KERNEL", nivel_log); // Inicialización provisional

    // Leer archivo de configuración
    t_config* config = leer_config("configK.cfg", logger);
    if (config == NULL) {
        log_error(logger, "Error al leer el archivo de configuración.");
        return EXIT_FAILURE;
    }

    char* log_level_str = config_get_string_value(config, "LOG_LEVEL");
    if (log_level_str == NULL) {
        log_error(logger, "No se ha encontrado la configuración 'LOG_LEVEL'. Usando valor por defecto.");
        log_level_str = "INFO";  // Valor por defecto
    }

    // Ajustar nivel de log
    if (strcmp(log_level_str, "DEBUG") == 0) nivel_log = LOG_LEVEL_DEBUG;
    else if (strcmp(log_level_str, "TRACE") == 0) nivel_log = LOG_LEVEL_TRACE;
    else if (strcmp(log_level_str, "WARNING") == 0) nivel_log = LOG_LEVEL_WARNING;
    else if (strcmp(log_level_str, "ERROR") == 0) nivel_log = LOG_LEVEL_ERROR;

    log_destroy(logger);  // Liberamos el logger anterior
    logger = iniciar_logger("kernel.log", "KERNEL", nivel_log);
    kernel_ctx.logger = logger;

    // Leer valores de configuración
    char* ip_memoria = config_get_string_value(config, "IP_MEMORIA");
    int puerto_memoria = config_get_int_value(config, "PUERTO_MEMORIA");
    int puerto_dispatch = config_get_int_value(config, "PUERTO_ESCUCHA_DISPATCH");
    int puerto_interrupt = config_get_int_value(config, "PUERTO_ESCUCHA_INTERRUPT");
    int puerto_io = config_get_int_value(config, "PUERTO_ESCUCHA_IO");
    kernel_config.algoritmo_planificacion = strdup(config_get_string_value(config, "ALGORITMO_PLANIFICACION"));
    char* ingreso_ready = config_get_string_value(config, "ALGORITMO_INGRESO_A_READY");
    char* alfa = config_get_string_value(config, "ALFA");
    int estimacion_inicial = config_get_int_value(config, "ESTIMACION_INICIAL");
    tiempo_suspension = config_get_int_value(config, "TIEMPO_SUSPENSION");




    // Conectarse con Memoria
    int socket_memoria = crear_conexion(ip_memoria, puerto_memoria);
    if (socket_memoria == -1) {
        log_error(logger, "Error al conectar con la memoria.");
        return EXIT_FAILURE;
    }

    log_info(logger, "Conectado con MEMORIA (socket %d)", socket_memoria);
    
    // Iniciar hilos para escuchar CPU e IO
    iniciar_hilos_escucha(puerto_io, puerto_dispatch, puerto_interrupt);

    // Esperar hasta tener conexión de dispatch
    while (kernel_ctx.socket_dispatch == -1) {
        usleep(100);
    }


    // Esperar ENTER para arrancar planificación
    log_info(logger, "Presione ENTER para iniciar planificación...");
    getchar();

    // Iniciar planificadores (Largo/Mediano/Corto Plazo)
    iniciar_planificadores();

    // Crear proceso inicial desde pseudocódigo
    crear_proceso_con_pseudocodigo(archivo_pseudocodigo, tamanio_proceso, socket_memoria);

    // Recibir PCBs (simulación)
    recibir_pcb(kernel_ctx.socket_dispatch, logger);

    // Quedarse vivo
    pause();

    // Cleanup
    config_destroy(config);
    log_destroy(logger);
    liberar_conexion(socket_memoria);

    return EXIT_SUCCESS;
}
