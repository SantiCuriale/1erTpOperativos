#include "kernel_io.h"
#include "threads_kernel.h"
#include <pthread.h>
#include <commons/log.h>
#include <protocolo.h>
#include <stdlib.h>
#include <unistd.h> // para sleep o usleep

void enviar_a_io(int pid, int tiempo_io) {
t_peticion_io peticion;
peticion.pid = pid;
peticion.tiempo_io = tiempo_io;
if (kernel_ctx.socket_io == -1) {
    log_error(kernel_ctx.logger, "[IO] Socket no disponible para enviar petición");
    return;
}

log_info(kernel_ctx.logger, "[IO] Enviando petición IO: PID=%d Tiempo=%d ms", pid, tiempo_io);
enviar_peticion_IO(&peticion, kernel_ctx.socket_io);
}

