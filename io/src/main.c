#include <hello.h>
#include <socket_utils.h>
#include <op_code.h>
#include <protocolo.h>
#include <commons/config.h>
#include <commons/log.h>
#include <thread_io.h>


int main(int argc, char* argv[]) {
    // me asguro de que se se indico el dispositivo
    if (argc != 2) {
        printf("Uso: %s [NOMBRE_DISPOSITIVO]\n", argv[0]);
        return EXIT_FAILURE;
    }
    
    char* nombre_dispositivo = argv[1];

    t_log_level nivel_log = LOG_LEVEL_INFO; // por defecto
    t_log* logger = iniciar_logger("IO.log", "IO", nivel_log); // inicial provisional

    // leo cfg
    t_config* config = leer_config("configI.cfg", logger); // usa el logger creado

    // configuro el lvl del logger
    char* log_level_str = config_get_string_value(config, "LOG_LEVEL");

    if (strcmp(log_level_str, "DEBUG") == 0) nivel_log = LOG_LEVEL_DEBUG;
    else if (strcmp(log_level_str, "TRACE") == 0) nivel_log = LOG_LEVEL_TRACE;
    else if (strcmp(log_level_str, "WARNING") == 0) nivel_log = LOG_LEVEL_WARNING;
    else if (strcmp(log_level_str, "ERROR") == 0) nivel_log = LOG_LEVEL_ERROR;

    // creo de nuevo el logger pero con el lvl q corresponde
    log_destroy(logger);
    logger = iniciar_logger("IO.log", "IO", nivel_log);
    log_info(logger, "iniciando modulo IO......");
    log_info(logger,"Iniciando IO: %s",nombre_dispositivo);

    // se conecta al kernel
    char* ip_kernel = config_get_string_value(config,"IP_KERNEL");
    int puerto_kernel = config_get_int_value(config,"PUERTO_KERNEL");

    int socket_kernel = crear_conexion(ip_kernel,puerto_kernel);

    log_info(logger, "IP KERNEL: %s", ip_kernel);
    log_info(logger, "PUERTO KERNEL: %d", puerto_kernel);

    handshake_de_io_kernel(socket_kernel, logger, nombre_dispositivo);
    
    while (1) {
        int cod_op = recibir_operacion(socket_kernel, logger);
        
        switch (cod_op) {
            case SOLICITUD_IO: {
                t_peticion_io peticion = recibir_peticion_IO(socket_kernel);

                t_args_io* args = malloc(sizeof(t_args_io));
                args->pid = peticion.pid;
                args->tiempo_io = peticion.tiempo_io;
                args->socket_kernel = socket_kernel;
                args->dispositivo = nombre_dispositivo;
                args->logger = logger;

                pthread_t hilo_io;
                pthread_create(&hilo_io, NULL, atender_io, args);
                pthread_detach(hilo_io);
                break;
            }
            case -1:{
                log_error(logger, "Se desconectó el Kernel");
                config_destroy(config);
                log_destroy(logger);
                liberar_conexion(socket_kernel);
                return EXIT_FAILURE;
            }
            case 1: {
                log_warning(logger, "Operacion desconocida en IO");
                break;
            }
        }
    }
    
    config_destroy(config);
    log_destroy(logger); // despues hacer una func terminar programa
    liberar_conexion(socket_kernel);
    return EXIT_SUCCESS;
}
