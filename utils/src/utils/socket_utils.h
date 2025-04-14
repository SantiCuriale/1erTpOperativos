#ifndef SOCKET_UTILS_H
#define SOCKET_UTILS_H
#define _GNU_SOURCE
#define PUERTO "4444"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include<commons/log.h>
#include<commons/collections/list.h>
#include<commons/string.h>
#include<utils/op_code.h>

//  CLARAMENTE SON PARA EMPEZAR, LO PROXIMO ES DEFINIR EL PROTOCOLO, EL OPCODE NECESARIO
typedef struct
{
	int size;
	void* stream;
} t_buffer;

typedef struct
{
	op_code codigo_operacion;
	t_buffer* buffer;
} t_paquete;


/**
* @brief Inicia un servidor
* @param puerto Puerto donde se va a escuchar
* @param logger Logger
* @return Devuelve el socket servidor
*/
int iniciar_servidor(int puerto, t_log* logger);

int esperar_cliente(int servidor_fd, t_log* logger);

int crear_conexion(char* ip, int puerto);

void enviar_mensaje(char* mensaje, int socket_cliente);

void recibir_mensaje(int socket_cliente,t_log* logger);

void* recibir_buffer(int* size, int socket_cliente);

void crear_buffer(t_paquete* paquete);

void iterator(void* value);

int recibir_operacion(int);

t_list* recibir_paquete(int);

void* serializar_paquete(t_paquete* paquete, int bytes);

void eliminar_paquete(t_paquete* paquete);

void liberar_conexion(int socket_cliente);

void* serializar_peticion_IO(t_peticion_io* peticion);

void enviar_peticion_IO(t_peticion_io* peticion,int socket_IO);

t_peticion_io recibir_peticion_IO(int socket_cliente);

#endif