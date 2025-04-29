#ifndef CPU_H
#define CPU_H

#include <stdbool.h>
#include <commons/log.h>

typedef struct {
    int pid;
    int program_counter;
} t_pcb;

t_pcb recibir_pcb(int socket_dispatch, t_log* logger);

char* fetch(int socket_memoria, int program_counter, t_log* logger);

void decode_and_execute(char* instruccion, t_log* logger);

bool check_interrupt(int socket_interrupt, t_log* logger);

#endif