#ifndef KERNEL_IO_H
#define KERNEL_IO_H

#include <pthread.h>
#include <commons/log.h>
#include "planificador.h"

void enviar_a_io(int pid, int tiempo_io);

void manejar_syscall_io(int socket_cpu, int socket_io, t_log* logger);

void syscall_io(t_pcb* pcb, int tiempo_io, t_log* logger);

#endif
