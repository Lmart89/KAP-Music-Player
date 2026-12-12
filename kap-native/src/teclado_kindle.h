#ifndef TECLADO_KINDLE_H
#define TECLADO_KINDLE_H

#include "lvgl.h"

/* Teclado en pantalla con la distribución y el comportamiento del de Folio.
   Uno por app. letra: la de las teclas de letras; especial: la de 123, ABC…
   Manda LV_EVENT_READY al pulsar ↵ en un campo de una sola línea. */
lv_obj_t *kt_crear(lv_obj_t *padre, const lv_font_t *letra, const lv_font_t *especial);
void kt_set_campo(lv_obj_t *teclado, lv_obj_t *ta);
lv_obj_t *kt_get_campo(lv_obj_t *teclado);
/* Cierra el globo de variantes si está abierto (p. ej. al esconder el teclado) */
void kt_cerrar_globo(void);

#endif
