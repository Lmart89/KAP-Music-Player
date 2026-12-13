#ifndef KINDLE_PANTALLA_H
#define KINDLE_PANTALLA_H

#include "lvgl.h"

/* Abre /dev/fb0 y crea la pantalla de LVGL (L8, refresco parcial de tinta). */
lv_display_t *kp_crear(void);
/* Devuelve la pantalla que había al abrir y cierra el framebuffer. */
void kp_cerrar(void);
int kp_ancho(void);
int kp_alto(void);
/* Estructura del EPDC que respondió: PW2, Zelda, Rex o einkfb. */
const char *kp_variante(void);
/* Pide un refresco completo GC16 (con parpadeo) de toda la pantalla en el
   próximo cuadro, para limpiar restos tras cerrar diálogos o menús. */
void kp_limpiar(void);
/* Espera a que termine el último refresco de tinta enviado. */
void kp_esperar(void);

#endif
