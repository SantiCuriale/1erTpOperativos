#ifndef OP_CODE_H
#define OP_CODE_H

typedef enum {
    
    INICIAR_PROCESO,
    FINALIZAR_PROCESO,
    SUSPENDER_PROCESO,
    SOLICITUD_IO,
    FIN_IO,
    NOOP,
    GOTO,
    


    DESALOJO,
    EJECUTAR_CONTEXTO,
    DEVOLVER_CONTEXTO,

    READ,
    WRITE,
    OBTENER_MARCO,
    MEMORY_DUMP,

    
    SYSCALL_IO,
    SYSCALL_INIT_PROC,
    SYSCALL_DUMP_MEMORY,
    SYSCALL_EXIT,

    FETCH,
    MENSAJE,
    PAQUETE,
    HANDSHAKE,
    CONSULTAR_ESPACIO_LIBRE,
} op_code;

typedef struct {
    int pid;
    int tiempo_io;
} t_peticion_io;

typedef struct {
    int direccion;
    char* datos;
} t_instruc_write;

typedef struct {
    int direccion;
    int tamanio;
} t_instruc_read;
typedef struct {
    op_code codigo;
    void* instruccion;
} t_instruccion;  // Wrapper para que puedas meter todo en una sola lista



#endif
