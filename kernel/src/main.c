#include <hello.h>
#include <string.h>
#include <op_code.h>
#include <commons/config.h>
#include <commons/log.h>
#include <protocolo.h>

void terminar_programa(int conexion, int socket_dispatch, int socket_interrupt, int socket_io, int cliente_dispatch, int cliente_interrupt, int cliente_io, t_log* logger, t_config* config);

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

    //prueba

    int puerto_dispatch = config_get_int_value(config, "PUERTO_ESCUCHA_DISPATCH");
    int puerto_interrupt = config_get_int_value(config, "PUERTO_ESCUCHA_INTERRUPT");
    int puerto_io = config_get_int_value(config, "PUERTO_ESCUCHA_IO");

    log_info(logger, "Configuración leída:");
    log_info(logger, "IP_MEMORIA = %s", ip_memoria);
    log_info(logger, "PUERTO_MEMORIA = %d", puerto_memoria);
    log_info(logger, "ALGORITMO_PLANIFICACION = %s", algoritmo);
    log_info(logger, "TIEMPO_SUSPENSION = %d", suspencion);
    log_info(logger, "LOG_LEVEL = %s", log_level_str);
    //prueba
    log_info(logger, "PUERTO_DISPATCH = %d", puerto_dispatch);
    log_info(logger, "PUERTO_INTERRUPT = %d", puerto_interrupt);
    log_info(logger, "PUERTO_IO = %d", puerto_io);
    
    //conexion memoria
    int conexion = crear_conexion(ip_memoria,puerto_memoria);
    log_info(logger, "Conexión a memoria establecida (socket %d)", conexion);
    enviar_mensaje("Hola Memoria, soy KERNEL",conexion,logger);

    //conexion demas
    int socket_dispatch = iniciar_servidor(puerto_dispatch, logger);
    int socket_interrupt = iniciar_servidor(puerto_interrupt, logger);
    int socket_io = iniciar_servidor(puerto_io, logger);
    
    //cpu dispatch
    int cliente_dispatch = esperar_cliente(socket_dispatch, logger);
    log_info(logger, "CPU conectada por DISPATCH (socket %d)", cliente_dispatch);
    int cod_op_dispatch = recibir_operacion(cliente_dispatch, logger);
    if (cod_op_dispatch == MENSAJE)
        recibir_mensaje(cliente_dispatch, logger);

    
    //cpu interrupt
    int cliente_interrupt = esperar_cliente(socket_interrupt, logger);
    log_info(logger, "CPU conectada por INTERRUPT (socket %d)", cliente_interrupt);
    int cod_op_interrupt = recibir_operacion(cliente_interrupt, logger);
    if (cod_op_interrupt == MENSAJE)
        recibir_mensaje(cliente_interrupt, logger);

    //io
    int cliente_io = esperar_cliente(socket_io, logger);
    log_info(logger, "IO conectada por (socket %d)", cliente_io);
    int cod_op_io = recibir_operacion(cliente_io, logger);
    if (cod_op_io == MENSAJE)
        recibir_mensaje(cliente_io, logger);

    terminar_programa(conexion,socket_dispatch,socket_interrupt,socket_io,cliente_dispatch,cliente_interrupt,cliente_io,logger,config);
    return EXIT_SUCCESS;
}

void terminar_programa(int conexion, int socket_dispatch, int socket_interrupt, int socket_io, int cliente_dispatch, int cliente_interrupt, int cliente_io, t_log* logger, t_config* config){
    config_destroy(config);
    log_destroy(logger); // despues hacer una func terminar programa
    liberar_conexion(conexion);
    liberar_conexion(socket_dispatch);
    liberar_conexion(socket_interrupt);
    liberar_conexion(socket_io);
    liberar_conexion(cliente_dispatch);
    liberar_conexion(cliente_interrupt);
    liberar_conexion(cliente_io);
}