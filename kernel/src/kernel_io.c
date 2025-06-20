#include "kernel_io.h"
#include <threads_kernel.h>
#include <pthread.h>
#include <commons/log.h>
#include <protocolo.h>
#include <stdlib.h>
#include <unistd.h> // para sleep o usleep

extern int tiempo_suspension;
extern t_contexto_kernel kernel_ctx;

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


void manejar_syscall_io(int socket_cpu, int socket_io, t_log* logger) {
    t_peticion_io peticion = recibir_peticion_IO(socket_cpu);
    log_info(logger, "KERNEL: Recibí SYSCALL_IO → PID: %d, Tiempo: %d", peticion.pid, peticion.tiempo_io);

    enviar_peticion_IO(&peticion, socket_io);
    log_info(logger, "KERNEL: Petición IO enviada a módulo IO");
}

void syscall_io(t_pcb* pcb, int tiempo_io, t_log* logger) {
    pcb->estado = ESTADO_BLOCKED;
    log_info(logger, "## (%d) - Solicitó syscall: IO(%d)", pcb->pid, tiempo_io);

    // Enviar a IO
    enviar_a_io(pcb->pid, tiempo_io);

    // Iniciar hilo para suspender si es necesario NO SE QUE CARAJO SEHACE ACA
    //pthread_t hilo_susp;
    //pthread_create(&hilo_susp, NULL, temporizador_suspension, (void*) pcb);
    //pthread_detach(hilo_susp);
}

// ESO ES PARA MANEJAR LA SYSCALL DE IO QUE TE LLEGA DE CPU, KERNEL SOLO JECUTA IO CUANDO LE LLEGA UNA SYSCALL.