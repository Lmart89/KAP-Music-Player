/* Boceto de KAP nativo con LVGL: la pantalla «Sonando» (Playing), copiada del
   diseño B de la app de KOReader (tarjetas suaves, Inter, píldora negra de pausa,
   chips, pestañas abajo). Habla con kapd por su socket si corre (PW4); si no (PW3),
   usa datos de mentira.

   Medidas: las de la captura de KAP en el PW4 (1072x1448), escaladas con U()
   al ancho real de la pantalla.

   Toques: pausa/reanuda, anterior/siguiente, −15/+15, tocar la barra = saltar,
   Volumen abre un deslizador, Repetir cambia (no/todas/una), Aleatorio, pestañas
   Canciones (kap_canciones.c), Radio = aviso, mantener Más 1,5 s = salir. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "lvgl.h"
#include "kap_boceto.h"
#include "kap_comun.h"

int ancho;

/* ------------------------------------------------------------------ */
/* Letras: Inter, cargada una vez por archivo y creada en cada tamaño  */
/* ------------------------------------------------------------------ */

void *leer_archivo(const char *ruta, size_t *n) {
    FILE *f = fopen(ruta, "rb");
    if (!f) { perror(ruta); return NULL; }
    fseek(f, 0, SEEK_END);
    long t = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *d = malloc((size_t)t);
    if (d && fread(d, 1, (size_t)t, f) != (size_t)t) { free(d); d = NULL; }
    fclose(f);
    *n = (size_t)t;
    return d; /* vive mientras vivan las letras: no se libera */
}

typedef struct { void *datos; size_t n; } Ttf;
static Ttf inter_r, inter_s, inter_b;

static const lv_font_t *letra(Ttf *t, int px_1072) {
    if (!t->datos) return LV_FONT_DEFAULT;
    lv_font_t *f = lv_tiny_ttf_create_data(t->datos, t->n, U(px_1072));
    return f ? f : LV_FONT_DEFAULT;
}

/* (se recuerdan: las pantallas que se abren y cierran no crean letras nuevas cada vez) */
const lv_font_t *letra_inter(int peso, int px) {
    static struct { int peso, px; const lv_font_t *f; } hechas[48];
    static int n;
    for (int i = 0; i < n; i++)
        if (hechas[i].peso == peso && hechas[i].px == px) return hechas[i].f;
    const lv_font_t *f = letra(peso == 2 ? &inter_b : peso == 1 ? &inter_s : &inter_r, px);
    if (n < 48) { hechas[n].peso = peso; hechas[n].px = px; hechas[n].f = f; n++; }
    return f;
}

static const lv_font_t *f_titulo, *f_sub, *f_tiempo_b, *f_tiempo_r, *f_salto, *f_pest_b, *f_pest_r,
    *f_estado;
const lv_font_t *f_chip, *f_can_titulo, *f_can_sub, *f_fila, *f_fila_s, *f_dato, *f_pag, *f_mini_t,
    *f_mini_s, *f_atras, *f_r_nombre, *f_r_estado, *f_r_fila, *f_r_fila_s, *f_r_cab;

/* ------------------------------------------------------------------ */
/* Iconos dibujados (sin imágenes): cada uno en su caja, medidas 1072  */
/* ------------------------------------------------------------------ */


typedef struct { lv_layer_t *capa; int32_t x0, y0; lv_color_t color; } Lienzo;

/* zoom: % del tamaño de diseño (un icono en grande, p. ej. la radio de Sonando) */
static int zoom = 100;
#define UZ(v) U((v) * zoom / 100)

static void d_rect(Lienzo *l, int x1, int y1, int x2, int y2, int radio) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = l->color;
    d.radius = UZ(radio);
    lv_area_t a = {l->x0 + UZ(x1), l->y0 + UZ(y1), l->x0 + UZ(x2) - 1, l->y0 + UZ(y2) - 1};
    lv_draw_rect(l->capa, &d, &a);
}

static void d_marco(Lienzo *l, int x1, int y1, int x2, int y2, int radio, int grosor) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP;
    d.border_color = l->color;
    d.border_width = UZ(grosor) > 0 ? UZ(grosor) : 1;
    d.radius = UZ(radio);
    lv_area_t a = {l->x0 + UZ(x1), l->y0 + UZ(y1), l->x0 + UZ(x2) - 1, l->y0 + UZ(y2) - 1};
    lv_draw_rect(l->capa, &d, &a);
}

static void d_tri(Lienzo *l, int ax, int ay, int bx, int by, int cx, int cy) {
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.color = l->color;
    d.p[0].x = l->x0 + UZ(ax); d.p[0].y = l->y0 + UZ(ay);
    d.p[1].x = l->x0 + UZ(bx); d.p[1].y = l->y0 + UZ(by);
    d.p[2].x = l->x0 + UZ(cx); d.p[2].y = l->y0 + UZ(cy);
    lv_draw_triangle(l->capa, &d);
}

/* Barra gruesa de (ax,ay) a (bx,by), cortada en vertical: la viga de la nota.
   Dos triángulos dejaban una raya clara en la diagonal donde se juntan. */
static void d_viga(Lienzo *l, int ax, int ay, int bx, int by, int alto) {
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = l->color;
    d.width = UZ(alto);
    d.p1.x = l->x0 + UZ(ax); d.p1.y = l->y0 + UZ(ay);
    d.p2.x = l->x0 + UZ(bx); d.p2.y = l->y0 + UZ(by);
    lv_draw_line(l->capa, &d);
}

static void d_arco(Lienzo *l, int cx, int cy, int r, int grosor, int ini, int fin) {
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = l->color;
    d.width = UZ(grosor);
    d.center.x = l->x0 + UZ(cx);
    d.center.y = l->y0 + UZ(cy);
    d.radius = (uint16_t)UZ(r);
    d.start_angle = ini;
    d.end_angle = fin;
    d.rounded = 1;
    lv_draw_arc(l->capa, &d);
}

static void dibujar_icono(lv_event_t *e) {
    lv_obj_t *o = lv_event_get_target_obj(e);
    Icono ic = (Icono)(intptr_t)lv_event_get_user_data(e);
    lv_area_t c;
    lv_obj_get_coords(o, &c);
    Lienzo l = {lv_event_get_layer(e), c.x1, c.y1, lv_obj_get_style_text_color(o, LV_PART_MAIN)};
    switch (ic) {
    case IC_NOTA: /* caja 462: la nota doble de la carátula vacía; en otra caja, a escala */
        zoom = lv_area_get_width(&c) * 100 / U(462);
        if (zoom < 1) zoom = 1;
        d_viga(&l, 185, 177, 321, 148, 46);
        d_rect(&l, 185, 160, 204, 312, 0);
        d_rect(&l, 302, 124, 321, 286, 0);
        d_rect(&l, 122, 278, 205, 340, 40);
        d_rect(&l, 240, 252, 323, 314, 40);
        break;
    case IC_RADIO_XL: /* caja 220: la misma radio, en Sonando */
        zoom = 250;
        /* fall through */
    case IC_RADIO_G: /* caja 88: la radio de la tarjeta de Radio */
        d_marco(&l, 6, 28, 82, 80, 14, 7);
        d_viga(&l, 24, 29, 62, 12, 6);
        d_rect(&l, 18, 42, 42, 48, 3);
        d_rect(&l, 18, 51, 42, 57, 3);
        d_rect(&l, 18, 60, 42, 66, 3);
        d_rect(&l, 52, 44, 72, 64, 10);
        break;
    case IC_ANT: /* caja 44 */
        d_rect(&l, 0, 2, 8, 42, 1);
        d_tri(&l, 42, 2, 42, 42, 9, 22);
        break;
    case IC_SIG:
        d_rect(&l, 36, 2, 44, 42, 1);
        d_tri(&l, 2, 2, 2, 42, 35, 22);
        break;
    case IC_PAUSA: /* caja 40 */
        d_rect(&l, 4, 1, 15, 40, 2);
        d_rect(&l, 25, 1, 36, 40, 2);
        break;
    case IC_PLAY:
        d_tri(&l, 6, 0, 6, 40, 38, 20);
        break;
    case IC_P_SONANDO: /* caja 40: círculo con triángulo */
        d_rect(&l, 1, 1, 39, 39, 20);
        l.color = BLANCO;
        d_tri(&l, 15, 11, 15, 29, 29, 20);
        break;
    case IC_P_CANCIONES:
        d_rect(&l, 2, 7, 38, 11, 2);
        d_rect(&l, 2, 18, 38, 22, 2);
        d_rect(&l, 2, 29, 26, 33, 2);
        break;
    case IC_P_RADIO:
        d_marco(&l, 1, 10, 39, 36, 5, 4);
        d_rect(&l, 22, 18, 32, 28, 5);
        d_tri(&l, 8, 10, 30, 1, 31, 4);
        break;
    case IC_P_MAS:
        d_rect(&l, 1, 16, 9, 24, 4);
        d_rect(&l, 16, 16, 24, 24, 4);
        d_rect(&l, 31, 16, 39, 24, 4);
        break;
    case IC_ESTADO: /* caja 89x43: píldora negra con nota y ▶ */
        d_rect(&l, 0, 0, 89, 43, 14);
        l.color = BLANCO;
        d_tri(&l, 25, 12, 40, 9, 40, 14);
        d_rect(&l, 25, 13, 28, 30, 0);
        d_rect(&l, 37, 10, 40, 27, 0);
        d_rect(&l, 18, 26, 29, 33, 4);
        d_rect(&l, 30, 23, 41, 30, 4);
        d_tri(&l, 50, 10, 50, 33, 69, 21);
        break;
    case IC_WIFI: /* caja 34x26 */
        d_arco(&l, 17, 26, 22, 4, 225, 315);
        d_arco(&l, 17, 26, 13, 4, 225, 315);
        d_rect(&l, 14, 20, 20, 26, 3);
        break;
    case IC_CARPETA: /* caja 36 */
        d_rect(&l, 2, 6, 16, 12, 2);
        d_rect(&l, 2, 10, 34, 32, 3);
        break;
    case IC_LISTA: /* caja 36 */
        d_rect(&l, 2, 7, 26, 11, 2);
        d_rect(&l, 2, 16, 26, 20, 2);
        d_rect(&l, 2, 25, 16, 29, 2);
        d_tri(&l, 22, 21, 22, 35, 34, 28);
        break;
    case IC_NOTITA: /* caja 36: corchea */
        d_rect(&l, 18, 3, 23, 27, 0);
        d_tri(&l, 23, 3, 33, 10, 23, 13);
        d_rect(&l, 7, 22, 23, 34, 6);
        break;
    case IC_PAUSA_P: /* caja 28 */
        d_rect(&l, 4, 2, 11, 26, 1);
        d_rect(&l, 17, 2, 24, 26, 1);
        break;
    case IC_PLAY_P:
        d_tri(&l, 6, 2, 6, 26, 26, 14);
        break;
    case IC_SIG_P: /* caja 28 */
        d_rect(&l, 22, 3, 27, 25, 1);
        d_tri(&l, 2, 3, 2, 25, 21, 14);
        break;
    case IC_BATERIA: /* caja 14x24 */
        d_rect(&l, 4, 0, 10, 3, 1);
        d_marco(&l, 0, 2, 14, 24, 2, 3);
        d_rect(&l, 3, 10, 11, 21, 1);
        break;
    }
    zoom = 100;
}

void icono_cambiar(lv_obj_t *o, Icono ic) {
    lv_obj_remove_event_cb(o, dibujar_icono);
    lv_obj_add_event_cb(o, dibujar_icono, LV_EVENT_DRAW_MAIN, (void *)(intptr_t)ic);
    lv_obj_invalidate(o);
}

lv_obj_t *icono(lv_obj_t *padre, Icono ic, int w, int h, lv_color_t color) {
    lv_obj_t *o = lv_obj_create(padre);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, U(w), U(h));
    lv_obj_set_style_text_color(o, color, 0);
    lv_obj_set_clickable(o, false);
    lv_obj_add_event_cb(o, dibujar_icono, LV_EVENT_DRAW_MAIN, (void *)(intptr_t)ic);
    return o;
}

/* ------------------------------------------------------------------ */
/* Estado: el de kapd si corre; si no (PW3), uno de mentira            */
/* ------------------------------------------------------------------ */

Estado st;
int con_kapd = 0;            /* 1 = la última orden a kapd salió bien */
static char error_visto[256];

static lv_obj_t *e_titulo, *e_sub, *e_barra, *e_ini, *e_fin, *e_pausa_ic, *e_hora, *e_bat,
    *e_chip_vol, *e_chip_rep, *e_chip_ale, *e_aviso;
static Icono icono_pausa = IC_PAUSA;
static lv_obj_t *pan[3], *pest[4];
static int pest_actual = 0;

/* ---- datos de mentira (sin kapd) ---- */
static const struct { const char *titulo; int dur; } canciones[] = {
    {"Amazing Grace", 254}, {"Be Thou My Vision", 198}, {"It Is Well", 301},
    {"Remembering The Light", 266}, {"How Great Thou Art", 279}, {"Come Thou Fount", 215},
};
#define N_CANC (int)(sizeof canciones / sizeof canciones[0])
static int m_actual = 3;

static void mentira_cancion(int i, double desde) {
    m_actual = (i + N_CANC) % N_CANC;
    snprintf(st.path, sizeof st.path, "/mnt/us/music/%s.mp3", canciones[m_actual].titulo);
    st.dur = canciones[m_actual].dur;
    st.pos = desde;
    st.index = m_actual + 1;
}

static void mentira_iniciar(void) {
    strcpy(st.state, "playing");
    st.count = N_CANC;
    st.vol = 90;
    st.repetir = 1;
    st.aleatorio = 1;
    st.bt = 1;
    strcpy(st.source, "all");
    mentira_cancion(3, 227);
}

/* ---- kapd: una orden por conexión, como kapd -c ---- */
#define SOCK_KAPD "/var/tmp/kapd.sock"

int kapd_orden(const char *orden, char *resp, size_t n) {
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) return -1;
    struct sockaddr_un a = {0};
    a.sun_family = AF_UNIX;
    strcpy(a.sun_path, SOCK_KAPD);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { close(s); return -1; }
    char l[1100];
    int k = snprintf(l, sizeof l, "%s\n", orden);
    if (write(s, l, (size_t)k) != k) { close(s); return -1; }
    size_t m = 0;
    struct pollfd p = {s, POLLIN, 0};
    while (m + 1 < n && poll(&p, 1, 1500) > 0) {
        ssize_t r = read(s, resp + m, n - 1 - m);
        if (r <= 0) break;
        m += (size_t)r;
    }
    resp[m] = 0;
    close(s);
    return 0;
}

static void copiar_campo(char *dst, size_t n, const char *v) {
    snprintf(dst, n, "%s", v);
}

/* Pide «status» y lo deja en st. 0 = kapd contestó. */
static int leer_estado(void) {
    static char r[16384];
    if (kapd_orden("status", r, sizeof r)) return -1;
    Estado e = {0};
    e.index = 0;
    for (char *l = strtok(r, "\n"); l; l = strtok(NULL, "\n")) {
        char *v = strchr(l, ' ');
        if (v) *v++ = 0; else v = "";
        if (!strcmp(l, "state")) copiar_campo(e.state, sizeof e.state, v);
        else if (!strcmp(l, "mode")) e.radio = !strcmp(v, "radio");
        else if (!strcmp(l, "pos")) e.pos = atof(v);
        else if (!strcmp(l, "dur")) e.dur = atof(v);
        else if (!strcmp(l, "vol")) e.vol = atoi(v);
        else if (!strcmp(l, "repeat")) e.repetir = !strcmp(v, "all") ? 1 : !strcmp(v, "one") ? 2 : 0;
        else if (!strcmp(l, "shuffle")) e.aleatorio = atoi(v);
        else if (!strcmp(l, "bt")) e.bt = atoi(v);
        else if (!strcmp(l, "path")) copiar_campo(e.path, sizeof e.path, v);
        else if (!strcmp(l, "index")) e.index = atoi(v);
        else if (!strcmp(l, "count")) e.count = atoi(v);
        else if (!strcmp(l, "station_name")) copiar_campo(e.station, sizeof e.station, v);
        else if (!strcmp(l, "station")) e.station_n = atoi(v);
        else if (!strcmp(l, "sleep")) e.sleep = atoi(v);
        else if (!strcmp(l, "last_station")) copiar_campo(e.last_station, sizeof e.last_station, v);
        else if (!strcmp(l, "error")) copiar_campo(e.error, sizeof e.error, v);
        else if (!strcmp(l, "source")) copiar_campo(e.source, sizeof e.source, v);
        else if (!strcmp(l, "source_arg")) copiar_campo(e.source_arg, sizeof e.source_arg, v);
        else if (!strcmp(l, "folder")) copiar_campo(e.folder, sizeof e.folder, v);
    }
    if (!*e.state) return -1;
    st = e;
    return 0;
}

/* Manda una orden y vuelve a leer el estado (o la hace en los datos de mentira) */
static void pintar_todo(void);
void avisar_largo(const char *txt);

void mandar(const char *orden) {
    if (con_kapd) {
        char r[256];
        if (kapd_orden(orden, r, sizeof r) == 0) leer_estado();
        pintar_todo();
        return;
    }
    /* sin kapd: lo mismo sobre los datos de mentira */
    if (!strcmp(orden, "toggle")) strcpy(st.state, strcmp(st.state, "playing") ? "playing" : "paused");
    else if (!strcmp(orden, "next")) mentira_cancion(m_actual + 1, 0);
    else if (!strcmp(orden, "prev")) { if (st.pos > 3) st.pos = 0; else mentira_cancion(m_actual - 1, 0); }
    else if (!strncmp(orden, "move ", 5)) {
        st.pos += atof(orden + 5);
        if (st.pos < 0) st.pos = 0;
        if (st.pos > st.dur - 1) st.pos = st.dur - 1;
    } else if (!strncmp(orden, "seek ", 5)) st.pos = atof(orden + 5);
    else if (!strncmp(orden, "vol ", 4)) st.vol = atoi(orden + 4);
    else if (!strncmp(orden, "repeat ", 7)) st.repetir = !strcmp(orden + 7, "all") ? 1 : !strcmp(orden + 7, "one") ? 2 : 0;
    else if (!strncmp(orden, "shuffle ", 8)) st.aleatorio = atoi(orden + 8);
    pintar_todo();
}

/* ------------------------------------------------------------------ */
/* Pintar (solo lo que cambió: en tinta cada repintado cuesta)          */
/* ------------------------------------------------------------------ */

void poner_texto(lv_obj_t *l, const char *t) {
    t = tr(t);
    if (strcmp(lv_label_get_text(l), t)) lv_label_set_text(l, t);
}

void tiempo_txt(char *b, size_t n, double s) {
    int x = (int)s;
    snprintf(b, n, "%d:%02d", x / 60, x % 60);
}

/* «01 Joy to the World.mp3» → «Joy to the World», como titleOf de la app */
void titulo_de(const char *ruta, char *b, size_t n) {
    const char *nom = strrchr(ruta, '/');
    nom = nom ? nom + 1 : ruta;
    snprintf(b, n, "%s", nom);
    char *punto = strrchr(b, '.');
    if (punto && punto != b) *punto = 0;
    char *p = b;
    while (*p >= '0' && *p <= '9') p++;
    if (p != b) {
        char *q = p;
        while (*q == ' ') q++;
        if (*q == '-' || *q == '.' || *q == '_') q++;
        if (*q == ' ' && q[1]) {
            while (*q == ' ') q++;
            memmove(b, q, strlen(q) + 1);
        }
    }
}

static void nombre_fuente(char *b, size_t n) {
    b[0] = 0;
    if (!strcmp(st.source, "list")) {
        const char *nom = strrchr(st.source_arg, '/');
        snprintf(b, n, "%s", nom ? nom + 1 : st.source_arg);
        char *punto = strrchr(b, '.');
        if (punto) *punto = 0;
    } else if (!strcmp(st.source, "folder")) {
        if (!strcmp(st.source_arg, st.folder)) snprintf(b, n, "%s", tr("Songs not in a folder"));
        else {
            char t[1024];
            snprintf(t, sizeof t, "%s", st.source_arg);
            size_t k = strlen(t);
            while (k > 1 && t[k - 1] == '/') t[--k] = 0;
            const char *nom = strrchr(t, '/');
            snprintf(b, n, "%s", nom ? nom + 1 : t);
        }
    }
}

static void chip_estilo(lv_obj_t *chip, int lleno) {
    lv_color_t fondo = lleno ? NEGRO : BLANCO;
    if (!lv_color_eq(lv_obj_get_style_bg_color(chip, 0), fondo)) {
        lv_obj_set_style_bg_color(chip, fondo, 0);
        lv_obj_set_style_border_color(chip, lleno ? NEGRO : GRIS_BORDE, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(chip, 0), lleno ? BLANCO : NEGRO, 0);
    }
}

int sonando_ahora(void) {
    return !strcmp(st.state, "playing") || (st.radio && !strcmp(st.state, "connecting"));
}

static lv_obj_t *e_nota, *e_portada, *e_radio;

/* La portada de lo que suena (solo cuando cambia la canción o el ajuste) */
static void pintar_portada(void) {
    static char ruta[1024] = "\x01";
    static int activas = -1;
    static int radio = -1;
    static char emisora[160] = "\x01";
    int a = portadas_activas() && !st.radio;
    if (a == activas && radio == st.radio && !strcmp(ruta, st.path) && !strcmp(emisora, st.station)) return;
    activas = a;
    radio = st.radio;
    snprintf(ruta, sizeof ruta, "%s", st.path);
    snprintf(emisora, sizeof emisora, "%s", st.station);
    /* la radio: el logo de la emisora si hay uno en logos/, si no su icono (como la app) */
    const lv_image_dsc_t *img = st.radio ? portada_emisora(st.station, U(462))
                                         : a ? portada_cancion(st.path, U(462)) : NULL;
    if (img) lv_image_set_src(e_portada, img);
    lv_obj_set_hidden(e_portada, !img);
    lv_obj_set_hidden(e_nota, img != NULL || st.radio);
    lv_obj_set_hidden(e_radio, !st.radio || img != NULL);
}

void refrescar_pestana(void) { ir_pestana(pest_actual); }

static void pintar_todo(void) {
    pintar_portada();
    char t[1100], s[1400], f[1100];
    int sonando = sonando_ahora();
    if (st.radio) {
        poner_texto(e_titulo, *st.station ? st.station : "Internet radio");
        /* como la app: tocar aquí lleva a las emisoras; conectar o fallar sí se dice */
        if (!strcmp(st.state, "connecting") || !strcmp(st.state, "error"))
            snprintf(s, sizeof s, tr("Internet radio · %s"),
                     !strcmp(st.state, "connecting") ? tr("Connecting…") : tr("Could not connect"));
        else snprintf(s, sizeof s, "%s", tr("Internet radio · tap here to see the stations"));
    } else if (*st.path) {
        titulo_de(st.path, t, sizeof t);
        poner_texto(e_titulo, t);
        snprintf(s, sizeof s, tr("%s · song %d of %d"), sonando ? tr("Playing") : tr("Paused"), st.index, st.count);
        nombre_fuente(f, sizeof f);
        if (*f) snprintf(s + strlen(s), sizeof s - strlen(s), " · %s", f);
    } else {
        poner_texto(e_titulo, "Choose a song");
        snprintf(s, sizeof s, tr("%d songs · use the Songs tab"), st.count);
    }
    poner_texto(e_sub, s);

    /* progreso */
    int dur = st.dur > 0 ? (int)st.dur : 0;
    int pos = (int)st.pos;
    if (dur && pos > dur) pos = dur;
    lv_bar_set_range(e_barra, 0, dur > 0 ? dur : 1);
    lv_bar_set_value(e_barra, dur > 0 ? pos : 0, LV_ANIM_OFF);
    tiempo_txt(t, sizeof t, pos);
    poner_texto(e_ini, t);
    if (st.radio) poner_texto(e_fin, !strcmp(st.state, "playing") ? "LIVE" : "--:--");
    else if (dur) { tiempo_txt(t, sizeof t, dur); poner_texto(e_fin, t); }
    else poner_texto(e_fin, "--:--");
    lv_obj_align(e_fin, LV_ALIGN_TOP_RIGHT, -U(64), U(802));

    /* pausa / play */
    Icono ic = sonando ? IC_PAUSA : IC_PLAY;
    if (ic != icono_pausa) {
        icono_pausa = ic;
        icono_cambiar(e_pausa_ic, ic);
    }

    /* chips */
    static const char *rep[] = {"Repeat: off", "Repeat: all", "Repeat: one"};
    snprintf(t, sizeof t, tr("Volume %d %%"), st.vol);
    poner_texto(lv_obj_get_child(e_chip_vol, 0), t);
    poner_texto(lv_obj_get_child(e_chip_rep, 0), rep[st.repetir]);
    poner_texto(lv_obj_get_child(e_chip_ale, 0), st.aleatorio ? "Shuffle: on" : "Shuffle: off");
    chip_estilo(e_chip_vol, 0);
    chip_estilo(e_chip_rep, st.repetir != 0);
    chip_estilo(e_chip_ale, st.aleatorio);

    /* un aviso nuevo de kapd (p. ej. sin auriculares Bluetooth) */
    if (strcmp(st.error, error_visto)) {
        snprintf(error_visto, sizeof error_visto, "%s", st.error);
        if (*st.error) avisar_largo(st.error);
    }
}

static void al_segundo(lv_timer_t *tm) {
    (void)tm;
    if (con_kapd) {
        if (leer_estado()) { con_kapd = 0; mentira_iniciar(); }
    } else if (!strcmp(st.state, "playing")) {
        st.pos += 1;
        if (st.pos >= st.dur) {
            if (st.repetir == 2) st.pos = 0;
            else mentira_cancion(m_actual + 1, 0);
        }
    }
    pintar_todo();
    if (pest_actual == 1) can_tick();
    if (pest_actual == 2) rad_tick();
    wifi_tick();
}

static void pintar_estado(lv_timer_t *tm) {
    (void)tm;
    time_t s = time(NULL);
    struct tm t;
    localtime_r(&s, &t);
    char b[16];
    snprintf(b, sizeof b, "%d:%02d", t.tm_hour, t.tm_min);
    poner_texto(e_hora, b);
    int bat = -1;
    FILE *p = popen("lipc-get-prop com.lab126.powerd battLevel 2>/dev/null", "r");
    if (p) {
        if (fscanf(p, "%d", &bat) != 1) bat = -1;
        pclose(p);
    }
    if (bat >= 0) snprintf(b, sizeof b, "%d%%", bat);
    else snprintf(b, sizeof b, "--");
    poner_texto(e_bat, b);
}

static void quitar_aviso(lv_timer_t *t) {
    (void)t;
    lv_obj_set_hidden(e_aviso, true);
}

static void avisar_ms(const char *txt, int ms) {
    lv_label_set_text(lv_obj_get_child(e_aviso, 0), tr(txt));
    lv_obj_set_hidden(e_aviso, false);
    lv_timer_t *t = lv_timer_create(quitar_aviso, (uint32_t)ms, NULL);
    lv_timer_set_repeat_count(t, 1);
}

void avisar(const char *txt) { avisar_ms(txt, 2000); }
void avisar_largo(const char *txt) { avisar_ms(txt, 4000); }

/* ------------------------------------------------------------------ */
/* Toques                                                              */
/* ------------------------------------------------------------------ */

static void (*salir_cb)(lv_event_t *);

static void al_pausa(lv_event_t *e) { (void)e; mandar("toggle"); }
static void al_cabecera(lv_event_t *e) { (void)e; if (st.radio) ir_pestana(2); }
static void al_ant(lv_event_t *e) { (void)e; mandar("prev"); }
static void al_sig(lv_event_t *e) { (void)e; mandar("next"); }
static void al_menos(lv_event_t *e) { (void)e; mandar("move -15"); }
static void al_mas(lv_event_t *e) { (void)e; mandar("move 15"); }

static void al_barra(lv_event_t *e) {
    lv_indev_t *in = lv_indev_active();
    if (!in || st.radio || st.dur <= 0) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    lv_area_t c;
    lv_obj_get_coords(lv_event_get_target_obj(e), &c);
    int w = lv_area_get_width(&c);
    int x = p.x - c.x1;
    if (x < 0) x = 0;
    if (x > w) x = w;
    char o[32];
    snprintf(o, sizeof o, "seek %d", (int)(st.dur * x / (w ? w : 1)));
    mandar(o);
}

/* Volumen: una tarjeta con un deslizador sobre los chips; tocar fuera la cierra */
static lv_obj_t *v_fondo, *v_etq;

static void v_cerrar(lv_event_t *e) {
    (void)e;
    if (v_fondo) { lv_obj_delete(v_fondo); v_fondo = NULL; }
}

static void v_moviendo(lv_event_t *e) {
    char b[32];
    snprintf(b, sizeof b, tr("Volume %d %%"), (int)lv_slider_get_value(lv_event_get_target_obj(e)));
    poner_texto(v_etq, b);
}

static void v_soltado(lv_event_t *e) {
    char o[16];
    snprintf(o, sizeof o, "vol %d", (int)lv_slider_get_value(lv_event_get_target_obj(e)));
    mandar(o);
}


void abrir_volumen(lv_event_t *e) {
    (void)e;
    if (v_fondo) return;
    v_fondo = caja(lv_layer_top(), 0, 0, 1072, 1448);
    lv_obj_set_clickable(v_fondo, true);
    lv_obj_add_event_cb(v_fondo, v_cerrar, LV_EVENT_CLICKED, NULL);
    lv_obj_t *t = caja(v_fondo, 96, 1000, 880, 250);
    lv_obj_set_clickable(t, true); /* que tocar la tarjeta no la cierre */
    lv_obj_set_style_radius(t, U(36), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(t, BLANCO, 0);
    lv_obj_set_style_border_width(t, U(3), 0);
    lv_obj_set_style_border_color(t, NEGRO, 0);
    char b[32];
    snprintf(b, sizeof b, tr("Volume %d %%"), st.vol);
    v_etq = texto(t, f_chip, NEGRO, b);
    lv_obj_align(v_etq, LV_ALIGN_TOP_MID, 0, U(36));
    lv_obj_t *d = lv_slider_create(t);
    lv_obj_remove_style_all(d);
    lv_obj_set_size(d, U(720), U(16));
    lv_obj_align(d, LV_ALIGN_TOP_MID, 0, U(140));
    lv_obj_set_ext_click_area(d, U(40));
    lv_slider_set_range(d, 0, 100);
    lv_slider_set_value(d, st.vol, LV_ANIM_OFF);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(d, GRIS_PISTA, LV_PART_MAIN);
    lv_obj_set_style_radius(d, U(8), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(d, NEGRO, LV_PART_INDICATOR);
    lv_obj_set_style_radius(d, U(8), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_bg_color(d, NEGRO, LV_PART_KNOB);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(d, U(16), LV_PART_KNOB);
    lv_obj_add_event_cb(d, v_moviendo, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(d, v_soltado, LV_EVENT_RELEASED, NULL);
}

static void al_repetir(lv_event_t *e) {
    (void)e;
    static const char *sig[] = {"repeat all", "repeat one", "repeat off"}; /* off→all→one→off */
    mandar(sig[st.repetir]);
}

static void al_aleatorio(lv_event_t *e) { (void)e; mandar(st.aleatorio ? "shuffle 0" : "shuffle 1"); }

/* ------------------------------------------------------------------ */
/* Construcción                                                        */
/* ------------------------------------------------------------------ */

lv_obj_t *caja(lv_obj_t *padre, int x, int y, int w, int h) {
    lv_obj_t *o = lv_obj_create(padre);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, U(x), U(y));
    lv_obj_set_size(o, U(w), U(h));
    lv_obj_set_scrollable(o, false);
    return o;
}

lv_obj_t *texto(lv_obj_t *padre, const lv_font_t *f, lv_color_t color, const char *t) {
    lv_obj_t *l = lv_label_create(padre);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, tr(t));
    return l;
}

/* Botón: caja tocable; al pulsarla se invierte (en tinta se nota al instante) */
lv_obj_t *boton(lv_obj_t *padre, int x, int y, int w, int h, int radio, lv_color_t fondo,
                lv_event_cb_t cb, void *dato) {
    lv_obj_t *b = caja(padre, x, y, w, h);
    lv_obj_set_clickable(b, true);
    lv_obj_set_style_radius(b, radio < 0 ? LV_RADIUS_CIRCLE : U(radio), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, fondo, 0);
    lv_obj_set_style_bg_color(b, GRIS_PISTA, LV_STATE_PRESSED);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, dato);
    return b;
}

static lv_obj_t *chip(lv_obj_t *padre, int x, int w, lv_event_cb_t cb) {
    lv_obj_t *c = boton(padre, x, 1056, w, 88, -1, BLANCO, cb, NULL);
    lv_obj_set_style_border_width(c, U(3), 0);
    lv_obj_set_style_border_color(c, GRIS_BORDE, 0); /* chip_estilo solo lo cambia si cambia el fondo */
    lv_obj_t *l = texto(c, f_chip, NEGRO, "");
    lv_obj_center(l);
    return c;
}

static lv_obj_t *pestana(lv_obj_t *padre, int cx, Icono ic, const char *nombre, int activa,
                         lv_event_cb_t cb, void *dato) {
    lv_obj_t *b = boton(padre, cx - 134, 1304, 268, 144, 0, BLANCO, cb, dato);
    lv_obj_t *i = icono(b, ic, 40, 40, activa ? NEGRO : GRIS_ICONO);
    lv_obj_align(i, LV_ALIGN_TOP_MID, 0, U(29));
    lv_obj_t *l = texto(b, activa ? f_pest_b : f_pest_r, activa ? NEGRO : GRIS_TEXTO, nombre);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, U(84));
    return b;
}

/* Cambia de pestaña: muestra su panel y marca la pestaña (icono y nombre en negro) */
void ir_pestana(int n) {
    if (n < 0 || n > 2) return;
    for (int i = 0; i < 3; i++) {
        lv_obj_set_hidden(pan[i], i != n);
        lv_obj_t *ic = lv_obj_get_child(pest[i], 0), *l = lv_obj_get_child(pest[i], 1);
        lv_obj_set_style_text_color(ic, i == n ? NEGRO : GRIS_ICONO, 0);
        lv_obj_invalidate(ic);
        lv_obj_set_style_text_font(l, i == n ? f_pest_b : f_pest_r, 0);
        lv_obj_set_style_text_color(l, i == n ? NEGRO : GRIS_TEXTO, 0);
    }
    pest_actual = n;
    if (n == 1) can_mostrar();
    if (n == 2) rad_mostrar();
}

static void al_ir(lv_event_t *e) { ir_pestana((int)(intptr_t)lv_event_get_user_data(e)); }

/* ------------------------------------------------------------------ */
/* Pantalla de reposo: con la tapa cerrada la tinta la conserva         */
/* ------------------------------------------------------------------ */

void kp_limpiar(void);
static lv_obj_t *reposo;

static void repintar_todo(lv_timer_t *t) {
    (void)t;
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    kp_limpiar();
}

void kapb_dormir(int si) {
    if (si) {
        if (reposo) return;
        reposo = caja(lv_layer_sys(), 0, 0, 1072, 1448);
        lv_obj_set_style_bg_opa(reposo, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(reposo, BLANCO, 0);
        lv_obj_t *logo = caja(reposo, (1072 - 220) / 2, 380, 220, 220);
        lv_obj_set_style_radius(logo, U(52), 0);
        lv_obj_set_style_bg_opa(logo, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(logo, NEGRO, 0);
        lv_obj_center(icono(logo, IC_NOTA, 220, 220, BLANCO));
        lv_obj_t *l = texto(reposo, f_can_titulo, NEGRO, "KAP");
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, U(640));
        /* lo que suena: la emisora o el nombre del archivo */
        char nom[256] = "";
        if (st.radio && *st.station) snprintf(nom, sizeof nom, "%s", st.station);
        else if (*st.path) {
            const char *b = strrchr(st.path, '/');
            snprintf(nom, sizeof nom, "%s", b ? b + 1 : st.path);
            char *pto = strrchr(nom, '.');
            if (pto) *pto = 0;
        }
        if (*nom) {
            l = texto(reposo, f_fila_s, NEGRO, "");
            lv_label_set_text(l, nom);
            lv_obj_set_width(l, U(900));
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_height(l, lv_font_get_line_height(f_fila_s) * 2);
            lv_obj_align(l, LV_ALIGN_TOP_MID, 0, U(740));
        }
        l = texto(reposo, f_sub, GRIS_TEXTO, sonando_ahora() ? "The music keeps playing." : "Paused.");
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, U(860));
        l = texto(reposo, f_dato, GRIS_TEXTO, "Open the cover or press the power button to continue.");
        lv_obj_set_width(l, U(900));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, U(1250));
        kp_limpiar();
    } else {
        if (!reposo) return;
        lv_obj_delete(reposo);
        reposo = NULL;
        repintar_todo(NULL);
        /* otra vez al rato, por si algo del Kindle pintó encima al despertar */
        lv_timer_t *t = lv_timer_create(repintar_todo, 1500, NULL);
        lv_timer_set_repeat_count(t, 1);
    }
}

void kapb_crear(void (*al_salir)(lv_event_t *)) {
    salir_cb = al_salir;
    ancho = lv_display_get_horizontal_resolution(lv_display_get_default());
    inter_r.datos = leer_archivo("Inter-Regular.ttf", &inter_r.n);
    inter_s.datos = leer_archivo("Inter-SemiBold.ttf", &inter_s.n);
    inter_b.datos = leer_archivo("Inter-Bold.ttf", &inter_b.n);
    f_titulo = letra(&inter_b, 46);
    f_sub = letra(&inter_r, 30);
    f_tiempo_b = letra(&inter_s, 28);
    f_tiempo_r = letra(&inter_r, 28);
    f_salto = letra(&inter_s, 26);
    f_chip = letra(&inter_s, 27);
    f_pest_b = letra(&inter_b, 25);
    f_pest_r = letra(&inter_r, 25);
    f_estado = letra(&inter_s, 27);
    f_can_titulo = letra(&inter_b, 60);
    f_can_sub = letra(&inter_r, 26);
    f_fila = letra(&inter_r, 32);
    f_fila_s = letra(&inter_s, 32);
    f_dato = letra(&inter_r, 26);
    f_pag = letra(&inter_s, 24);
    f_mini_t = letra(&inter_s, 28);
    f_mini_s = letra(&inter_r, 24);
    f_atras = letra(&inter_s, 28);
    f_r_nombre = letra(&inter_b, 42);
    f_r_estado = letra(&inter_b, 22);
    f_r_fila = letra(&inter_r, 30);
    f_r_fila_s = letra(&inter_s, 30);
    f_r_cab = letra(&inter_b, 24);

    lv_obj_t *scr = lv_screen_active();
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scr, BLANCO, 0);
    lv_obj_set_scrollable(scr, false);

    /* barra de estado: píldora de KAP, hora, Wi-Fi, batería */
    lv_obj_t *p = icono(scr, IC_ESTADO, 89, 43, NEGRO);
    lv_obj_set_pos(p, U(678), U(22));
    e_hora = texto(scr, f_estado, NEGRO, "");
    lv_obj_set_pos(e_hora, U(790), U(28));
    lv_obj_t *w = icono(scr, IC_WIFI, 34, 26, NEGRO);
    lv_obj_set_pos(w, U(880), U(30));
    lv_obj_t *bi = icono(scr, IC_BATERIA, 14, 24, NEGRO);
    lv_obj_set_pos(bi, U(937), U(31));
    e_bat = texto(scr, f_estado, NEGRO, "");
    lv_obj_set_pos(e_bat, U(963), U(28));

    /* Sonando: su panel (sin toques propios: los reciben sus hijos) */
    pan[0] = caja(scr, 0, 0, 1072, 1302);
    lv_obj_t *ps = pan[0];

    /* carátula vacía con la nota */
    lv_obj_t *cara = caja(ps, 305, 98, 462, 462);
    lv_obj_set_style_radius(cara, U(90), 0);
    lv_obj_set_style_bg_opa(cara, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(cara, GRIS_CLARO, 0);
    lv_obj_t *nota = icono(cara, IC_NOTA, 462, 462, GRIS_NOTA);
    lv_obj_set_pos(nota, 0, 0);
    /* la portada, si están activas y la canción tiene (encima de la nota) */
    lv_obj_set_style_clip_corner(cara, true, 0);
    e_nota = nota;
    e_portada = lv_image_create(cara);
    lv_obj_set_pos(e_portada, 0, 0);
    lv_obj_set_size(e_portada, U(462), U(462));
    lv_obj_set_hidden(e_portada, true);
    e_radio = icono(cara, IC_RADIO_XL, 220, 220, GRIS_NOTA);
    lv_obj_center(e_radio);
    lv_obj_set_hidden(e_radio, true);
    /* con la radio, tocar la carátula o el título lleva a las emisoras */
    lv_obj_set_clickable(cara, true);
    lv_obj_add_event_cb(cara, al_cabecera, LV_EVENT_CLICKED, NULL);

    /* título y subtítulo, centrados; el título largo se corta con «...» */
    e_titulo = texto(ps, f_titulo, NEGRO, "");
    lv_obj_set_width(e_titulo, U(960));
    lv_obj_set_height(e_titulo, lv_font_get_line_height(f_titulo));   /* una sola línea: si no, DOTS parte en dos */
    lv_label_set_long_mode(e_titulo, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(e_titulo, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(e_titulo, U(56), U(604));
    e_sub = texto(ps, f_sub, GRIS_TEXTO, "");
    lv_obj_set_width(e_sub, U(960));
    lv_obj_set_style_text_align(e_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(e_sub, U(56), U(680));
    lv_obj_set_clickable(e_titulo, true);
    lv_obj_add_event_cb(e_titulo, al_cabecera, LV_EVENT_CLICKED, NULL);
    lv_obj_set_clickable(e_sub, true);
    lv_obj_add_event_cb(e_sub, al_cabecera, LV_EVENT_CLICKED, NULL);

    /* progreso: barra con pista gris; tocarla salta a ese punto */
    e_barra = lv_bar_create(ps);
    lv_obj_remove_style_all(e_barra);
    lv_obj_set_pos(e_barra, U(64), U(762));
    lv_obj_set_size(e_barra, U(944), U(15));
    lv_obj_set_style_bg_opa(e_barra, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(e_barra, GRIS_PISTA, LV_PART_MAIN);
    lv_obj_set_style_radius(e_barra, U(8), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(e_barra, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(e_barra, NEGRO, LV_PART_INDICATOR);
    lv_obj_set_style_radius(e_barra, 0, LV_PART_INDICATOR);
    lv_obj_set_ext_click_area(e_barra, U(30));
    lv_obj_set_clickable(e_barra, true);
    lv_obj_add_event_cb(e_barra, al_barra, LV_EVENT_CLICKED, NULL);
    e_ini = texto(ps, f_tiempo_b, NEGRO, "");
    lv_obj_set_pos(e_ini, U(64), U(802));
    e_fin = texto(ps, f_tiempo_r, GRIS_TEXTO, "");
    lv_obj_align(e_fin, LV_ALIGN_TOP_RIGHT, -U(64), U(802));

    /* controles */
    lv_obj_t *b = boton(ps, 80, 887, 104, 104, -1, GRIS_CLARO, al_menos, NULL);
    lv_obj_center(texto(b, f_salto, NEGRO, "−15"));
    b = boton(ps, 245, 879, 120, 120, -1, BLANCO, al_ant, NULL);
    lv_obj_center(icono(b, IC_ANT, 44, 44, NEGRO));
    b = boton(ps, 425, 869, 222, 142, -1, NEGRO, al_pausa, NULL);
    lv_obj_set_style_bg_color(b, GRIS_TEXTO, LV_STATE_PRESSED);
    e_pausa_ic = icono(b, IC_PAUSA, 40, 40, BLANCO);
    lv_obj_center(e_pausa_ic);
    b = boton(ps, 707, 879, 120, 120, -1, BLANCO, al_sig, NULL);
    lv_obj_center(icono(b, IC_SIG, 44, 44, NEGRO));
    b = boton(ps, 888, 887, 104, 104, -1, GRIS_CLARO, al_mas, NULL);
    lv_obj_center(texto(b, f_salto, NEGRO, "+15"));

    /* chips */
    e_chip_vol = chip(ps, 197, 241, abrir_volumen);
    e_chip_rep = chip(ps, 459, 196, al_repetir);
    e_chip_ale = chip(ps, 676, 200, al_aleatorio);

    /* pestañas */
    lv_obj_t *raya = caja(scr, 0, 1302, 1072, 2);
    lv_obj_set_style_bg_opa(raya, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(raya, GRIS_PISTA, 0);
    /* Canciones: su panel, escondido hasta que se elige */
    pan[1] = can_crear(scr);
    pan[2] = rad_crear(scr);
    pest[0] = pestana(scr, 134, IC_P_SONANDO, "Playing", 1, al_ir, (void *)0);
    pest[1] = pestana(scr, 401, IC_P_CANCIONES, "Songs", 0, al_ir, (void *)1);
    pest[2] = pestana(scr, 669, IC_P_RADIO, "Radio", 0, al_ir, (void *)2);
    /* Más: la tarjeta de opciones (kap_mas.c); salir es «Exit KAP» en ella */
    pest[3] = pestana(scr, 937, IC_P_MAS, "More", 0, NULL, NULL);
    mas_preparar(pest[3], salir_cb);

    /* aviso flotante sobre las pestañas */
    e_aviso = caja(scr, 136, 1196, 800, 84);
    lv_obj_set_style_radius(e_aviso, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(e_aviso, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(e_aviso, NEGRO, 0);
    lv_obj_center(texto(e_aviso, f_chip, BLANCO, ""));
    lv_obj_set_hidden(e_aviso, true);

    /* kapd si corre (PW4); si no, los datos de mentira (PW3) */
    if (leer_estado() == 0) con_kapd = 1;
    else mentira_iniciar();
    pintar_todo();
    pintar_estado(NULL);
    lv_timer_create(al_segundo, 1000, NULL);
    lv_timer_create(pintar_estado, 30000, NULL);
}
