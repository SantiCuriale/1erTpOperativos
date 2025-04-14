#include <utils/socket_utils.h>

void* serializar_paquete(t_paquete* paquete, int bytes);
void eliminar_paquete(t_paquete* paquete);


int iniciar_servidor(int puerto, t_log* logger){
    int socket_servidor;

    struct addrinfo hints, *servinfo;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    char puerto_str[6]; // 65535 + null = 6
    sprintf(puerto_str, "%d", puerto); // paso el entero del puerto a un char* por los parametro q necesita getaddrinfo

    getaddrinfo(NULL, puerto_str, &hints, &servinfo); 

    socket_servidor = socket(servinfo->ai_family,
                             servinfo->ai_socktype,
                             servinfo->ai_protocol);

    bind(socket_servidor, servinfo->ai_addr, servinfo->ai_addrlen);

    listen(socket_servidor, SOMAXCONN);
    
    freeaddrinfo(servinfo);
    log_trace(logger, "Listo para escuchar");

    return socket_servidor;
}


int esperar_cliente(int socket_servidor, t_log* logger){
	int socket_cliente = accept(socket_servidor,NULL,NULL);
	log_info(logger,"Se conecto un cliente");

	return socket_cliente;
}

int crear_conexion(char* ip, int puerto){
    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char puerto_str[6]; // máximo "65535" + null
    sprintf(puerto_str, "%d", puerto); // paso el entero del puerto a un char* por los parametro q necesita getaddrinfo

    getaddrinfo(ip, puerto_str, &hints, &server_info);

    int socket_cliente = socket(server_info->ai_family,
                                server_info->ai_socktype,
                                server_info->ai_protocol);

    connect(socket_cliente, server_info->ai_addr, server_info->ai_addrlen);

    freeaddrinfo(server_info);
    return socket_cliente;
}


void enviar_mensaje(char* mensaje, int socket_cliente){
	t_paquete* paquete = malloc(sizeof(t_paquete));

	paquete->codigo_operacion = MENSAJE;
	paquete->buffer = malloc(sizeof(t_buffer));
	paquete->buffer->size = strlen(mensaje) + 1;
	paquete->buffer->stream = malloc(paquete->buffer->size);
	memcpy(paquete->buffer->stream, mensaje, paquete->buffer->size);

	int bytes = paquete->buffer->size + 2*sizeof(int);

	void* a_enviar = serializar_paquete(paquete, bytes);

	send(socket_cliente, a_enviar, bytes, 0);

	free(a_enviar);
	eliminar_paquete(paquete);
}

void recibir_mensaje(int socket_cliente,t_log* logger){
	int size;
	char* buffer = recibir_buffer(&size, socket_cliente);
	log_info(logger, "Me llego el mensaje %s", buffer);
	free(buffer);
}

void* recibir_buffer(int* size, int socket_cliente)
{
	void * buffer;

	recv(socket_cliente, size, sizeof(int), MSG_WAITALL);
	buffer = malloc(*size);
	recv(socket_cliente, buffer, *size, MSG_WAITALL);

	return buffer;
}

void crear_buffer(t_paquete* paquete)
{
	paquete->buffer = malloc(sizeof(t_buffer));
	paquete->buffer->size = 0;
	paquete->buffer->stream = NULL;
}

int recibir_operacion(int socket_cliente)
{
	int cod_op;
	if(recv(socket_cliente, &cod_op, sizeof(int), MSG_WAITALL) > 0)
		return cod_op;
	else
	{
		close(socket_cliente);
		return -1;
	}
}

t_list* recibir_paquete(int socket_cliente)
{
	int size;
	int desplazamiento = 0;
	void * buffer;
	t_list* valores = list_create();
	int tamanio;

	buffer = recibir_buffer(&size, socket_cliente);
	while(desplazamiento < size)
	{
		memcpy(&tamanio, buffer + desplazamiento, sizeof(int));
		desplazamiento+=sizeof(int);
		char* valor = malloc(tamanio);
		memcpy(valor, buffer+desplazamiento, tamanio);
		desplazamiento+=tamanio;
		list_add(valores, valor);
	}
	free(buffer);
	return valores;
}

void* serializar_paquete(t_paquete* paquete, int bytes)
{
	void* magic = malloc(bytes);
	int desplazamiento = 0;

	memcpy(magic + desplazamiento, &(paquete->codigo_operacion), sizeof(int));
	desplazamiento+= sizeof(int);
	memcpy(magic + desplazamiento, &(paquete->buffer->size), sizeof(int));
	desplazamiento+= sizeof(int);
	memcpy(magic + desplazamiento, paquete->buffer->stream, paquete->buffer->size);
	desplazamiento+= paquete->buffer->size;

	return magic;
}

void eliminar_paquete(t_paquete* paquete)
{
	free(paquete->buffer->stream);
	free(paquete->buffer);
	free(paquete);
}

void liberar_conexion(int socket_cliente)
{
	close(socket_cliente);
}

void* serializar_peticion_IO(t_peticion_io* peticion){ // pido el puntero a t_peticion porq solo quiero leer los datos no me importa la estructura en si (son menos bytes) 
	void* buffer = malloc(sizeof(int)*2); // pid(int) + tiempo(int)
	int desplazamiento = 0;

	memcpy(buffer + desplazamiento,&(peticion->pid),sizeof(int));
	desplazamiento+=sizeof(int);
	memcpy(buffer + desplazamiento,&(peticion->tiempo_io),sizeof(int));
	desplazamiento+=sizeof(int); // copio los valores de los campos en el buffer

	return buffer;
}

void enviar_peticion_IO(t_peticion_io* peticion,int socket_IO){
	void* peticion_serializada = serializar_peticion_IO(&peticion);

	t_paquete* paquete = malloc(sizeof(t_paquete));
	paquete->codigo_operacion = SOLICITUD_IO; 
	paquete->buffer = malloc(sizeof(t_buffer)); // inicializo el buffer
	paquete->buffer->size = sizeof(int)*2; // tamanio que necesito para la peticion serializada
	paquete->buffer->stream=peticion_serializada; // cargo la peticion
	
	int size_total = sizeof(int)*4; // tengo op_code,size,pid,tiempo (4 ints)
	void* paquete_serializado = serializar_paquete(paquete, size_total);
	send(socket_IO , paquete_serializado , size_total , 0);

	free(paquete_serializado);
	free(peticion_serializada);
	eliminar_paquete(paquete);
}

t_peticion_io recibir_peticion_IO(int socket_cliente){
	int tamanio;
	void* buffer = recibir_buffer(tamanio,socket_cliente);

	t_peticion_io peticion;	
	int desplazamiento = 0;

    memcpy(&(peticion.pid),buffer+desplazamiento,sizeof(int));
	desplazamiento+=sizeof(int);
	memcpy(&(peticion.tiempo_io),buffer+desplazamiento,sizeof(int)); // copio los valores que trae el buffer al nuevo t_peticion_io

	free(buffer);
	return peticion;
}

