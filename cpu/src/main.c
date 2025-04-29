#include <hello.h>
#include <cpu.h>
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

    // Conexiones
    int conexion_memoria = crear_conexion(ip_memoria, puerto_memoria);
    int conexion_dispatch = crear_conexion(ip_kernel, puerto_dispatch);
    int conexion_interrupt = crear_conexion(ip_kernel, puerto_interrupt);  

    log_info(logger, "CPU Conectada a Memoria y Kernel (los dos)");

    t_pcb pcb = recibir_pcb(conexion_dispatch, logger);

    while (1) {
        char* instruccion = fetch(conexion_memoria, pcb.program_counter, logger);

        if (instruccion == NULL) break;

        decode_and_execute(instruccion, logger);

        pcb.program_counter++;

        if (check_interrupt(conexion_interrupt, logger)) {
            log_info(logger, "Proceso interrumpido, finalizando.");
            free(instruccion);
            break;
        }

        free(instruccion);
    }

    config_destroy(config);
    log_destroy(logger);
    liberar_conexion(conexion_memoria);
    liberar_conexion(conexion_dispatch);
    liberar_conexion(conexion_interrupt);

    return EXIT_SUCCESS;
}

