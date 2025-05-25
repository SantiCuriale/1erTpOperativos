#include <hello.h>
#include <string.h>
#include <op_code.h>
#include <commons/config.h>
#include <commons/log.h>
#include <socket_utils.h>
#include <protocolo.h>
#include "threads_kernel.h"
#include "planificador.h"

// Declaración global de logger
t_log* logger;

int main(int argc, char* argv[]) {
    // Inicialización del logger
    t_log_level nivel_log = LOG_LEVEL_INFO; // Por defecto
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

    // Crear un nuevo logger con el nivel ajustado
    log_destroy(logger);  // Liberamos el logger anterior
    logger = iniciar_logger("kernel.log", "KERNEL", nivel_log);

    kernel_ctx.logger = logger;

    // Leer valores de configuración
    char* ip_memoria = config_get_string_value(config, "IP_MEMORIA");
    int puerto_memoria = config_get_int_value(config, "PUERTO_MEMORIA");
    int puerto_dispatch = config_get_int_value(config, "PUERTO_ESCUCHA_DISPATCH");
    int puerto_interrupt = config_get_int_value(config, "PUERTO_ESCUCHA_INTERRUPT");
    int puerto_io = config_get_int_value(config, "PUERTO_ESCUCHA_IO");
    char* planificacion = config_get_string_value(config, "ALGORITMO_PLANIFICACION");
    char* ingreso_ready = config_get_string_value(config, "ALGORITMO_INGRESO_A_READY");
    char* alfa = config_get_string_value(config, "ALFA");
    int estimacion_inicial = config_get_int_value(config, "ESTIMACION_INICIAL");
    int tiempo_suspension = config_get_int_value(config, "TIEMPO_SUSPENSION");
    char* log_level = config_get_string_value(config, "LOG_LEVEL");

    // Log de la configuración
    log_info(logger, "KERNEL arrancando...");
    log_info(logger, "IP_MEMORIA = %s", ip_memoria);
    log_info(logger, "PUERTO_MEMORIA = %d", puerto_memoria);
    log_info(logger, "PUERTO_DISPATCH = %d", puerto_dispatch);
    log_info(logger, "PUERTO_INTERRUPT = %d", puerto_interrupt);
    log_info(logger, "PUERTO_IO = %d", puerto_io);
    log_info(logger, "PLANIFICACION = %s", planificacion);
    log_info(logger, "INGRESO_READY = %s", ingreso_ready);
    log_info(logger, "ALFA = %s", alfa);
    log_info(logger, "ESTIMACION INICIAL = %d", estimacion_inicial);
    log_info(logger, "TIEMPO_SUSPENSION = %d", tiempo_suspension);
    log_info(logger, "LOG_LEVEL = %s", log_level);

    // Conectarse con Memoria
    int conexion = crear_conexion(ip_memoria, puerto_memoria);
    if (conexion == -1) {
        log_error(logger, "Error al conectar con la memoria.");
        return EXIT_FAILURE;
    }

    log_info(logger, "Conectado con MEMORIA (socket %d)", conexion);
    enviar_mensaje("Hola Memoria, soy KERNEL", conexion, logger);

    // Iniciar hilos para escuchar CPU e IO
    iniciar_hilos_escucha(puerto_io, puerto_dispatch, puerto_interrupt);

    // Esperar hasta tener conexión de dispatch
    while (kernel_ctx.socket_dispatch == -1) {
        usleep(1000);
    }

    // Iniciar planificadores
    iniciar_planificadores();

    // Crear procesos de prueba
    crear_proceso(1, 64);

    // Recibir PCBs de prueba (simulación)
    recibir_pcb(kernel_ctx.socket_dispatch, logger);
    recibir_pcb(kernel_ctx.socket_dispatch, logger);

    // Quedarse vivo
    pause();

    // Cleanup
    config_destroy(config);
    log_destroy(logger);
    liberar_conexion(conexion);

    return EXIT_SUCCESS;
}
