#ifndef KERNEL_SYSCALLS_H
#define KERNEL_SYSCALLS_H

#include "planificador.h"

// Prototipos de funciones para las syscalls de procesos

// Crea un nuevo proceso y lo encola en NEW (no bloquea el proceso llamador)
void syscall_init_proc(const char* path, int tamanio);

// Finaliza el proceso llamador, lo pasa a EXIT y avisa a Memoria
void syscall_exit(t_pcb* pcb,int socket_memoria);

// Solicita un DUMP a Memoria, bloquea el proceso hasta recibir respuesta
void syscall_dump_memory(t_pcb* pcb,int socket_memoria);

#endif // KERNEL_SYSCALLS_H
