#include <utils/include/hello.h>
#include <commons/config.h>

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


    //hago la conexion
    int conexion_memoria = crear_conexion(ip_memoria, puerto_memoria);
    int conexion_kernel_dispatch = crear_conexion(ip_kernel, puerto_dispatch);
    int conexion_kernel_interrupt = crear_conexion(ip_kernel, puerto_interrupt);

     if (conexion_memoria == -1 || conexion_kernel_dispatch == -1 || conexion_kernel_interrupt == -1){
         log_error(logger, "no se pudo hacer la conexion");
         return EXIT_FAILURE;
     }
    enviar_mensaje("hola kernel",conexion_kernel_dispatch);
    enviar_mensaje("hola kernel",conexion_kernel_interrupt);
    enviar_mensaje("hola kernel",conexion_memoria);

    //Prueba
    log_info(logger, "Te conectaste a MEMORIA (socket %d)", conexion_memoria);
    log_info(logger, "Te conectaste a KERNEL DISPATCH (socket %d)", conexion_kernel_dispatch);
    log_info(logger, "Te conectaste a KERNEL INTERRUPT (socket %d)", conexion_kernel_interrupt);    

    config_destroy(config);
    log_destroy(logger);
    liberar_conexion(conexion_memoria);
    liberar_conexion(conexion_kernel_dispatch);
    liberar_conexion(conexion_kernel_interrupt);
    return EXIT_SUCCESS;
 
}

