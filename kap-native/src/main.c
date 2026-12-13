/*
 * Prueba de LVGL en Kindle: una pantalla con controles básicos.
 *
 * - Pantalla: kindle_pantalla.c (framebuffer 8 bits + refresco parcial de tinta)
 * - Táctil: lector propio de evdev (leer_tactil), con el dispositivo tomado en
 *   exclusiva (EVIOCGRAB)
 * - Letra: Noto Sans (TTF) cargada al vuelo con Tiny TTF, para tener tildes y ñ
 * - Sin táctil (K4): la cruceta mueve el foco y pulsa (teclado de LVGL)
 * - Salida: botón «Salir», Atrás/Inicio, cualquier otro botón físico
 *   (encendido del PW3/PW4) o 5 min sin tocar
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "lvgl.h"
#include "kindle_pantalla.h"

/* Cierre automático sin tocar: 5 min en la prueba; la demo y la vitrina
   usan 15 (armar.py pasa -DMINUTOS_INACTIVO=15) para dar tiempo a explorar */
#ifndef MINUTOS_INACTIVO
#define MINUTOS_INACTIVO 5
#endif

#define MAX_ENT 16
static struct pollfd ent[MAX_ENT];
static int es_tactil[MAX_ENT];
static int n_ent = 0;
static int fd_tactil = -1;

static volatile sig_atomic_t terminar = 0;
static void al_senal(int s) { (void)s; terminar = 1; }

/* ------------------------------------------------------------------ */
/* powerd: la pantalla se apaga y se enciende                           */
/* ------------------------------------------------------------------ */
/* Como KOReader: con la interfaz del Kindle en pausa (awesome detenido), la app recibe de powerd
   goingToScreenSaver (tapa cerrada: fuente 4; botón: 2; reposo) y pinta su propia pantalla de
   reposo; con outOfScreenSaver la quita y repinta. La app sigue abierta todo el tiempo: cerrarla
   en ese momento (y despertar a awesome con el Kindle a medio dormir) colgaba el Kindle. La
   música no se corta: kapd aplaza la suspensión mientras suena. El fd va en ent[n_ent], fuera
   del recorrido de los botones. */
static int fd_powerd = -1;
static pid_t pid_powerd = -1;
static int dormido = 0;
static char pbuf[256];
static size_t plen = 0;

__attribute__((unused)) static void escuchar_powerd(void) {
    int t[2];
    if (n_ent >= MAX_ENT || pipe(t) < 0) return;
    pid_t p = fork();
    if (p == 0) {
        setpgid(0, 0);
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 2); }
        dup2(t[1], 1);
        close(t[0]);
        close(t[1]);
        execl("/bin/sh", "sh", "-c",
              "exec lipc-wait-event -m com.lab126.powerd goingToScreenSaver,outOfScreenSaver", (char *)NULL);
        _exit(127);
    }
    close(t[1]);
    if (p < 0) { close(t[0]); return; }
    setpgid(p, p);
    fcntl(t[0], F_SETFL, O_NONBLOCK);
    fcntl(t[0], F_SETFD, FD_CLOEXEC);
    fd_powerd = t[0];
    pid_powerd = p;
    ent[n_ent].fd = fd_powerd;
    ent[n_ent].events = POLLIN;
    es_tactil[n_ent] = 0;
}

static void evento_powerd(const char *l);

static void leer_powerd(void) {
    for (;;) {
        ssize_t n = read(fd_powerd, pbuf + plen, sizeof pbuf - 1 - plen);
        if (n <= 0) {
            if (n == 0) {   /* lipc-wait-event terminó: dejar de escucharlo */
                close(fd_powerd);
                fd_powerd = -1;
            }
            return;
        }
        plen += (size_t)n;
        pbuf[plen] = 0;
        char *ini = pbuf, *fin;
        while ((fin = strchr(ini, '\n'))) {
            *fin = 0;
            evento_powerd(ini);
            ini = fin + 1;
        }
        plen = strlen(ini);
        memmove(pbuf, ini, plen + 1);
        if (plen >= sizeof pbuf - 1) plen = 0;
    }
}

static void dejar_powerd(void) {
    if (pid_powerd > 0) kill(-pid_powerd, SIGTERM);
    if (fd_powerd >= 0) close(fd_powerd);
}

#define BIT(arr, n) ((arr[(n) / (8 * sizeof(long))] >> ((n) % (8 * sizeof(long)))) & 1)

static void abrir_entradas(void) {
    /* una plaza queda libre al final: la tubería de powerd va en ent[n_ent] */
    for (int i = 0; i < 16 && n_ent < MAX_ENT - 1; i++) {
        char ruta[32], nombre[64] = "";
        snprintf(ruta, sizeof ruta, "/dev/input/event%d", i);
        int fd = open(ruta, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        ioctl(fd, EVIOCGNAME(sizeof nombre), nombre);
        unsigned long abs_bits[(ABS_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
        memset(abs_bits, 0, sizeof abs_bits);
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs_bits), abs_bits);
        int t = BIT(abs_bits, ABS_MT_POSITION_X) && fd_tactil < 0;
        if (t) {
            if (ioctl(fd, EVIOCGRAB, 1) < 0)
                fprintf(stderr, "táctil %s: no se pudo tomar en exclusiva (%s)\n", ruta, strerror(errno));
            fd_tactil = fd;
        }
        fprintf(stderr, "entrada %s: %s%s\n", ruta, nombre, t ? " (táctil)" : "");
        ent[n_ent].fd = fd;
        ent[n_ent].events = POLLIN;
        es_tactil[n_ent] = t;
        n_ent++;
    }
}

/* Sin táctil (K4) los botones se acaparan, para que cvm no reciba las
   pulsaciones acumuladas al reanudarse. Con táctil no: el botón de encendido
   del PW3/PW4 lo necesita powerd. */
static void acaparar_botones(void) {
    if (fd_tactil >= 0) return;
    for (int i = 0; i < n_ent; i++) ioctl(ent[i].fd, EVIOCGRAB, 1);
}

static void soltar_botones(void) {
    for (int i = 0; i < n_ent; i++) ioctl(ent[i].fd, EVIOCGRAB, 0);
}

/* ------------------------------------------------------------------ */
/* Táctil → LVGL                                                        */
/* ------------------------------------------------------------------ */

/* Lector propio en vez de lv_evdev. lv_evdev vacía de una vez todos los
   eventos pendientes y se queda solo con el estado final: si el dedo bajó y
   subió mientras se dibujaba un cuadro lento (el PW3, o un diálogo con fondo
   semitransparente), LVGL no veía la pulsación y el toque se perdía. Aquí cada
   cuadro del táctil (hasta SYN_REPORT) entra en una cola y LVGL los recibe de
   uno en uno (continue_reading), así que un toque corto siempre llega. */
#define MAX_TOQUES 32
static struct { int x, y, pulsado; } toques[MAX_TOQUES];
static int toq_ini = 0, toq_fin = 0;
static int t_x, t_y, t_pulsado;            /* lo que va llegando */
static int u_x, u_y, u_pulsado;            /* lo último entregado a LVGL */
static struct input_absinfo eje_x, eje_y;

static void meter_toque(void) {
    /* un movimiento con el mismo estado que el último en la cola lo sustituye */
    if (toq_ini != toq_fin) {
        int ult = (toq_fin + MAX_TOQUES - 1) % MAX_TOQUES;
        if (toques[ult].pulsado == t_pulsado) {
            toques[ult].x = t_x;
            toques[ult].y = t_y;
            return;
        }
    }
    int sig = (toq_fin + 1) % MAX_TOQUES;
    if (sig == toq_ini) toq_ini = (toq_ini + 1) % MAX_TOQUES;  /* llena: se pierde el más viejo */
    toques[toq_fin].x = t_x;
    toques[toq_fin].y = t_y;
    toques[toq_fin].pulsado = t_pulsado;
    toq_fin = sig;
}

/* Toques fantasma del PW4 (panel dañado): inventa contactos en dos franjas, arriba a la
   derecha (y 44-75) y abajo (y 1379-1423), las dos hacia x 600-1000. Solo si el Kindle tiene
   /mnt/us/antifantasma (el mismo arreglo para el resto del sistema): un contacto que EMPIEZA en
   una franja se ignora entero; uno que empieza fuera y pasa por ellas sigue normal. */
static int antifantasma = -1;    /* -1 sin mirar, 0 no, 1 sí */
static int ignorando = 0;

static int en_franja(int x, int y) {
    int w = kp_ancho(), h = kp_alto();
    if (y < h * 101 / 1448 && x >= w * 550 / 1072) return 1;
    if (y >= h * 1372 / 1448 && x >= w * 580 / 1072 && x < w * 1060 / 1072) return 1;
    return 0;
}

static int escalar(int v, const struct input_absinfo *a, int tam) {
    if (a->maximum <= a->minimum) return v;
    v = (v - a->minimum) * (tam - 1) / (a->maximum - a->minimum);
    return v < 0 ? 0 : v >= tam ? tam - 1 : v;
}

static void leer_tactil(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    struct input_event ev;
    while (read(fd_tactil, &ev, sizeof ev) == (ssize_t)sizeof ev) {
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_MT_POSITION_X || ev.code == ABS_X) t_x = ev.value;
            else if (ev.code == ABS_MT_POSITION_Y || ev.code == ABS_Y) t_y = ev.value;
            else if (ev.code == ABS_MT_TRACKING_ID) t_pulsado = ev.value >= 0;
        } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
            t_pulsado = ev.value != 0;
        } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
            meter_toque();
        }
    }
    if (toq_ini != toq_fin) {
        u_x = toques[toq_ini].x;
        u_y = toques[toq_ini].y;
        u_pulsado = toques[toq_ini].pulsado;
        toq_ini = (toq_ini + 1) % MAX_TOQUES;
    }
    data->point.x = escalar(u_x, &eje_x, kp_ancho());
    data->point.y = escalar(u_y, &eje_y, kp_alto());
    data->state = u_pulsado ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    if (antifantasma < 0) antifantasma = access("/mnt/us/antifantasma", F_OK) == 0;
    if (antifantasma) {
        static int antes = 0;
        if (u_pulsado && !antes && en_franja(data->point.x, data->point.y)) ignorando = 1;
        if (!u_pulsado) ignorando = 0;
        antes = u_pulsado;
        if (ignorando) data->state = LV_INDEV_STATE_RELEASED;
    }
    data->continue_reading = toq_ini != toq_fin;
}

static void leer_ejes(void) {
    if (ioctl(fd_tactil, EVIOCGABS(ABS_MT_POSITION_X), &eje_x) < 0) memset(&eje_x, 0, sizeof eje_x);
    if (ioctl(fd_tactil, EVIOCGABS(ABS_MT_POSITION_Y), &eje_y) < 0) memset(&eje_y, 0, sizeof eje_y);
}

static lv_indev_t *crear_tactil(void) {
    leer_ejes();
    lv_indev_t *t = lv_indev_create();
    lv_indev_set_type(t, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(t, leer_tactil);
    return t;
}

/* ------------------------------------------------------------------ */
/* Teclas → LVGL (cruceta y botones de página del K4)                  */
/* ------------------------------------------------------------------ */

/* Códigos del K4, de event_map_kindle4.lua de KOReader */
static uint32_t traducir(int codigo) {
    switch (codigo) {
    case 103: return LV_KEY_PREV;   /* arriba: control anterior */
    case 108: return LV_KEY_NEXT;   /* abajo: control siguiente */
    case 105: return LV_KEY_LEFT;   /* izquierda: baja el deslizador */
    case 106: return LV_KEY_RIGHT;  /* derecha: sube el deslizador */
    case 194:                       /* centro de la cruceta */
    case 28: return LV_KEY_ENTER;   /* Enter del K3 */
    case 191: case 104: return LV_KEY_NEXT; /* pasar página adelante */
    case 193: case 109: return LV_KEY_PREV; /* pasar página atrás */
    default: return 0;
    }
}

/* Cola de pulsaciones para el read_cb del teclado de LVGL */
#define MAX_COLA 32
static struct { uint32_t tecla; int abajo; } cola[MAX_COLA];
static int cola_ini = 0, cola_fin = 0;
static uint32_t ultima_tecla = 0;

static void encolar(uint32_t tecla, int abajo) {
    int sig = (cola_fin + 1) % MAX_COLA;
    if (sig == cola_ini) return; /* llena: se descarta */
    cola[cola_fin].tecla = tecla;
    cola[cola_fin].abajo = abajo;
    cola_fin = sig;
}

static void leer_teclado(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    if (cola_ini == cola_fin) {
        data->key = ultima_tecla;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }
    data->key = ultima_tecla = cola[cola_ini].tecla;
    data->state = cola[cola_ini].abajo ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    cola_ini = (cola_ini + 1) % MAX_COLA;
    data->continue_reading = cola_ini != cola_fin;
}

/* Vuelve a abrir el táctil y los botones. Al despertar de una suspensión de verdad (con la
   música en pausa el Kindle sí se suspende) el táctil del PW4 se reinicia y la conexión vieja
   puede quedar muerta o sin la exclusiva: la app se veía bien pero no hacía caso a los toques.
   También si una entrada da error. Lo que quedó a medias del táctil se olvida. */
static lv_indev_t *tactil_lv;   /* el del main */

static void reabrir_entradas(const char *por) {
    /* si una entrada sigue fallando, no se reabre en bucle (gastaría batería): una vez cada 2 s */
    static struct timespec ultima;
    struct timespec ahora;
    clock_gettime(CLOCK_MONOTONIC, &ahora);
    if (ultima.tv_sec && ahora.tv_sec - ultima.tv_sec < 2) usleep(2000000);
    clock_gettime(CLOCK_MONOTONIC, &ultima);
    fprintf(stderr, "reabro las entradas (%s)\n", por);
    soltar_botones();
    for (int i = 0; i < n_ent; i++) close(ent[i].fd);
    n_ent = 0;
    fd_tactil = -1;
    abrir_entradas();
    if (fd_tactil >= 0) leer_ejes();
    else fprintf(stderr, "sin táctil al reabrir\n");
    acaparar_botones();
    if (fd_powerd >= 0) {          /* la tubería de powerd vuelve detrás de las entradas */
        ent[n_ent].fd = fd_powerd;
        ent[n_ent].events = POLLIN;
        es_tactil[n_ent] = 0;
    }
    toq_ini = toq_fin = 0;
    t_pulsado = u_pulsado = 0;
    if (tactil_lv) lv_indev_reset(tactil_lv, NULL);
}

/* Lee los botones. Las teclas de la cruceta van a LVGL; Atrás, Inicio y
   cualquier otra (el encendido del PW3/PW4) cierran la app. */
static int leer_botones(void) {
    int salir = 0;
    struct input_event ev;
    for (int i = 0; i < n_ent; i++) {
        if (es_tactil[i] || !(ent[i].revents & POLLIN)) continue;
        while (read(ent[i].fd, &ev, sizeof ev) == sizeof ev) {
            if (ev.type != EV_KEY || ev.value == 2) continue; /* 2 = autorrepetición */
            /* El botón de encendido (y la tapa) son de powerd: la app sigue abierta y pinta su
               pantalla de reposo (escuchar_powerd). En el PW3/PW4 (táctil) ningún otro botón
               la cierra: se sale con Más → Salir de KAP. */
            if (fd_powerd >= 0 && (ev.code == KEY_POWER || fd_tactil >= 0)) continue;
            uint32_t t = traducir(ev.code);
            if (t) encolar(t, ev.value == 1);
            else if (ev.value == 1) {
                fprintf(stderr, "tecla %d: salgo\n", ev.code);
                salir = 1;
            }
        }
    }
    return salir;
}

/* ------------------------------------------------------------------ */
/* Interfaz                                                            */
/* ------------------------------------------------------------------ */

static lv_obj_t *etq_contador, *etq_deslizador, *etq_info;
static int contador = 0;

/* La variante del EPDC se conoce tras el primer refresco */
static void poner_info(void) {
    if (!etq_info) return; /* la demo no tiene esta línea */
    lv_label_set_text_fmt(etq_info, "LVGL %d.%d.%d · %dx%d · EPDC %s", LVGL_VERSION_MAJOR,
                          LVGL_VERSION_MINOR, LVGL_VERSION_PATCH, kp_ancho(), kp_alto(),
                          kp_variante());
}

static void al_contar(lv_event_t *e) {
    (void)e;
    lv_label_set_text_fmt(etq_contador, "Pulsado %d veces", ++contador);
}

static void al_deslizar(lv_event_t *e) {
    lv_obj_t *d = lv_event_get_target(e);
    lv_label_set_text_fmt(etq_deslizador, "Valor: %d %%", (int)lv_slider_get_value(d));
}

static void al_salir(lv_event_t *e) { (void)e; terminar = 1; }

#ifdef KAPBOCETO
void kapb_dormir(int si);   /* kap_boceto.c */
#endif

static void evento_powerd(const char *l) {
    fprintf(stderr, "powerd: %s\n", l);
    if (!strncmp(l, "goingToScreenSaver", 18) && !dormido) {
        kp_esperar();        /* que no choque con un refresco que aún va */
#ifdef KAPBOCETO
        kapb_dormir(1);
#endif
        lv_refr_now(NULL);   /* se pinta ya, una vez; mientras duerme no se refresca nada */
        kp_esperar();        /* y que termine entero antes de que el Kindle se duerma */
        dormido = 1;
    } else if (!strncmp(l, "outOfScreenSaver", 16) && dormido) {
        dormido = 0;
        reabrir_entradas("al despertar");
#ifdef KAPBOCETO
        kapb_dormir(0);
#endif
        lv_display_trigger_activity(NULL);   /* el cierre por inactividad cuenta desde ahora */
    }
}

static lv_font_t *cargar_ttf(const char *ruta, int tam) {
    FILE *f = fopen(ruta, "rb");
    if (!f) { perror(ruta); return NULL; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *datos = malloc(n);
    if (!datos || fread(datos, 1, n, f) != (size_t)n) { fclose(f); free(datos); return NULL; }
    fclose(f);
    /* los datos deben vivir mientras se use la letra: no se liberan */
    return lv_tiny_ttf_create_data(datos, n, tam);
}

/* pantalla de la prueba (lvglprueba); la demo y la vitrina no la usan */
__attribute__((unused)) static void construir(int an, int con_tactil) {
    int base = an / 34;           /* ~31 px en 1072, ~17 px en 600 */
    lv_font_t *normal = cargar_ttf("NotoSans-Regular.ttf", base);
    lv_font_t *titulo = cargar_ttf("NotoSans-Regular.ttf", base * 2);
    if (!normal) normal = (lv_font_t *)LV_FONT_DEFAULT;
    if (!titulo) titulo = normal;

    lv_display_t *disp = lv_display_get_default();
    lv_display_set_theme(disp, lv_theme_mono_init(disp, false, normal));

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
    /* el tema mono no aplica su letra al texto: se pone en la pantalla y los
       hijos la heredan */
    lv_obj_set_style_text_font(scr, normal, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, base, 0);
    lv_obj_set_style_pad_row(scr, base, 0);

    lv_obj_t *t = lv_label_create(scr);
    lv_obj_set_style_text_font(t, titulo, 0);
    lv_label_set_text(t, "LVGL en el Kindle");

    etq_info = lv_label_create(scr);
    poner_info();

    lv_obj_t *b = lv_button_create(scr);
    lv_obj_add_event_cb(b, al_contar, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bl = lv_label_create(b);
    lv_label_set_text(bl, "Tócame");
    etq_contador = lv_label_create(scr);
    lv_label_set_text(etq_contador, "Aún no lo has pulsado");

    lv_obj_t *c = lv_checkbox_create(scr);
    lv_checkbox_set_text(c, "Casilla con tildes: áéíóú ñ ¿¡");

    lv_obj_t *fila = lv_obj_create(scr);
    lv_obj_remove_style_all(fila);
    lv_obj_set_size(fila, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(fila, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(fila, base, 0);
    lv_obj_set_flex_align(fila, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *sw = lv_switch_create(fila);
    lv_obj_set_size(sw, base * 3, base * 3 / 2);
    lv_label_set_text(lv_label_create(fila), "Interruptor");

    lv_obj_t *d = lv_slider_create(scr);
    lv_obj_set_width(d, LV_PCT(90));
    lv_obj_set_height(d, base / 2);
    lv_obj_add_event_cb(d, al_deslizar, LV_EVENT_VALUE_CHANGED, NULL);
    etq_deslizador = lv_label_create(scr);
    lv_label_set_text(etq_deslizador, "Valor: 0 %");

    lv_obj_t *s = lv_button_create(scr);
    lv_obj_add_event_cb(s, al_salir, LV_EVENT_CLICKED, NULL);
    lv_label_set_text(lv_label_create(s), "Salir");

    if (!con_tactil) {
        lv_obj_t *ayuda = lv_label_create(scr);
        lv_obj_set_width(ayuda, LV_PCT(100));
        lv_label_set_long_mode(ayuda, LV_LABEL_LONG_MODE_WRAP);
        lv_label_set_text(ayuda, "Cruceta: arriba y abajo cambian de control; izquierda y "
                                 "derecha mueven el deslizador; el centro pulsa. "
                                 "Atrás o Inicio: salir.");
    }
}

#if defined(DEMO_WIDGETS) || defined(VITRINA) || defined(CONSOLA)
/* Noto Sans escalada a los ppp de la pantalla, con Montserrat de respaldo para
   los iconos (LV_SYMBOL_*), que Noto no tiene. */
static const lv_font_t *letra_escalada(int px_160ppp) {
    int tam = px_160ppp * lv_display_get_dpi(lv_display_get_default()) / 160;
    lv_font_t *f = cargar_ttf("NotoSans-Regular.ttf", tam);
    if (!f) return NULL;
    f->fallback = tam < 24 ? &lv_font_montserrat_14 : tam < 36 ? &lv_font_montserrat_28
                                                                 : &lv_font_montserrat_40;
    return f;
}
#endif

#ifdef VITRINA
#include "vitrina.h"

static void construir_vitrina(void) {
    const lv_font_t *normal = letra_escalada(16);
    const lv_font_t *titulo = letra_escalada(22);
    if (!normal) normal = LV_FONT_DEFAULT;
    if (!titulo) titulo = normal;
    const lv_font_t *tecla = letra_escalada(26);    /* como el teclado de Folio */
    const lv_font_t *especial = letra_escalada(19);
    if (!tecla) tecla = titulo;
    if (!especial) especial = normal;
    vitrina_crear(normal, titulo, tecla, especial, al_salir);
}
#endif

#ifdef CONSOLA
#include "consola_lv.h"

static void construir_consola(void) {
    const lv_font_t *normal = letra_escalada(15);
    const lv_font_t *titulo = letra_escalada(18);
    const lv_font_t *grande = letra_escalada(24);
    if (!normal) normal = LV_FONT_DEFAULT;
    if (!titulo) titulo = normal;
    if (!grande) grande = titulo;
    consola_crear(normal, titulo, grande, al_salir);
}
#endif

#ifdef KAPBOCETO
#include "kap_boceto.h"
#endif

#ifdef DEMO_WIDGETS
/* ------------------------------------------------------------------ */
/* Demo de widgets de LVGL (demos/widgets), solo para ver los controles */
/* ------------------------------------------------------------------ */
#include "lv_demos.h"

static const lv_font_t *demo_grande, *demo_normal;

/* La llama la copia parcheada de lv_demo_widgets_components.c (ver armar.py)
   en lugar de sus Montserrat de 16 y 24 px, pensadas para ~130 ppp. */
void kindle_demo_letras(const lv_font_t **grande, const lv_font_t **normal) {
    if (demo_grande) *grande = demo_grande;
    if (demo_normal) *normal = demo_normal;
}

static void construir_demo(void) {
    demo_normal = letra_escalada(16);
    demo_grande = letra_escalada(24);
    lv_demo_widgets();

    /* La barra de pestañas mide 75 px fijos: con letras escaladas, el título
       «LVGL v9.6.0» y «Widgets demo» se pisan. Se agranda a la escala de la
       pantalla y se recolocan los dos textos uno encima del otro. */
    extern lv_obj_t *tv;
    lv_tabview_set_tab_bar_size(tv, lv_dpx(75));
    lv_obj_t *barra = lv_tabview_get_tab_bar(tv);
    lv_obj_t *logo = NULL, *textos[2] = {NULL, NULL};
    int n = 0;
    for (uint32_t i = 0; i < lv_obj_get_child_count(barra); i++) {
        lv_obj_t *h = lv_obj_get_child(barra, i);
        if (!lv_obj_is_ignore_layout(h)) continue;
        if (lv_obj_check_type(h, &lv_image_class)) logo = h;
        else if (lv_obj_check_type(h, &lv_label_class) && n < 2) textos[n++] = h;
    }
    if (logo && n == 2) {
        lv_obj_update_layout(barra);
        int32_t x = lv_obj_get_x(logo) + lv_obj_get_width(logo) + lv_dpx(10);
        lv_obj_align(textos[0], LV_ALIGN_LEFT_MID, x, -lv_obj_get_height(textos[0]) / 2);
        lv_obj_align(textos[1], LV_ALIGN_LEFT_MID, x, lv_obj_get_height(textos[1]) / 2);
    }

    /* La demo no tiene cómo salir: un botón flotante abajo a la izquierda
       (arriba tapaba las pestañas; abajo a la derecha está el de colores) */
    lv_obj_t *s = lv_button_create(lv_layer_top());
    lv_obj_add_event_cb(s, al_salir, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(s);
    lv_label_set_text(l, LV_SYMBOL_CLOSE " Salir");
    if (demo_normal) lv_obj_set_style_text_font(l, demo_normal, 0);
    lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, lv_dpx(15), -lv_dpx(15));
}
#endif

int main(void) {
    signal(SIGINT, al_senal);
    signal(SIGTERM, al_senal);

    lv_init();
    lv_display_t *disp = kp_crear();
    if (!disp) return 1;

    abrir_entradas();
#ifdef KAPBOCETO
    escuchar_powerd();
#endif
    lv_indev_t *tactil = NULL;
    if (fd_tactil >= 0) {
        tactil = tactil_lv = crear_tactil();
    } else {
        fprintf(stderr, "sin táctil: se maneja con la cruceta\n");
        acaparar_botones();
    }
    /* Teclado: los controles creados después entran solos en el grupo y la
       cruceta mueve el foco entre ellos */
    lv_group_t *grupo = lv_group_create();
    lv_group_set_default(grupo);
    lv_indev_t *teclado = lv_indev_create();
    lv_indev_set_type(teclado, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(teclado, leer_teclado);
    lv_indev_set_group(teclado, grupo);

#if defined(KAPBOCETO)
    kapb_crear(al_salir);
#elif defined(CONSOLA)
    construir_consola();
#elif defined(VITRINA)
    construir_vitrina();
#elif defined(DEMO_WIDGETS)
    construir_demo();
#else
    construir(kp_ancho(), fd_tactil >= 0);
#endif
    lv_refr_now(disp);  /* primer cuadro: refresco completo, detecta el EPDC */
    poner_info();

    while (!terminar) {
        /* dormida: nada se repinta ni se cierra; solo se espera a powerd (sin despertar) */
        uint32_t espera = dormido ? 0 : lv_timer_handler();
        if (espera > 200) espera = 200;
        int n_poll = n_ent + (fd_powerd >= 0);
        if (poll(ent, n_poll, dormido ? -1 : (int)espera) > 0) {
            if (fd_powerd >= 0 && (ent[n_ent].revents & (POLLIN | POLLHUP))) leer_powerd();
            if (dormido) {
                /* los toques y botones con la tapa cerrada no cuentan */
                struct input_event basura;
                for (int i = 0; i < n_ent; i++)
                    if (ent[i].revents & POLLIN)
                        while (read(ent[i].fd, &basura, sizeof basura) == sizeof basura) {}
                continue;
            }
            /* una entrada que desapareció o falló: se vuelven a abrir todas */
            int fallo = 0;
            for (int i = 0; i < n_ent; i++)
                if (ent[i].revents & (POLLERR | POLLHUP | POLLNVAL)) fallo = 1;
            if (fallo) {
                reabrir_entradas("una entrada falló");
                continue;
            }
            if (leer_botones()) break;
            if (cola_ini != cola_fin) lv_indev_read(teclado);
            /* leer el toque ya (si no, poll despertaría en vacío hasta que
               le toque al temporizador de lectura de LVGL) */
            for (int i = 0; i < n_ent; i++)
                if (es_tactil[i] && (ent[i].revents & POLLIN) && tactil) {
                    /* Llega un toque con el táctil suelto: se reinicia el puntero.
                       LVGL solo olvida el punto anterior si no le queda un objeto
                       pulsado de antes; tras cerrar un diálogo le queda, y el
                       primer toque parecía un arrastre desde el toque anterior
                       (gestos y desplazamientos fantasma). */
                    if (lv_indev_get_state(tactil) == LV_INDEV_STATE_RELEASED)
                        lv_indev_reset(tactil, NULL);
                    lv_indev_read(tactil);
                }
        }
        if (lv_display_get_inactive_time(disp) > MINUTOS_INACTIVO * 60 * 1000) {
            fprintf(stderr, "%d min sin tocar: salgo\n", MINUTOS_INACTIVO);
            break;
        }
    }

#ifdef CONSOLA
    consola_salir();  /* reanuda lo que se pausó desde la consola */
#endif
    dejar_powerd();
    soltar_botones();
    kp_cerrar();
    return 0;
}
