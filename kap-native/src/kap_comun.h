/* Lo que comparten las pantallas de KAP nativo (kap_boceto.c: marco, Sonando y kapd;
   kap_canciones.c: Canciones). Medidas en píxeles de la pantalla de 1072 de ancho,
   escaladas con U(). */
#pragma once
#include "lvgl.h"

extern int ancho;
#define U(v) ((int32_t)((v) * ancho / 1072))

#define NEGRO lv_color_hex(0x000000)
#define BLANCO lv_color_hex(0xffffff)
#define GRIS_CLARO lv_color_hex(0xeeeeee)   /* fondos de la carátula, los círculos, la fila que suena */
#define GRIS_PISTA lv_color_hex(0xdddddd)   /* barra de progreso vacía, separador, pulsado */
#define GRIS_BORDE lv_color_hex(0xbbbbbb)
#define GRIS_TEXTO lv_color_hex(0x555555)
#define GRIS_ICONO lv_color_hex(0x444444)
#define GRIS_NOTA lv_color_hex(0x333333)

/* Letras (Inter) */
extern const lv_font_t *f_chip, *f_can_titulo, *f_can_sub, *f_fila, *f_fila_s, *f_dato, *f_pag,
    *f_mini_t, *f_mini_s, *f_atras, *f_r_nombre, *f_r_estado, *f_r_fila, *f_r_fila_s, *f_r_cab;

/* Iconos dibujados; cada uno con su caja de diseño (ver dibujar_icono) */
typedef enum { IC_NOTA, IC_ANT, IC_SIG, IC_PAUSA, IC_PLAY, IC_P_SONANDO, IC_P_CANCIONES,
               IC_P_RADIO, IC_P_MAS, IC_ESTADO, IC_WIFI, IC_BATERIA,
               IC_CARPETA, IC_LISTA, IC_NOTITA, IC_PAUSA_P, IC_PLAY_P, IC_SIG_P, IC_RADIO_G,
               IC_RADIO_XL } Icono;

lv_obj_t *icono(lv_obj_t *padre, Icono ic, int w, int h, lv_color_t color);
void *leer_archivo(const char *ruta, size_t *n);
const lv_font_t *letra_inter(int peso, int px);   /* peso: 0 normal, 1 semi, 2 negrita */
void icono_cambiar(lv_obj_t *o, Icono ic);
lv_obj_t *caja(lv_obj_t *padre, int x, int y, int w, int h);
lv_obj_t *texto(lv_obj_t *padre, const lv_font_t *f, lv_color_t color, const char *t);
lv_obj_t *boton(lv_obj_t *padre, int x, int y, int w, int h, int radio, lv_color_t fondo,
                lv_event_cb_t cb, void *dato);
void poner_texto(lv_obj_t *l, const char *t);
void titulo_de(const char *ruta, char *b, size_t n);
void tiempo_txt(char *b, size_t n, double s);
void avisar(const char *txt);
void avisar_largo(const char *txt);   /* 4 s */
void abrir_volumen(lv_event_t *e);   /* la tarjeta del volumen */

/* Estado de kapd (o de mentira) */
typedef struct {
    char state[16];        /* playing, paused, stopped, connecting, error */
    int radio;
    double pos, dur;       /* segundos */
    int vol, repetir;      /* repetir: 0 no, 1 todas, 2 una */
    int aleatorio, index, count, bt;
    int sleep;             /* minutos que le quedan al temporizador (0 = no) */
    int station_n;         /* la emisora que suena, desde 1 (0 = ninguna) */
    char last_station[1024]; /* la url de la última emisora */
    char path[1024], station[256], error[256], source[16], source_arg[1024], folder[1024];
} Estado;

extern Estado st;
extern int con_kapd;
int kapd_orden(const char *orden, char *resp, size_t n);
void mandar(const char *orden);   /* orden a kapd + releer el estado + repintar Sonando */
int sonando_ahora(void);          /* suena (o conecta la radio) */

/* Pestañas: 0 Sonando, 1 Canciones, 2 Radio */
void ir_pestana(int n);

/* kap_canciones.c */
lv_obj_t *can_crear(lv_obj_t *padre);  /* devuelve su panel (escondido) */
void can_mostrar(void);   /* al entrar en la pestaña: relee la biblioteca y pinta */
void can_tick(void);      /* cada segundo con la pestaña a la vista */
void can_ver_listas(void); /* la próxima vez que se muestre: la vista de listas */

/* kap_radio.c */
lv_obj_t *rad_crear(lv_obj_t *padre);
void rad_mostrar(void);
void rad_tick(void);

/* kap_portada.c: portadas en gris de lado × lado (píxeles reales), o NULL */
int portadas_activas(void);
void portadas_cambiar(void);
const lv_image_dsc_t *portada_cancion(const char *ruta, int lado);
const lv_image_dsc_t *portada_carpeta(const char *dir, int lado, int con_canciones);
const lv_image_dsc_t *portada_emisora(const char *nombre, int lado);
void refrescar_pestana(void);   /* vuelve a pintar la pestaña que se ve */

/* kap_idioma.c: el idioma (inglés o español, como la app) */
const char *tr(const char *s);        /* el texto en el idioma de la app */
int idioma_es(void);
const char *idioma_ajuste(void);      /* "auto", "en" o "es" */
void idioma_poner(const char *v);
void reiniciar_app(void);             /* vuelve a abrir la app (para el idioma nuevo) */

/* kap_wifi.c: canciones por Wi-Fi (servidor web mientras la pantalla está abierta) */
void wifi_abrir(void);
void wifi_tick(void);   /* cada segundo */

/* kap_dialogo.c: lo de encima (tarjetas y el diálogo con teclado), compartido */
#define DLG_OPC_MAX 10
typedef const char *(*DlgHecho)(const char *const *valores);   /* NULL = bien (se cierra) o el aviso */
void dlg_cerrar(void);
int dlg_abierto(void);
void dlg_confirmar(const char *txt, const char *ok, void (*si)(void));
void dlg_elegir(const char *titulo, const char *const *opciones, int n, void (*elegida)(int));
void dlg_pedir(const char *titulo, const char *explica, int n, const char *const *pistas,
               const char *const *iniciales, const char *boton_ok, DlgHecho hecho);
lv_obj_t *boton_texto(lv_obj_t *padre, int x, int y, int w, int h, int oscuro, const char *t, lv_event_cb_t cb);
enum { PILD_QUITAR, PILD_ANADIDA, PILD_ANADIR };
int32_t pildora_accion(lv_obj_t *fila, int tipo, lv_event_cb_t cb, void *dato);   /* devuelve su ancho */
const lv_font_t *letra_simbolos(void);

/* kap_mas.c */
void mas_preparar(lv_obj_t *pestana_mas, void (*al_salir)(lv_event_t *));
