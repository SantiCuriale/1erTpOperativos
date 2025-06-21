#ifndef KERNEL_IO_H
#define KERNEL_IO_H

#include <pthread.h>
#include <commons/log.h>
#include "planificador.h"

void manejarIO(int socket_cpu, int socket_io, t_log* logger, int pid_actual);

#endif
