// kernel_syscalls.c
#include "kernel_syscalls.h"
#include <planificador.h>
#include <threads_kernel.h>
#include <pthread.h>
#include <commons/collections/list.h>
#include <commons/collections/dictionary.h>
#include <commons/collections/queue.h>
#include <commons/log.h>
#include <string.h>
#include <stdlib.h>
#include <protocolo.h>
#include <sys/socket.h>

extern t_log* logger;
extern t_kernel_config kernel_config;
extern int socket_memoria;
extern int tiempo_suspension;
extern t_contexto_kernel kernel_ctx;

static int next_pid = 1000;

extern t_dictionary* dispositivos_io;
extern pthread_mutex_t mutex_io;
extern t_queue* cola_exit;
extern pthread_mutex_t mutex_exit;


void syscall_init_proc(char* path, int tamanio) {
    int pid = next_pid++;
    log_info(logger, "## (%d) - Solicitó syscall: INIT_PROC", pid);
    

    t_proceso_arch* proceso;

    proceso->pid = pid;
    proceso->tamanio = tamanio;
    proceso->arch = strdup(path);

    enviar_proceso(proceso, socket_memoria, INICIAR_PROCESO);
    int cod_op = recibir_operacion(socket_memoria, logger);

    if(cod_op == RESPUESTA_OK){
        crear_proceso(pid, tamanio, path);
        log_info(logger, "[SYSCALL INIT_PROC] Proceso creado: PID=%d, Tamaño=%d, Script=%s", pid, tamanio, path);
    } else {
        log_warning(logger, "Memoria rechazó INIT_PROC (PID=%d): no hay espacio. Queda en NEW en espera.", next_pid);
    }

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

void syscall_io(int socket_cpu, int socket_io, t_log* logger, t_pcb* pcb) {
    // 1. Recibir instrucción IO desde CPU
    t_instruc_io instruccion = recibir_instruct_io(socket_cpu);
    log_info(logger, "Kernel: Recibí syscall IO - Dispositivo: %s, Tiempo: %d", 
             instruccion.dispositivo, instruccion.tiempo);

    // 2. Buscar el dispositivo en el diccionario
    pthread_mutex_lock(&mutex_io);
    t_dispositivo_io* disp = dictionary_get(dispositivos_io, instruccion.dispositivo);

    if (disp == NULL) {
        pthread_mutex_unlock(&mutex_io);
        log_error(logger, "Dispositivo %s no encontrado. PID %d → EXIT", 
                  instruccion.dispositivo, pcb->pid);

        pthread_mutex_lock(&mutex_exit);
        queue_push(cola_exit, pcb);
        pthread_mutex_unlock(&mutex_exit);

        //ENCOLAR EN LA COLA DE EXIT QUE NO TENGO IDEA COMO SE HACE

        free(instruccion.dispositivo);
        return;
    }

    // 3. Buscar el PCB y moverlo a BLOCKED
    pcb->estado = ESTADO_BLOCKED; // función tuya
    queue_push(disp->cola_bloqueados, pcb);

    // 4. Si el dispositivo está libre, enviar la solicitud al módulo IO
    if (!disp->ocupado) {
        t_pcb* siguiente = queue_pop(disp->cola_bloqueados);

        t_peticion_io peticion;
        peticion.pid = siguiente->pid;
        peticion.tiempo_io = instruccion.tiempo;

        enviar_peticion_IO(&peticion, disp->socket);
        disp->ocupado = true;

        log_info(logger, "Kernel → IO %s: PID %d ejecutando IO (%d ms)", 
                 instruccion.dispositivo, peticion.pid, peticion.tiempo_io);
    }

    pthread_mutex_unlock(&mutex_io);
    free(instruccion.dispositivo); 
}
