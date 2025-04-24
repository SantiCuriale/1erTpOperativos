#include <include/thread_io.h>
#include <socket_utils.h>
#include <stdlib.h>
#include <string.h>

void* atender_io(void* args){
    t_args_io* datos = (t_args_io*) args;

    log_info(datos->logger, "## PID: %d - Inicio de IO - Tiempo: %d", datos->pid, datos->tiempo_io);
    usleep(datos->tiempo_io);  
    log_info(datos->logger, "## PID: %d - Fin de IO", datos->pid);

    enviar_mensaje("FIN IO", datos->socket_kernel, datos->logger);

    free(datos);
    return NULL;
}