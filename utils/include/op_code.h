#ifndef OP_CODE_H
#define OP_CODE_H

typedef enum {
    
    INICIAR_PROCESO,
    FINALIZAR_PROCESO,
    SUSPENDER_PROCESO,
    SOLICITUD_IO,
    FIN_IO,


    DESALOJO,
    EJECUTAR_CONTEXTO,
    DEVOLVER_CONTEXTO,

    LEER_PAGINA,
    ESCRIBIR_PAGINA,
    OBTENER_MARCO,
    MEMORY_DUMP,

    
    SYSCALL_IO,
    SYSCALL_INIT_PROC,
    SYSCALL_DUMP_MEMORY,
    SYSCALL_EXIT,

    MENSAJE,
    PAQUETE,
    HANDSHAKE,
    CONSULTAR_ESPACIO_LIBRE,
} op_code;

typedef struct {
    int pid;
    int tiempo_io;
} t_peticion_io;

#endif
