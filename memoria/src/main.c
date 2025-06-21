#include <hello.h>
#include <socket_utils.h>
#include <op_code.h>
#include <protocolo.h>
#include <string.h>
#include <commons/config.h>
#include <commons/log.h>
#include <pthread.h>
#include <stdlib.h>
#include <operaciones_m.h>
#include <threads_mem.h>

//inicia logger, lee config, levanta servidor
t_log* logger; 
t_config* config;

//mandar a cpu x handshake o funcion aparte
int tam_pagina;
int entradas_por_tabla;
int cantidad_niveles;
int cantidad_marcos = 0;
bool* bitmap_marcos;
void* memoria_usuario;
t_list* lista_procesos = NULL; // lista de t_proceso*
t_list* lista_scripts = NULL;
t_list* lista_entradas_swap;
char* ruta_base_scripts;
int retardo_memoria;

int main(int argc, char* argv[]){
	logger = log_create("memoria.log", "MEMORIA", true , LOG_LEVEL_INFO);
	logger = iniciar_logger("memoria.log", "MEMORIA", LOG_LEVEL_INFO);
	config = leer_config("configM.cfg", logger);

	int puerto_memoria = config_get_int_value(config, "PUERTO_ESCUCHA");
	
	int tam_memoria = config_get_int_value(config, "TAM_MEMORIA");
	tam_pagina = config_get_int_value(config, "TAM_PAGINA");
	entradas_por_tabla = config_get_int_value(config, "ENTRADAS_POR_TABLA");
	cantidad_niveles = config_get_int_value(config, "CANTIDAD_NIVELES");
	ruta_base_scripts = config_get_string_value(config, "PATH_INSTRUCCIONES");
	retardo_memoria = config_get_int_value(config, "RETARDO_MEMORIA");


	cantidad_marcos = tam_memoria / tam_pagina;
	memoria_usuario = malloc(tam_memoria);
	bitmap_marcos = calloc(cantidad_marcos, sizeof(bool)); // false = libre
	lista_procesos = list_create();

	log_info(logger, "Memoria principal reservada (%d bytes)", tam_memoria);
	log_info(logger, "Cantidad de marcos: %d", cantidad_marcos);

	for (int i = 0; i < cantidad_marcos; i++) {
    	printf("Marco %d está %s\n", i, bitmap_marcos[i] ? "ocupado" : "libre");
	}

	iniciar_servidor_memoria(logger, puerto_memoria);


	return EXIT_SUCCESS;
}