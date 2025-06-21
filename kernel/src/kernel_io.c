#include "kernel_io.h"
#include <threads_kernel.h>
#include <pthread.h>
#include <commons/log.h>
#include <protocolo.h>
#include <stdlib.h>
#include <unistd.h> // para sleep o usleep

extern int tiempo_suspension;
extern t_contexto_kernel kernel_ctx;

void manejarIO(int socket_cpu, int socket_io, t_log* logger, int pid_actual) {
    // 1. recibir instruccion IO desde CPU
    t_instruc_io instruccion = recibir_instruct_io(socket_cpu);
    log_info(logger, "Kernel: Recibí syscall IO - Dispositivo: %s, Tiempo: %d", 
             instruccion.dispositivo, instruccion.tiempo);

    // 2. armar t_peticion_io con PID y tiempo
    t_peticion_io peticion;
    peticion.pid = pid_actual;
    peticion.tiempo_io = instruccion.tiempo;

    // 3. enviar petición al módulo IO
    enviar_peticion_IO(&peticion, socket_io);
    log_info(logger, "Kernel → IO: Enviada solicitud IO para PID %d - Tiempo: %d", 
             peticion.pid, peticion.tiempo_io);

    // 4. esperar confirmacion de fin
    char* respuesta = recibir_mensaje2(socket_io, logger);
    if (strcmp(respuesta, "FIN IO") == 0) {
        log_info(logger, "Kernel: IO finalizada para PID %d", pid_actual);
    } else {
        log_warning(logger, "Kernel: Mensaje inesperado del módulo IO: %s", respuesta);
    }

    free(respuesta);
    free(instruccion.dispositivo); 
}


// ESO ES PARA MANEJAR LA SYSCALL DE IO QUE TE LLEGA DE CPU, KERNEL SOLO JECUTA IO CUANDO LE LLEGA UNA SYSCALL.