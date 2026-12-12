#pragma once
#include "lvgl.h"

/* Boceto de la pantalla «Sonando» de KAP con LVGL (datos de mentira).
   al_salir: lo llama la pestaña «Más». */
void kapb_crear(void (*al_salir)(lv_event_t *));
