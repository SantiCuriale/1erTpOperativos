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
#include <op_code.h>
#include <socket_utils.h>
#include <semaphore.h>

extern t_log* logger;
extern int tiempo_suspension;
extern int puerto_memoria;
extern char* ip_memoria;

extern int next_pid;

extern t_dictionary* dispositivos_io;
extern pthread_mutex_t mutex_io;
extern pthread_mutex_t mutex_exit;
extern t_list* lista_global_procesos;
extern pthread_mutex_t mutex_ready;
extern t_list* lista_ready;
extern sem_t sem_procesos_ready;
extern sem_t sem_procesos_new;

extern t_pcb* pcb_en_ejecucion;

void syscall_init_proc(char* path, int tamanio) {

    int pid = next_pid++;
    log_info(logger, "## (%d) - Solicitó syscall: INIT_PROC", pid);
    crear_proceso(pid, tamanio, path);
    log_info(logger, "## (%d) Creado y encolado en NEW. Esperando espacio en Memoria.", pid);
}

void syscall_exit(t_pcb* pcb) {
    log_info(logger, "## (%d) - Solicitó syscall: EXIT", pcb->pid);
    
    // 1. El PCB debe estar en EXEC cuando llega aca
    // Si viene con otro estado, corregirlo
    if (pcb->estado != ESTADO_EXEC) {
        log_warning(logger, "## (%d) PCB vino con estado %d, debería ser EXEC (2)", pcb->pid, pcb->estado);
        pcb->estado = ESTADO_EXEC; // Corregir el estado
    }
    
    // 2. Usar cambiar_estado_con_metricas para pasar a EXIT
    // Esto se encarga de actualizar el tiempo en EXEC y cambiar correctamente
    cambiar_estado_con_metricas(pcb, ESTADO_EXIT);
    
    log_info(logger, "## (%d) - Pasa del estado EXEC al estado EXIT", pcb->pid);
    
    // 3. Mostrar métricas finales
    loggear_metricas_estado(pcb);
    
    log_info(logger, "## (%d) - Finaliza el proceso", pcb->pid);
    
    // 4. Comunicación con memoria
    int socket_memoria = crear_conexion(ip_memoria, puerto_memoria);
    
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = FINALIZAR_PROCESO;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = sizeof(int);
    paquete->buffer->stream = malloc(sizeof(int));
    memcpy(paquete->buffer->stream, &(pcb->pid), sizeof(int));

    void* stream = serializar_paquete(paquete, paquete->buffer->size + 2 * sizeof(int));
    send(socket_memoria, stream, paquete->buffer->size + 2 * sizeof(int), 0);

    log_info(logger, "[KERNEL → MEMORIA] FINALIZAR_PROCESO PID=%d", pcb->pid);

    int respuesta = recibir_operacion(socket_memoria, logger);
    if (respuesta == RESPUESTA_OK) {
        log_info(logger, "[MEMORIA → KERNEL] Confirmación de finalización PID=%d", pcb->pid);
        log_info(logger, "## (%d) - Finaliza el proceso", pcb->pid);
        
        sem_post(&sem_procesos_new); // avisar al PLP que hay espacio
    } else {
        log_error(logger, "Error al finalizar PID=%d en Memoria", pcb->pid);
    }

    log_info(logger, "[METRICAS] PID=%d - Estado final: EXIT - Estimación final: %.2f", pcb->pid, pcb->estimacion_rafaga);

    liberar_conexion(socket_memoria);
    free(stream);
    eliminar_paquete(paquete);
}

void syscall_dump_memory(t_pcb* pcb) {
    cambiar_estado_con_metricas(pcb, ESTADO_BLOCKED);

    log_info(logger, "## (%d) - Solicitó syscall: DUMP_MEMORY", pcb->pid);
    log_info(logger, "## (%d) Pasa del estado EXEC al estado BLOCKED", pcb->pid);

    int socket_memoria = crear_conexion(ip_memoria, puerto_memoria);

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

    int cod_op = recibir_operacion(socket_memoria, logger);
    if(cod_op == DUMP_FINALIZADO_OK){
        
        cambiar_estado_con_metricas(pcb, ESTADO_READY);

        pthread_mutex_lock(&mutex_ready);
        list_add(lista_ready, pcb);
        pthread_mutex_unlock(&mutex_ready);
        sem_post(&sem_procesos_ready);

        log_info(logger, "## (%d) Dump exitoso, proceso desbloqueado y en READY", pcb->pid);
    } if (cod_op == DUMP_ERROR){

        cambiar_estado_con_metricas(pcb, ESTADO_EXIT);

        destruir_pcb(pcb);

        log_error(logger, "## (%d) Dump fallido. Proceso enviado a EXIT", pcb->pid);
    
    }
    
} 

void syscall_io(t_instruc_io instruccion, t_log* logger, t_pcb* pcb) {
    log_info(logger, "## (%d) - Solicitó syscall: IO ", pcb->pid);
    log_info(logger, "Kernel: Recibí syscall IO - Dispositivo: %s, Tiempo: %d", instruccion.dispositivo, instruccion.tiempo);

    pthread_mutex_lock(&mutex_io);
    t_dispositivo_io* disp = dictionary_get(dispositivos_io, instruccion.dispositivo);

    if (disp == NULL) {
        
        pthread_mutex_unlock(&mutex_io);

        log_error(logger, "Dispositivo %s no encontrado. PID %d → EXIT", instruccion.dispositivo, pcb->pid);
        
        finalizar_proceso(pcb);
        return;
    }

        // Si viene con otro estado, corregirlo
    if (pcb->estado != ESTADO_EXEC) {
        log_warning(logger, "## (%d) PCB vino con estado %d, debería ser EXEC (2)", pcb->pid, pcb->estado);
        pcb->estado = ESTADO_EXEC; // Corregir el estado
    }

    // 3. Buscar el PCB y moverlo a BLOCKED
    cambiar_estado_con_metricas(pcb, ESTADO_BLOCKED);
    pcb->tiempo_io_pendiente = instruccion.tiempo;
    queue_push(disp->cola_bloqueados, pcb);

    actualizar_pcb_en_lista_global(pcb);

    pthread_t hilo_timer;
    pthread_create(&hilo_timer, NULL, temporizador_suspension, (void*)pcb);
    pthread_detach(hilo_timer);

    log_info(logger, "## (%d) - Bloqueado por IO: %s", pcb->pid, instruccion.dispositivo);

    // 4. Si el dispositivo está libre, enviar la solicitud al módulo IO
    if (!disp->ocupado) {
        t_pcb* siguiente = queue_pop(disp->cola_bloqueados);

        t_peticion_io peticion;
        peticion.pid = siguiente->pid;
        peticion.tiempo_io = siguiente->tiempo_io_pendiente;

        enviar_peticion_IO(&peticion, disp->socket);
        disp->ocupado = true;

        log_info(logger, "Kernel → IO %s: PID %d ejecutando IO (%d ms)", instruccion.dispositivo, peticion.pid, peticion.tiempo_io);
    }

    pthread_mutex_unlock(&mutex_io);
}
