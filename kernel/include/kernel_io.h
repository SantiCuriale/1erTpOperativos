#ifndef KERNEL_IO_H
#define KERNEL_IO_H

void enviar_a_io(int pid, int tiempo_io);
void* escuchar_io(void* args);
#endif
