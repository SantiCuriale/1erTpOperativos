#include <hello.h>
#include <socket_utils.h>
#include <op_code.h>
#include <protocolo.h>
#include <string.h>
#include <commons/config.h>
#include <commons/log.h>
#include <pthread.h>
#include <stdlib.h>

//inicia logger, lee config, levanta servidor

 t_log* logger;  // Logger global
 t_config* config;


int main(int argc, char* argv[]){
	logger = iniciar_logger("memoria.log", "MEMORIA", LOG_LEVEL_INFO);
	config = leer_config("configM.cfg", logger);

	int puerto_memoria = config_get_int_value(config, "PUERTO_MEMORIA");
	iniciar_servidor_memoria(logger, puerto_memoria);

	return EXIT_SUCCESS;
}




//  void iterator(void* value) {
//  	log_info(logger,"%s", (char*) value);
//  }

//  int main(int argc, char* argv[]) {
//      logger = iniciar_logger("memoria.log","MEMORIA",LOG_LEVEL_INFO);
//      t_config* config = leer_config("configM.cfg",logger);

//      int puerto_memoria = config_get_int_value(config,"PUERTO_MEMORIA");
//      log_info(logger,"Escuchando en el puerto %d...",puerto_memoria);

//  	int socket_memoria = iniciar_servidor(puerto_memoria, logger);

//  	//conexion con kernel
//  	int cliente_kernel = esperar_cliente(socket_memoria, logger);	
//  	log_info(logger, "Se conectó el KERNEL (socket %d)", cliente_kernel);
//  	int cod_op_kernel = recibir_operacion(cliente_kernel, logger);
//  	if (cod_op_kernel == MENSAJE)
//      	recibir_mensaje(cliente_kernel, logger);

//  	//conexion con cpu	
//  	int cliente_cpu = esperar_cliente(socket_memoria, logger);
//  	log_info(logger, "Se conectó la CPU (socket %d)", cliente_cpu);
//  	int cod_op_cpu = recibir_operacion(cliente_cpu, logger);
//  	if (cod_op_cpu == MENSAJE)
//      	recibir_mensaje(cliente_cpu, logger);

	
	// por ahora solo escucha un cliente a la vez, lo proximo seria implementar hilos para q escuche a varios

    /*t_list* lista;
	while (1) {
		int cod_op = recibir_operacion(cliente_kernel,logger);
		log_info(logger, "Código de operación recibido: %d", cod_op);
		switch (cod_op) {
		case MENSAJE:
			recibir_mensaje(cliente_kernel,logger);
			break;
		case PAQUETE:
			lista = recibir_paquete(cliente_kernel);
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
	}*/
//  	return EXIT_SUCCESS;
//  }