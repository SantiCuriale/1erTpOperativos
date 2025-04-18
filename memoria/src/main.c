#include <utils/include/hello.h>
#include <utils/include/socket_utils.h>
#include <utils/include/op_code.h>

t_log* logger;  // Logger global

void iterator(void* value) {
	log_info(logger,"%s", (char*) value);
}

int main(int argc, char* argv[]) {
    logger = iniciar_logger("memoria.log","MEMORIA",LOG_LEVEL_INFO);
    t_config* config = leer_config("configM.cfg",logger);

    int puerto = config_get_int_value(config,"PUERTO_MEMORIA");
    log_info(logger,"Escuchando en el puerto %d...",puerto);

    int server_fd = iniciar_servidor(puerto,logger);
    int cliente_fd = esperar_cliente(server_fd,logger); // por ahora solo escucha un cliente a la vez, lo proximo seria implementar hilos para q escuche a varios

    t_list* lista;
	while (1) {
		int cod_op = recibir_operacion(cliente_fd,logger);
		log_info(logger, "Código de operación recibido: %d", cod_op);
		switch (cod_op) {
		case MENSAJE:
			recibir_mensaje(cliente_fd,logger);
			break;
		case PAQUETE:
			lista = recibir_paquete(cliente_fd);
			log_info(logger, "Me llegaron los siguientes valores:\n");
			list_iterate(lista, iterator);  // sin cast, ya es del tipo correcto
			break;
		case INICIAR_PROCESO:
		case FINALIZAR_PROCESO:
		case SUSPENDER_PROCESO:
		case LEER_PAGINA:
		case ESCRIBIR_PAGINA:
		case OBTENER_MARCO:
		case MEMORY_DUMP:
		case -1:
			log_error(logger,"El cliente se desconecto. Terminando servidor");
			return EXIT_FAILURE;
		default:
			log_warning(logger,"Operacion desconocida");
			break;
		}
	}
	return EXIT_SUCCESS;
}