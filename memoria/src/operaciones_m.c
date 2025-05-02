#include <memoria/include/operaciones_m.h>

t_list* crear_mock_list(){
    t_list* instrucciones = list_create();

    list_add(instrucciones,"IO PANTALLA 5000");
    list_add(instrucciones,"NO_OP 1");
    list_add(instrucciones,"EXIT");

    return instrucciones;
}
