#pragma once
#include "lvgl.h"

/* Boceto de la pantalla «Sonando» de KAP con LVGL (datos de mentira).
   al_salir: lo llama la pestaña «Más». */
void kapb_crear(void (*al_salir)(lv_event_t *));
/* La pantalla se apaga (tapa, botón de encendido o el reposo del Kindle): si=1 pinta la
   pantalla de reposo de KAP sobre todo; si=0 la quita y repinta todo con un refresco completo. */
void kapb_dormir(int si);
