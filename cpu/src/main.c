#include <hello.h>
#include <string.h>
#include <op_code.h>
#include <commons/config.h>
#include <commons/log.h>
#include <protocolo.h>

int main(int argc, char* argv[]) {
    //inicio el logger
    t_log* logger = iniciar_logger("cpu.log","CPU",LOG_LEVEL_INFO);

    //leo config
    t_config* config = leer_config("configC.cfg", logger);
    char* ip_memoria = config_get_string_value(config, "IP_MEMORIA");
    int puerto_memoria = config_get_int_value(config, "PUERTO_MEMORIA");
    char* ip_kernel = config_get_string_value(config, "IP_KERNEL");
    int puerto_dispatch = config_get_int_value(config, "PUERTO_KERNEL_DISPATCH");
    int puerto_interrupt = config_get_int_value(config, "PUERTO_KERNEL_INTERRUPT");

    //conexion memoria
    int conexion_memoria = crear_conexion(ip_memoria, puerto_memoria);
    enviar_mensaje("Hola Memoria, soy CPU", conexion_memoria, logger);
    log_info(logger, "Te conectaste a MEMORIA (socket %d)", conexion_memoria);

    //conexion kernel dispatch
    int conexion_kernel_dispatch = crear_conexion(ip_kernel, puerto_dispatch);
    enviar_mensaje("Hola Kernel Dispatch, soy CPU", conexion_kernel_dispatch, logger);
    log_info(logger, "Te conectaste a KERNEL DISPATCH (socket %d)", conexion_kernel_dispatch);

    //conexion kernel interrupt
    int conexion_kernel_interrupt = crear_conexion(ip_kernel, puerto_interrupt);
    enviar_mensaje("Hola Kernel Interrupt, soy CPU", conexion_kernel_interrupt, logger);
    log_info(logger, "Te conectaste a KERNEL INTERRUPT (socket %d)", conexion_kernel_interrupt);    

    config_destroy(config);
    log_destroy(logger);
    liberar_conexion(conexion_memoria);
    liberar_conexion(conexion_kernel_dispatch);
    liberar_conexion(conexion_kernel_interrupt);
    return EXIT_SUCCESS;
 
}

