// kernel_syscalls.c
#include "kernel_syscalls.h"
#include "planificador.h"
#include "threads_kernel.h"
#include <commons/log.h>
#include <string.h>
#include <stdlib.h>
#include <protocolo.h>
#include <sys/socket.h>

extern t_log* logger;
extern t_kernel_config kernel_config;
extern int socket_memoria;

static int next_pid = 1000;

void syscall_init_proc(const char* path, int tamanio) {
    int pid = next_pid++;
    log_info(logger, "## (%d) - Solicitó syscall: INIT_PROC", pid);
    
        crear_proceso(pid, tamanio);
    log_info(logger, "## (%d) Se crea el proceso - Estado: NEW", pid);
    log_info(logger, "[SYSCALL INIT_PROC] Proceso creado: PID=%d, Tamaño=%d, Script=%s", pid, tamanio, path);
}

void syscall_exit(t_pcb* pcb,int socket_memoria) {
    pcb->estado = ESTADO_EXIT;
        log_info(logger, "## (%d) - Solicitó syscall: EXIT", pcb->pid);
    log_info(logger, "## (%d) Pasa del estado EXEC al estado EXIT", pcb->pid);
    log_info(logger, "## (%d) - Finaliza el proceso", pcb->pid);

    // Enviar a Memoria solicitud de FINALIZAR_PROCESO
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = FINALIZAR_PROCESO;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &(pcb->pid), sizeof(int));

    void* stream = serializar_paquete(paquete, paquete->buffer->size + 2 * sizeof(int));
    send(socket_memoria, stream, paquete->buffer->size + 2 * sizeof(int), 0);

    log_info(logger, "[KERNEL → MEMORIA] FINALIZE PID=%d", pcb->pid);

    free(stream);
    eliminar_paquete(paquete);
}

void syscall_dump_memory(t_pcb* pcb,int socket_memoria) {
    pcb->estado = ESTADO_BLOCKED;
        log_info(logger, "## (%d) - Solicitó syscall: DUMP_MEMORY", pcb->pid);
    log_info(logger, "## (%d) Pasa del estado EXEC al estado BLOCKED", pcb->pid);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = DUMP_MEMORY;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &(pcb->pid), sizeof(int));

    void* stream = serializar_paquete(paquete, paquete->buffer->size + 2 * sizeof(int));
    send(socket_memoria, stream, paquete->buffer->size + 2 * sizeof(int), 0);
    log_info(logger, "[KERNEL → MEMORIA] DUMP_MEMORY PID=%d", pcb->pid);

    free(stream);
    eliminar_paquete(paquete);

    // Acá debería haber lógica para esperar la respuesta y desbloquear o terminar el proceso
    // Esto dependerá de cómo está estructurada la recepción en el hilo de Memoria
} 
