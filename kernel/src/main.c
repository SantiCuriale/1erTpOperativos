#include <utils/hello.h>
#include <string.h>
#include <commons/config.h>
#include <commons/log.h>

int main(int argc, char* argv[]) {
    // creo un logger default
    t_log_level nivel_log = LOG_LEVEL_INFO; // por defecto
    t_log* logger = iniciar_logger("kernel.log", "KERNEL", nivel_log); // inicial provisional

    // leo cfg
    t_config* config = leer_config("configK.cfg", logger); // usa el logger creado

    // configuro el lvl del logger
    char* log_level_str = config_get_string_value(config, "LOG_LEVEL");

    if (strcmp(log_level_str, "DEBUG") == 0) nivel_log = LOG_LEVEL_DEBUG;
    else if (strcmp(log_level_str, "TRACE") == 0) nivel_log = LOG_LEVEL_TRACE;
    else if (strcmp(log_level_str, "WARNING") == 0) nivel_log = LOG_LEVEL_WARNING;
    else if (strcmp(log_level_str, "ERROR") == 0) nivel_log = LOG_LEVEL_ERROR;

    // creo de nuevo el logger pero con el lvl q corresponde
    log_destroy(logger);
    logger = iniciar_logger("kernel.log", "KERNEL", nivel_log);

    log_info(logger, "iniciando modulo kernel......");

    char* ip_memoria = config_get_string_value(config,"IP_MEMORIA");
    int puerto_memoria = config_get_int_value(config,"PUERTO_MEMORIA");
    char* algoritmo = config_get_string_value(config,"ALGORITMO_PLANIFICACION");
    int suspencion = config_get_int_value(config,"TIEMPO_SUSPENSION");

    log_info(logger, "Configuración leída:");
    log_info(logger, "IP_MEMORIA = %s", ip_memoria);
    log_info(logger, "PUERTO_MEMORIA = %d", puerto_memoria);
    log_info(logger, "ALGORITMO_PLANIFICACION = %s", algoritmo);
    log_info(logger, "TIEMPO_SUSPENSION = %d", suspencion);
    log_info(logger, "LOG_LEVEL = %s", log_level_str);

    leer_consola(logger);

    int conexion = crear_conexion(ip_memoria,puerto_memoria);
    enviar_mensaje("MENSAJEANDO ANDO",conexion);

    config_destroy(config);
    log_destroy(logger); // despues hacer una func terminar programa
    liberar_conexion(conexion);
    return EXIT_SUCCESS;
}
