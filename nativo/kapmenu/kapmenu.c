/* kap-menu: KAP dentro del menú desplegable del Kindle (PW4, firmware 5.18).

   El menú es de KPPMainApp (React Native compilado): no se puede editar. Lo que hacemos es
   pintar encima, mientras está abierto, la «variante C»: los 5 iconos del menú en una sola
   fila (dibujados por nosotros, más chicos) y, en el espacio que queda, la
   sección de KAP (canción, progreso, controles y volumen), hablando con kapd.

   - Apertura y cierre: KPPMainApp escribe «onQuickSettingsOpen/Close» en /var/log/messages
     (lo vigilamos con inotify).
   - Toques: mientras el menú está abierto ponemos winmgr en eatTapMode (se come los toques
     reales) y los leemos del táctil. Los de nuestra zona los atendemos; el resto se reenvía
     con fakeTap. Los iconos reenvían el toque a la posición del icono original: la acción la
     hace Amazon. Al cerrar (o al salir por cualquier motivo) eatTapMode vuelve a 0.
   - Iconos: los dibujamos nosotros (al estilo del menú) con su estado leído por LIPC: modo avión
     (com.lab126.cmd wirelessEnable), Bluetooth (btfd BTstate y BTconnectedDevName) y modo
     oscuro (winmgr epdcMode «Y8INV»: en el PW4 lo invierte el controlador; el framebuffer sigue
     claro). Si el menú pinta algo en nuestra zona (marca el icono tocado, cambia un estado),
     se vuelve a componer todo.

   Uso: kap-menu            (se queda esperando; lo arranca kap-menu.sh)
        KAPMENU_VOLCAR=archivo kap-menu captura.raw   compone sobre una captura (1088 x 1448,
                                                      grises) y la escribe; no toca la pantalla */
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "letras.h"

#define REGISTRO "/var/log/messages"
#define KAPD "/mnt/us/kap/bin/kapd"
#define KAP_DIR "/mnt/us/kap"

/* Idioma. es_kindle: el del Kindle (/var/local/system/locale), para las etiquetas de los 5 iconos,
   que copian las del Kindle. es_kap: el de KAP (KAP_DIR/lang: «en», «es» o «auto» = el del
   Kindle), para lo nuestro. Se leen cada vez que se abre el menú. */
static int es_kindle, es_kap;

static void leer_idioma(void) {
    char l[96];
    es_kindle = 0;
    FILE *f = fopen("/var/local/system/locale", "r");
    if (f) {
        while (fgets(l, sizeof l, f))
            if (!strncmp(l, "LANG=", 5)) es_kindle = !strncmp(l + 5, "es", 2);
        fclose(f);
    }
    es_kap = es_kindle;
    f = fopen(KAP_DIR "/lang", "r");
    if (f) {
        if (fgets(l, sizeof l, f)) {
            if (!strncmp(l, "es", 2)) es_kap = 1;
            else if (!strncmp(l, "en", 2)) es_kap = 0;
        }
        fclose(f);
    }
}

#define K(en, es) (es_kap ? (es) : (en))
#define KK(en, es) (es_kindle ? (es) : (en))

/* Los avisos de kapd llegan en inglés; en español se traducen aquí. */
static const char *aviso_kapd(const char *v) {
    static const char *tabla[][2] = {
        { "Connect Bluetooth headphones to play music.", "Conecta auriculares Bluetooth para reproducir música." },
        { "Could not read the MP3.", "No se pudo leer el MP3." },
        { "Could not start the player.", "No se pudo lanzar el reproductor." },
        { "Could not start the radio.", "No se pudo lanzar la radio." },
        { "Could not connect to the station.", "No se pudo conectar con la emisora." },
    };
    if (!es_kap) return v;
    for (size_t i = 0; i < sizeof tabla / sizeof tabla[0]; i++)
        if (!strcmp(v, tabla[i][0])) return tabla[i][1];
    return v;
}
#define SOCK "/var/tmp/kapd.sock"

/* ================================================================== */
/* Geometría (PW4, 1072 x 1448; el menú mide 1072 x 1328)               */
/* ================================================================== */

#define ZY0 150 /* nuestra zona: filas ZY0..ZY1-1 */
#define ZY1 690
#define ZH (ZY1 - ZY0)

/* iconos originales del menú (centro del círculo de 100 px) */
static const int ORIG_X[5] = { 184, 536, 888, 360, 712 };
static const int ORIG_Y[5] = { 245, 245, 245, 472, 472 };
#define ICO_CY 220    /* centro de nuestra fila de iconos */
#define ETQ_CY 288    /* centro vertical de las etiquetas */
#define Y_SEP 330     /* separador entre los iconos y KAP */
#define Y_L1 350      /* línea 1: KAP • título  ·  n / N */
#define Y_PROG 432    /* barra de progreso */
#define CY_CTRL 540   /* controles y volumen */
#define MX 68         /* margen izquierdo (como «Brillo») */
#define MD 1004       /* margen derecho */
static int cx_icono(int i) { return 107 + i * 2145 / 10; }

/* controles */
#define BX_ANT 150
#define BX_TOG 268
#define BX_SIG 386
#define R_PEQ 40
#define R_TOG 50
/* volumen */
#define VX_MENOS 575
#define VX_MAS 989
#define V0 618
#define V1 946

/* ================================================================== */
/* Framebuffer y refresco                                               */
/* ================================================================== */

static int fbfd = -1;
static uint8_t *fb;       /* el lienzo: todo se dibuja aquí, en memoria */
static uint8_t *pantalla; /* el framebuffer de verdad: el lienzo se copia al refrescar */
static int AN = 1072, AL = 1448, PASO = 1088;

struct mxcfb_rect { uint32_t top, left, width, height; };
struct mxcfb_alt_buffer_data { uint32_t phys_addr, width, height; struct mxcfb_rect alt_update_region; };
struct upd_rex {
    struct mxcfb_rect update_region;
    uint32_t waveform_mode, update_mode, update_marker;
    int temp;
    unsigned int flags;
    int dither_mode, quant_bit;
    struct mxcfb_alt_buffer_data alt_buffer_data;
    uint32_t hist_bw_waveform_mode, hist_gray_waveform_mode;
};
#define IOW_F(nr, tam) ((1u << 30) | ((uint32_t)(tam) << 16) | ((uint32_t)'F' << 8) | (nr))
static uint32_t marcador = 1;

/* limpio = 1: GC16 (grises limpios; al componer todo); 0: AUTO (lo que cambia cada segundo).
   Siempre parcial: sin destello. */
static void refrescar(int x, int y, int w, int h, int limpio) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > AN) w = AN - x;
    if (y + h > AL) h = AL - y;
    if (w <= 0 || h <= 0) return;
    int x0 = x & ~7, x1 = (x + w + 7) & ~7;
    if (x1 > AN) x1 = AN;
    /* del lienzo a la pantalla: así el menú nunca se mezcla con un dibujo a medias, y lo que
       él pinte después siempre se distingue de lo nuestro (comparando con el lienzo) */
    if (pantalla != fb)
        for (int j = y; j < y + h; j++) memcpy(pantalla + (size_t)j * PASO + x0, fb + (size_t)j * PASO + x0, x1 - x0);
    if (fbfd < 0) return;
    struct upd_rex u;
    memset(&u, 0, sizeof u);
    u.update_region = (struct mxcfb_rect){ (uint32_t)y, (uint32_t)x0, (uint32_t)(x1 - x0), (uint32_t)h };
    u.waveform_mode = limpio == 3 ? 1 : limpio ? 2 : 257; /* 3: DU, lo más rápido (solo blanco y negro) */
    u.update_mode = 0;
    u.update_marker = marcador++;
    u.hist_bw_waveform_mode = 1;
    u.hist_gray_waveform_mode = 2;
    u.temp = 0x1000;
    ioctl(fbfd, IOW_F(0x2E, sizeof u), &u);
}

static int abrir_fb(void) {
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    fbfd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fbfd < 0 || ioctl(fbfd, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &f) < 0) {
        perror("/dev/fb0");
        return -1;
    }
    if (v.bits_per_pixel != 8 || v.xres != 1072 || v.yres != 1448) {
        fprintf(stderr, "pantalla no admitida (%ux%u, %u bpp): kap-menu es para el PW4\n", v.xres, v.yres, v.bits_per_pixel);
        return -1;
    }
    AN = v.xres; AL = v.yres; PASO = f.line_length;
    uint8_t *m = mmap(NULL, f.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (m == MAP_FAILED) { perror("mmap"); return -1; }
    pantalla = m + (size_t)v.yoffset * PASO + v.xoffset;
    fb = malloc((size_t)PASO * AL);
    if (!fb) return -1;
    memcpy(fb, pantalla, (size_t)PASO * AL);
    return 0;
}

/* ================================================================== */
/* Colores: el menú puede estar en modo oscuro (invertido)              */
/* ================================================================== */

static int oscuro = 0;
static int G(int v) { return oscuro ? 255 - v : v; } /* gris «de modo claro» → el que toca */
#define TINTA G(0)
#define FONDO G(255)
#define GRIS_SEP G(221)
#define GRIS_TXT G(70)

/* ================================================================== */
/* Dibujo con bordes suaves                                            */
/* ================================================================== */

static void rect(int x, int y, int w, int h, int c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > AN) w = AN - x;
    if (y + h > AL) h = AL - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) memset(fb + (size_t)(y + j) * PASO + x, c, w);
}

static inline void mezclar(int x, int y, int c, int a) {
    if (a <= 0 || x < 0 || x >= AN || y < 0 || y >= AL) return;
    uint8_t *p = fb + (size_t)y * PASO + x;
    if (a >= 256) *p = (uint8_t)c;
    else *p = (uint8_t)(*p + (c - *p) * a / 256);
}

static inline int cobertura(float d) {
    float a = 0.5f - d;
    if (a <= 0) return 0;
    if (a >= 1) return 256;
    return (int)(a * 256);
}

static inline float dist_redondo(float px, float py, float cx, float cy, float hx, float hy, float r) {
    float qx = fabsf(px - cx) - (hx - r), qy = fabsf(py - cy) - (hy - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float dentro = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (dentro < 0 ? dentro : 0) - r;
}

static void redondo(int x, int y, int w, int h, int r, int g, int c) {
    float cx = x + w / 2.0f, cy = y + h / 2.0f, hx = w / 2.0f, hy = h / 2.0f;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (int j = y - 1; j <= y + h; j++) {
        if (j < 0 || j >= AL) continue;
        for (int i = x - 1; i <= x + w; i++) {
            float d = dist_redondo(i + 0.5f, j + 0.5f, cx, cy, hx, hy, (float)r);
            if (g > 0) d = fabsf(d + g / 2.0f) - g / 2.0f;
            mezclar(i, j, c, cobertura(d));
        }
    }
}

static void pildora(int x, int y, int w, int h, int c) { redondo(x, y, w, h, h / 2, 0, c); }
static void circulo(int cx, int cy, int r, int c) { redondo(cx - r, cy - r, 2 * r, 2 * r, r, 0, c); }
static void aro(int cx, int cy, int r, int g, int c) { redondo(cx - r, cy - r, 2 * r, 2 * r, r, g, c); }

static void trazo(float ax, float ay, float bx, float by, float g, int c) {
    int x0 = (int)fminf(ax, bx) - (int)g, x1 = (int)fmaxf(ax, bx) + (int)g;
    int y0 = (int)fminf(ay, by) - (int)g, y1 = (int)fmaxf(ay, by) + (int)g;
    float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    for (int j = y0; j <= y1; j++)
        for (int i = x0; i <= x1; i++) {
            float px = i + 0.5f - ax, py = j + 0.5f - ay;
            float t = l2 > 0 ? (px * dx + py * dy) / l2 : 0;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            float ex = px - t * dx, ey = py - t * dy;
            mezclar(i, j, c, cobertura(sqrtf(ex * ex + ey * ey) - g / 2));
        }
}

static void triangulo(float ax, float ay, float bx, float by, float cx, float cy, int c) {
    int x0 = (int)fminf(ax, fminf(bx, cx)) - 1, x1 = (int)fmaxf(ax, fmaxf(bx, cx)) + 1;
    int y0 = (int)fminf(ay, fminf(by, cy)) - 1, y1 = (int)fmaxf(ay, fmaxf(by, cy)) + 1;
    float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (area == 0) return;
    float s = area > 0 ? 1 : -1;
    for (int j = y0; j <= y1; j++)
        for (int i = x0; i <= x1; i++) {
            int n = 0;
            for (int v = 0; v < 4; v++)
                for (int u = 0; u < 4; u++) {
                    float px = i + (u + 0.5f) / 4, py = j + (v + 0.5f) / 4;
                    float e1 = s * ((bx - ax) * (py - ay) - (by - ay) * (px - ax));
                    float e2 = s * ((cx - bx) * (py - by) - (cy - by) * (px - bx));
                    float e3 = s * ((ax - cx) * (py - cy) - (ay - cy) * (px - cx));
                    if (e1 >= 0 && e2 >= 0 && e3 >= 0) n++;
                }
            mezclar(i, j, c, n * 16);
        }
}

/* ---------------------------------------------------------- texto */

static int indice(uint32_t cp) {
    if (cp >= 32 && cp <= 126) return cp - 32;
    if (cp >= 160 && cp <= 255) return 95 + (cp - 160);
    if (cp == 0x2026) return 191;
    if (cp == 0x2022) return 192;
    if (cp == 0x2014 || cp == 0x2013) return 193;
    if (cp == 0x2019 || cp == 0x2018) return '\'' - 32;
    return '?' - 32;
}

static uint32_t utf8(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t c = *p++;
    if (c >= 0xC0 && c < 0xE0 && (*p & 0xC0) == 0x80) {
        c = ((c & 0x1F) << 6) | (*p++ & 0x3F);
    } else if (c >= 0xE0 && c < 0xF0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80) {
        c = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F);
        p += 2;
    } else if (c >= 0xF0) {
        while ((*p & 0xC0) == 0x80) p++;
        c = '?';
    }
    *s = (const char *)p;
    return c;
}

static int glifo(int x, int y, const Letra *L, uint32_t cp, int c) {
    int k = indice(cp), w = L->w[k];
    const unsigned char *g = L->datos + L->off[k];
    x -= LETRA_PAD;
    for (int j = 0; j < L->h; j++)
        for (int i = 0; i < w; i++) {
            int a = g[j * w + i];
            if (a) mezclar(x + i, y + j, c, a + (a >> 7));
        }
    return L->adv[k];
}

static int ancho(const Letra *L, const char *s) {
    int w = 0;
    while (*s) w += L->adv[indice(utf8(&s))];
    return w;
}

static int texto(int x, int y, const Letra *L, const char *s, int c, int max) {
    int total = ancho(L, s), x0 = x;
    if (max <= 0 || total <= max) {
        while (*s) x += glifo(x, y, L, utf8(&s), c);
        return x - x0;
    }
    int lim = max - L->adv[indice(0x2026)];
    while (*s) {
        const char *t = s;
        uint32_t cp = utf8(&t);
        if (x - x0 + L->adv[indice(cp)] > lim) break;
        x += glifo(x, y, L, cp, c);
        s = t;
    }
    x += glifo(x, y, L, 0x2026, c);
    return x - x0;
}

static const Letra *LT = &L_TEXTO, *LN = &L_NEGRITA, *LC = &L_CHICO;

/* ================================================================== */
/* kapd                                                                 */
/* ================================================================== */

typedef struct {
    int ok;
    char state[16], mode[8], path[512], station_name[200], error[200];
    double pos, dur;
    int vol, index, count, shuffle;
    int sin_bt; /* kapd dice «bt 0»: no hay aparato Bluetooth conectado */
} Estado;

static int conectar(void) {
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) return -1;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", SOCK);
    if (connect(s, (struct sockaddr *)&a, sizeof a) < 0) { close(s); return -1; }
    struct timeval tv = { 2, 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    return s;
}

/* arrancar = 1: si kapd no corre, lo lanza (solo cuando el usuario toca un control) */
static int pedir(const char *orden, char *r, size_t tam, int arrancar) {
    int s = conectar();
    if (s < 0 && arrancar) {
        if (system("cp " KAPD " /var/tmp/kapd.bin && /var/tmp/kapd.bin -d " KAP_DIR " >/dev/null 2>&1")) {}
        for (int i = 0; i < 30 && s < 0; i++) { usleep(100000); s = conectar(); }
    }
    if (s < 0) return -1;
    char l[600];
    snprintf(l, sizeof l, "%s\n", orden);
    if (write(s, l, strlen(l)) < 0) { close(s); return -1; }
    size_t n = 0;
    ssize_t k;
    while (n + 1 < tam && (k = read(s, r + n, tam - 1 - n)) > 0) n += (size_t)k;
    r[n] = 0;
    close(s);
    return 0;
}

static void leer_estado(Estado *e) {
    static char r[8192];
    memset(e, 0, sizeof *e);
    if (pedir("status", r, sizeof r, 0) < 0) return;
    e->ok = 1;
    for (char *l = strtok(r, "\n"); l; l = strtok(NULL, "\n")) {
        char *v = strchr(l, ' ');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(l, "state")) snprintf(e->state, sizeof e->state, "%s", v);
        else if (!strcmp(l, "mode")) snprintf(e->mode, sizeof e->mode, "%s", v);
        else if (!strcmp(l, "path")) snprintf(e->path, sizeof e->path, "%s", v);
        else if (!strcmp(l, "station_name")) snprintf(e->station_name, sizeof e->station_name, "%s", v);
        else if (!strcmp(l, "error")) snprintf(e->error, sizeof e->error, "%s", v);
        else if (!strcmp(l, "bt")) e->sin_bt = atoi(v) == 0;
        else if (!strcmp(l, "pos")) e->pos = atof(v);
        else if (!strcmp(l, "dur")) e->dur = atof(v);
        else if (!strcmp(l, "vol")) e->vol = atoi(v);
        else if (!strcmp(l, "index")) e->index = atoi(v);
        else if (!strcmp(l, "count")) e->count = atoi(v);
        else if (!strcmp(l, "shuffle")) e->shuffle = atoi(v);
    }
}

static void orden(const char *o) {
    char r[512];
    pedir(o, r, sizeof r, 1);
}

static void nombre_cancion(const Estado *e, char *out, size_t tam) {
    if (!e->ok) { snprintf(out, tam, "%s", K("Tap play to start", "Toca reproducir para empezar")); return; }
    if (!strcmp(e->mode, "radio")) {
        snprintf(out, tam, "%s", *e->station_name ? e->station_name : K("Internet radio", "Radio por internet"));
        return;
    }
    if (!*e->path) { snprintf(out, tam, "%s", K("Nothing playing", "Nada sonando")); return; }
    const char *b = strrchr(e->path, '/');
    snprintf(out, tam, "%s", b ? b + 1 : e->path);
    size_t n = strlen(out);
    if (n > 4 && !strcasecmp(out + n - 4, ".mp3")) out[n - 4] = 0;
}

static void reloj(double s, char *out, size_t tam) {
    long t = (long)s;
    if (t < 0) t = 0;
    if (t >= 3600) snprintf(out, tam, "%ld:%02ld:%02ld", t / 3600, t / 60 % 60, t % 60);
    else snprintf(out, tam, "%ld:%02ld", t / 60, t % 60);
}

static int sonando(const Estado *e) { return !strcmp(e->state, "playing") || !strcmp(e->state, "connecting"); }

/* ================================================================== */
/* Nuestra zona y los iconos (dibujo propio, estado por LIPC)           */
/* ================================================================== */

static uint8_t nuestro[ZH][1072]; /* lo que pusimos (para notar si el menú pinta encima) */

/* después de dibujar filas [y0, y1): recordar lo que quedó */
static void anotar(int y0, int y1) {
    if (y0 < ZY0) y0 = ZY0;
    if (y1 > ZY1) y1 = ZY1;
    for (int y = y0; y < y1; y++) memcpy(nuestro[y - ZY0], fb + (size_t)y * PASO, AN);
}

/* ¿el menú pintó algo encima de lo nuestro? (cuántos píxeles) */
static int repintado(void) {
    int n = 0;
    for (int y = 0; y < ZH; y++) {
        const uint8_t *p = pantalla + (size_t)(ZY0 + y) * PASO;
        if (!memcmp(p, nuestro[y], AN)) continue;
        for (int x = 0; x < AN; x++) n += p[x] != nuestro[y][x];
    }
    return n;
}

/* ¿El menú sigue en pantalla? Su separador gris (fila 695, valor 221, de lado a lado) tiene que
   estar. Si no está (batería baja, salvapantallas, otra app encima…), no se pinta nada más. */
static int menu_presente(void) {
    int n = 0;
    for (int x = 0; x < AN; x += 8) {
        int v = pantalla[(size_t)695 * PASO + x];
        n += v >= 211 && v <= 231;
    }
    return n * 8 >= AN * 9 / 10;
}

/* el fondo que hay bajo el menú (por si la pantalla viniera invertida en el framebuffer; en el
   PW4 el modo oscuro lo invierte el controlador y aquí todo sigue claro) */
static void detectar_tema(void) {
    int suma = 0;
    for (int x = 10; x < 60; x++) suma += pantalla[(size_t)720 * PASO + x];
    oscuro = suma / 50 < 128;
}

typedef struct {
    int avion;          /* modo avión puesto */
    int bt;             /* 0 apagado, 1 encendido, 2 conectado */
    char bt_nombre[64]; /* el aparato conectado */
    int noche;          /* modo oscuro */
} Iconos;

static void lipc_leer(const char *orden, char *out, size_t tam) {
    *out = 0;
    FILE *p = popen(orden, "r");
    if (!p) return;
    if (!fgets(out, (int)tam, p)) *out = 0;
    pclose(p);
    out[strcspn(out, "\r\n")] = 0;
}

static void leer_iconos(Iconos *s) {
    char v[96];
    memset(s, 0, sizeof *s);
    lipc_leer("lipc-get-prop com.lab126.cmd wirelessEnable 2>/dev/null", v, sizeof v);
    s->avion = *v && atoi(v) == 0;
    lipc_leer("lipc-get-prop com.lab126.btfd BTstate 2>/dev/null", v, sizeof v);
    s->bt = atoi(v);
    if (s->bt >= 2) lipc_leer("lipc-get-prop com.lab126.btfd BTconnectedDevName 2>/dev/null", s->bt_nombre, sizeof s->bt_nombre);
    lipc_leer("lipc-get-prop com.lab126.winmgr epdcMode 2>/dev/null", v, sizeof v);
    s->noche = strstr(v, "INV") != NULL;
}

static int iconos_iguales(const Iconos *a, const Iconos *b) {
    return a->avion == b->avion && a->bt == b->bt && a->noche == b->noche && !strcmp(a->bt_nombre, b->bt_nombre);
}

/* --- dibujos (originales, al estilo del menú: aro fino; relleno cuando está activo) --- */

#define R_ICO 42

static void dib_avion(int cx, int cy, int c) {
    /* visto desde arriba, apuntando a la derecha */
    trazo(cx - 19, cy, cx + 19, cy, 7, c);                          /* fuselaje */
    triangulo(cx + 4, cy - 2, cx - 6, cy - 2, cx - 12, cy - 21, c); /* ala de arriba */
    triangulo(cx + 4, cy + 2, cx - 6, cy + 2, cx - 12, cy + 21, c); /* ala de abajo */
    triangulo(cx - 12, cy, cx - 19, cy, cx - 22, cy - 10, c);       /* cola */
    triangulo(cx - 12, cy, cx - 19, cy, cx - 22, cy + 10, c);
}

static void dib_bt(int cx, int cy, int c) {
    float s = 19, a = 9.5f, g = 3.6f;
    trazo(cx - 2, cy - s, cx - 2, cy + s, g, c);
    trazo(cx - 2, cy - s, cx + a, cy - s / 2, g, c);
    trazo(cx + a, cy - s / 2, cx - a - 2, cy + s / 2, g, c);
    trazo(cx - a - 2, cy - s / 2, cx + a, cy + s / 2, g, c);
    trazo(cx + a, cy + s / 2, cx - 2, cy + s, g, c);
}

/* medio círculo relleno (la mitad izquierda) */
static void medio_disco(int cx, int cy, int r, int c) {
    for (int j = cy - r - 1; j <= cy + r + 1; j++)
        for (int i = cx - r - 1; i <= cx; i++) {
            float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
            int a = cobertura(sqrtf(dx * dx + dy * dy) - r);
            int b = cobertura(dx); /* hasta el eje vertical */
            mezclar(i, j, c, a < b ? a : b);
        }
}

static void dib_noche(int cx, int cy, int c) {
    aro(cx, cy, 19, 4, c);
    medio_disco(cx, cy, 19, c);
}

/* arco de a0 a a1 (radianes), grosor g */
static void arco(int cx, int cy, float r, float a0, float a1, float g, int c) {
    int n = 18;
    for (int k = 0; k < n; k++) {
        float t0 = a0 + (a1 - a0) * k / n, t1 = a0 + (a1 - a0) * (k + 1) / n;
        trazo(cx + r * cosf(t0), cy + r * sinf(t0), cx + r * cosf(t1), cy + r * sinf(t1), g, c);
    }
}

static void dib_sincronizar(int cx, int cy, int c) {
    float r = 15, pi = 3.14159265f;
    arco(cx, cy, r, pi * 1.08f, pi * 1.85f, 4, c);  /* arriba, de izquierda a derecha */
    arco(cx, cy, r, pi * 0.08f, pi * 0.85f, 4, c);  /* abajo, de derecha a izquierda */
    /* puntas de flecha al final de cada arco */
    float a = pi * 1.85f, x = cx + r * cosf(a), y = cy + r * sinf(a);
    triangulo(x - 3, y - 9, x + 9, y + 1, x - 5, y + 6, c);
    a = pi * 0.85f; x = cx + r * cosf(a); y = cy + r * sinf(a);
    triangulo(x + 3, y + 9, x - 9, y - 1, x + 5, y - 6, c);
}

static void dib_engranaje(int cx, int cy, int c, int fondo) {
    float pi = 3.14159265f;
    for (int k = 0; k < 8; k++) {
        float t = k * pi / 4;
        trazo(cx + 13 * cosf(t), cy + 13 * sinf(t), cx + 21 * cosf(t), cy + 21 * sinf(t), 7, c);
    }
    circulo(cx, cy, 16, c);
    circulo(cx, cy, 8, fondo);
}

static void icono(int i, int cx, int cy, int activo) {
    int c = activo ? FONDO : TINTA, f = activo ? TINTA : FONDO;
    if (activo) circulo(cx, cy, R_ICO, TINTA);
    else aro(cx, cy, R_ICO, 3, TINTA);
    switch (i) {
    case 0: dib_avion(cx, cy, c); break;
    case 1: dib_bt(cx, cy, c); break;
    case 2: dib_noche(cx, cy, c); break;
    case 3: dib_sincronizar(cx, cy, c); break;
    default: dib_engranaje(cx, cy, c, f); break;
    }
}

static void dibujar_iconos(const Iconos *s) {
    rect(0, ZY0, AN, Y_SEP - ZY0, FONDO);
    const char *etq[5];
    /* (las de inglés no se han visto en un Kindle en inglés: son las de su menú, de memoria) */
    etq[0] = s->avion ? KK("On", "Activado") : KK("Off", "Desactivado");
    etq[1] = s->bt >= 2 && *s->bt_nombre ? s->bt_nombre : s->bt ? KK("On", "Activado") : "Bluetooth";
    etq[2] = KK("Dark Mode", "Modo oscuro");
    etq[3] = KK("Sync", "Sincronizar");
    etq[4] = KK("All Settings", "Configuración");
    int activo[5] = { s->avion, s->bt > 0, s->noche, 0, 0 };
    for (int i = 0; i < 5; i++) {
        int cx = cx_icono(i);
        icono(i, cx, ICO_CY, activo[i]);
        int w = ancho(LC, etq[i]);
        if (w > 206) w = 206;
        texto(cx - w / 2, ETQ_CY - LC->h / 2, LC, etq[i], TINTA, 206);
    }
    rect(0, Y_SEP, AN, 2, GRIS_SEP);
}

/* ---------------- sección de KAP ---------------- */

static void zona_linea1(const Estado *e) {
    int y = Y_L1 - 4, h = LT->h + 8;
    rect(MX - 4, y, MD - MX + 8, h, FONDO);
    int x = MX + texto(MX, Y_L1, LN, "KAP", TINTA, 0);
    x += texto(x, Y_L1, LT, "  •  ", TINTA, 0);
    char cuenta[32] = "";
    if (e->ok && !strcmp(e->mode, "radio")) snprintf(cuenta, sizeof cuenta, "%s", "Radio");
    else if (e->ok && e->count > 0 && *e->path) snprintf(cuenta, sizeof cuenta, "%d / %d", e->index, e->count);
    int wc = ancho(LC, cuenta);
    if (*cuenta) texto(MD - wc, Y_L1 + (LT->h - LC->h) / 2 + 2, LC, cuenta, GRIS_TXT, 0);
    char t[512];
    nombre_cancion(e, t, sizeof t);
    texto(x, Y_L1, LT, t, TINTA, MD - wc - 30 - x);
    refrescar(MX - 4, y, MD - MX + 8, h, 0);
    anotar(y, y + h);
}

static void zona_progreso(const Estado *e) {
    int y = Y_PROG - 26, h = 52;
    rect(MX - 4, y, MD - MX + 8, h, FONDO);
    if (e->ok && e->sin_bt && !sonando(e)) {
        /* sin Bluetooth no suena nada (el Kindle no tiene parlante): el aviso va en lugar del progreso */
        const char *v = aviso_kapd(*e->error ? e->error : "Connect Bluetooth headphones to play music.");
        int w = ancho(LC, v);
        if (w > MD - MX) w = MD - MX;
        texto(MX + (MD - MX - w) / 2, Y_PROG - LC->h / 2, LC, v, TINTA, MD - MX);
    } else if (e->ok && !strcmp(e->mode, "radio")) {
        if (!strcmp(e->state, "playing") || !strcmp(e->state, "connecting")) {
            const char *v = !strcmp(e->state, "playing") ? K("LIVE", "EN VIVO") : K("Connecting…", "Conectando…");
            int pw = ancho(LC, v) + 40, ph = LC->h + 6;
            pildora(MX, Y_PROG - ph / 2, pw, ph, TINTA);
            texto(MX + 20, Y_PROG - LC->h / 2, LC, v, FONDO, 0);
        }
    } else if (e->ok && *e->path && e->dur > 0) {
        char a[16], b[16];
        reloj(e->pos, a, sizeof a);
        reloj(e->dur, b, sizeof b);
        int wb = ancho(LC, b);
        texto(MX, Y_PROG - LC->h / 2, LC, a, TINTA, 0);
        texto(MD - wb, Y_PROG - LC->h / 2, LC, b, TINTA, 0);
        int x0 = MX + 72, x1 = MD - wb - 18;
        double f = e->pos / e->dur;
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        int xm = x0 + (int)((x1 - x0) * f);
        pildora(x0, Y_PROG - 2, x1 - x0, 4, TINTA);
        if (xm - x0 >= 10) pildora(x0, Y_PROG - 5, xm - x0, 10, TINTA);
        circulo(xm, Y_PROG, 14, FONDO);
        aro(xm, Y_PROG, 14, 3, TINTA);
    }
    refrescar(MX - 4, y, MD - MX + 8, h, 0);
    anotar(y, y + h);
}

static void icono_ant(int cx, int cy, int c) {
    float s = 13;
    pildora(cx - s - 6, cy - s, 6, 2 * s, c);
    triangulo(cx + s * 0.9f, cy - s, cx + s * 0.9f, cy + s, cx - s + 2, cy, c);
}

static void icono_sig(int cx, int cy, int c) {
    float s = 13;
    triangulo(cx - s * 0.9f, cy - s, cx - s * 0.9f, cy + s, cx + s - 2, cy, c);
    pildora(cx + s, cy - s, 6, 2 * s, c);
}

/* pulsado: 0 nada, 1 anterior, 2 reproducir/pausa, 3 siguiente (se dibuja invertido) */
static void zona_controles_p(const Estado *e, int pulsado) {
    int y = CY_CTRL - 62, h = 124, x = BX_ANT - R_PEQ - 8, w = BX_SIG + R_PEQ + 8 - x;
    rect(x, y, w, h, FONDO);
    if (pulsado == 1) { circulo(BX_ANT, CY_CTRL, R_PEQ + 2, TINTA); icono_ant(BX_ANT, CY_CTRL, FONDO); }
    else { aro(BX_ANT, CY_CTRL, R_PEQ, 3, TINTA); icono_ant(BX_ANT, CY_CTRL, TINTA); }
    if (pulsado == 3) { circulo(BX_SIG, CY_CTRL, R_PEQ + 2, TINTA); icono_sig(BX_SIG, CY_CTRL, FONDO); }
    else { aro(BX_SIG, CY_CTRL, R_PEQ, 3, TINTA); icono_sig(BX_SIG, CY_CTRL, TINTA); }
    int fondo_t = TINTA, glifo = FONDO;
    if (pulsado == 2) { fondo_t = FONDO; glifo = TINTA; }
    circulo(BX_TOG, CY_CTRL, R_TOG, fondo_t);
    if (pulsado == 2) aro(BX_TOG, CY_CTRL, R_TOG, 4, TINTA);
    if (sonando(e)) {
        redondo(BX_TOG - 15, CY_CTRL - 17, 10, 34, 3, 0, glifo);
        redondo(BX_TOG + 5, CY_CTRL - 17, 10, 34, 3, 0, glifo);
    } else {
        float s = 19;
        triangulo(BX_TOG - s * 0.55f, CY_CTRL - s, BX_TOG - s * 0.55f, CY_CTRL + s, BX_TOG + s, CY_CTRL, glifo);
    }
    refrescar(x, y, w, h, pulsado ? 3 : 0);
    anotar(y, y + h);
}

static void zona_controles(const Estado *e) { zona_controles_p(e, 0); }

static void zona_volumen(const Estado *e) {
    int y = CY_CTRL - 80, h = 130, x = VX_MENOS - 24, w = MD + 8 - x;
    rect(x, y, w, h, FONDO);
    trazo(VX_MENOS - 15, CY_CTRL, VX_MENOS + 15, CY_CTRL, 3, TINTA);
    trazo(VX_MAS - 15, CY_CTRL, VX_MAS + 15, CY_CTRL, 3, TINTA);
    trazo(VX_MAS, CY_CTRL - 15, VX_MAS, CY_CTRL + 15, 3, TINTA);
    int v = e->ok ? e->vol : 0;
    int xm = V0 + (V1 - V0) * v / 100;
    pildora(V0, CY_CTRL - 2, V1 - V0, 4, TINTA);
    if (xm - V0 >= 12) pildora(V0, CY_CTRL - 6, xm - V0, 12, TINTA);
    circulo(xm, CY_CTRL, 26, FONDO);
    aro(xm, CY_CTRL, 26, 3, TINTA);
    char pct[24];
    snprintf(pct, sizeof pct, "Vol %d %%", v);
    int wp = ancho(LC, pct), xp = xm - wp / 2;
    if (xp < V0 - 20) xp = V0 - 20;
    if (xp + wp > MD) xp = MD - wp;
    texto(xp, CY_CTRL - 70, LC, pct, TINTA, 0);
    refrescar(x, y, w, h, 0);
    anotar(y, y + h);
}

/* compone toda la zona (iconos + KAP) y la refresca limpia */
static void componer(const Estado *e, const Iconos *s) {
    detectar_tema();
    dibujar_iconos(s);
    rect(0, Y_SEP + 2, AN, ZY1 - Y_SEP - 2, FONDO);
    zona_linea1(e);
    zona_progreso(e);
    zona_controles(e);
    zona_volumen(e);
    refrescar(0, ZY0, AN, ZH, 1);
    anotar(ZY0, ZY1);
}

/* ================================================================== */
/* Táctil, eatTapMode y fakeTap                                         */
/* ================================================================== */

static int tfd = -1;
static int tx_min, tx_max, ty_min, ty_max, t_sx, t_sy, t_abajo, t_x0, t_y0, t_tiene0;

static void abrir_tactil(void) {
    for (int i = 0; i < 16 && tfd < 0; i++) {
        char ruta[32];
        snprintf(ruta, sizeof ruta, "/dev/input/event%d", i);
        int fd = open(ruta, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long bits[(ABS_MAX + 1 + 8 * sizeof(long) - 1) / (8 * sizeof(long))];
        memset(bits, 0, sizeof bits);
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof bits), bits);
        if ((bits[ABS_MT_POSITION_X / (8 * sizeof(long))] >> (ABS_MT_POSITION_X % (8 * sizeof(long)))) & 1) {
            struct input_absinfo ax, ay;
            if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0) { tx_min = ax.minimum; tx_max = ax.maximum; }
            if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0) { ty_min = ay.minimum; ty_max = ay.maximum; }
            tfd = fd; /* sin EVIOCGRAB: winmgr ya se come los toques (eatTapMode) */
        } else close(fd);
    }
}

static int escalar(int v, int mn, int mx, int tam) {
    if (mx <= mn || mx == tam - 1) return v;
    return (int)((long)(v - mn) * tam / (mx - mn + 1));
}

static void vaciar_tactil(void) {
    struct input_event ev;
    if (tfd >= 0) while (read(tfd, &ev, sizeof ev) == sizeof ev) {}
    t_abajo = 0;
}

/* lee el táctil; devuelve 1 al soltar, con el punto de inicio (x0,y0) y el final (x1,y1) */
static int leer_toque(int *x0, int *y0, int *x1, int *y1) {
    struct input_event ev;
    int fin = 0;
    while (read(tfd, &ev, sizeof ev) == sizeof ev) {
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_MT_POSITION_X || ev.code == ABS_X) t_sx = ev.value;
            else if (ev.code == ABS_MT_POSITION_Y || ev.code == ABS_Y) t_sy = ev.value;
            else if (ev.code == ABS_MT_TRACKING_ID) {
                if (ev.value >= 0) { t_abajo = 1; t_tiene0 = 0; }
                else if (t_abajo) { t_abajo = 0; fin = 1; }
            }
        } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
            if (ev.value == 1) { t_abajo = 1; t_tiene0 = 0; }
            else if (t_abajo) { t_abajo = 0; fin = 1; }
        } else if (ev.type == EV_SYN && t_abajo && !t_tiene0) {
            t_x0 = t_sx; t_y0 = t_sy; t_tiene0 = 1;
        }
        if (fin) break;
    }
    if (!fin) return 0;
    if (!t_tiene0) { t_x0 = t_sx; t_y0 = t_sy; }
    *x0 = escalar(t_x0, tx_min, tx_max, AN);
    *y0 = escalar(t_y0, ty_min, ty_max, AL);
    *x1 = escalar(t_sx, tx_min, tx_max, AN);
    *y1 = escalar(t_sy, ty_min, ty_max, AL);
    return 1;
}

static int comiendo = 0;
static void comer_toques(int si) {
    char o[96];
    snprintf(o, sizeof o, "lipc-set-prop com.lab126.winmgr eatTapMode %d >/dev/null 2>&1", si ? 1 : 0);
    if (system(o)) {}
    comiendo = si;
}

static void toque_falso(int x, int y) {
    char o[160];
    snprintf(o, sizeof o,
             "lipc-set-prop com.lab126.winmgr fakeTap -s 1:%d:%d:1 >/dev/null 2>&1;"
             "lipc-set-prop com.lab126.winmgr fakeTap -s 1:%d:%d:0 >/dev/null 2>&1", x, y, x, y);
    if (system(o)) {}
}

/* ¿la ventana del menú sigue a la vista? (por si se cerró sin avisar en el registro) */
static int menu_visible(void) {
    FILE *p = popen("DISPLAY=:0 xwininfo -root -children 2>/dev/null | grep QuickSettingsWindow", "r");
    if (!p) return 1;
    char l[1024];
    int vis = 0, hay = 0;
    while (fgets(l, sizeof l, p)) { hay = 1; if (strstr(l, "IsViewable")) vis = 1; }
    pclose(p);
    return hay ? vis : 1; /* si no se pudo mirar, no lo damos por cerrado */
}

/* ================================================================== */
/* Registro del sistema                                                 */
/* ================================================================== */

static int reg = -1, ino = -1, vigia = -1;
static off_t reg_pos;
static ino_t reg_inodo;
static char reg_linea[1024];
static int reg_nl;

/* El sistema rota el registro (lo renombra a messages.0 y crea otro): hay que seguir al nuevo. */
static void abrir_registro_archivo(int desde_el_final) {
    if (reg >= 0) close(reg);
    reg = open(REGISTRO, O_RDONLY | O_CLOEXEC);
    struct stat st;
    reg_inodo = reg >= 0 && fstat(reg, &st) == 0 ? st.st_ino : 0;
    reg_pos = reg >= 0 && desde_el_final ? lseek(reg, 0, SEEK_END) : 0;
    if (ino >= 0) {
        if (vigia >= 0) inotify_rm_watch(ino, vigia);
        vigia = inotify_add_watch(ino, REGISTRO, IN_MODIFY | IN_MOVE_SELF | IN_DELETE_SELF);
    }
}

static void abrir_registro(void) {
    ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    abrir_registro_archivo(1);
}

static int leer_lineas(void) {
    char buf[8192];
    ssize_t n;
    int r = 0;
    if (reg < 0) return 0;
    lseek(reg, reg_pos, SEEK_SET);
    while ((n = read(reg, buf, sizeof buf)) > 0) {
        reg_pos += n;
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] != '\n') { if (reg_nl < (int)sizeof reg_linea - 1) reg_linea[reg_nl++] = buf[i]; continue; }
            reg_linea[reg_nl] = 0;
            reg_nl = 0;
            if (strstr(reg_linea, "Starting Task: 'onQuickSettingsOpen")) r = 1;
            else if (strstr(reg_linea, "Starting Task: 'onQuickSettingsClose")) r = -1;
        }
    }
    return r;
}

/* lee lo nuevo del registro: +1 si se abrió el menú, -1 si se cerró, 0 nada (gana lo último) */
static int leer_registro(void) {
    char ev[4096];
    while (read(ino, ev, sizeof ev) > 0) {}
    int r = leer_lineas();
    struct stat st;
    if (stat(REGISTRO, &st) != 0 || st.st_ino != reg_inodo || reg < 0) {
        /* rotó: lo que quedaba del viejo ya se leyó; seguir con el nuevo desde el principio */
        abrir_registro_archivo(0);
        int r2 = leer_lineas();
        if (r2) r = r2;
    } else if (st.st_size < reg_pos) {
        reg_pos = 0; /* truncado */
        int r2 = leer_lineas();
        if (r2) r = r2;
    }
    return r;
}

/* ================================================================== */
/* Toques sobre nuestra zona                                            */
/* ================================================================== */

static double fraccion(int x, int x0, int x1) {
    double f = (double)(x - x0) / (x1 - x0);
    return f < 0 ? 0 : f > 1 ? 1 : f;
}

/* devuelve 1 si hay que volver a pedir el estado a kapd, 2 si se tocó un icono */
static int tocar_kap(int x, int y, const Estado *e) {
    char o[48];
    if (y < Y_SEP) { /* fila de iconos: el toque va al icono original */
        int i = (int)(x / 214.5);
        if (i < 0) i = 0;
        if (i > 4) i = 4;
        if (i == 4) {
            /* Configuración: lo hacemos nosotros (si se toca el icono original, el menú lo marca
               encima de nuestra zona): cerrar el menú, como la flecha, y abrir los ajustes */
            toque_falso(536, 1262);
            if (system("(usleep 300000; lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.settings)"
                       " </dev/null >/dev/null 2>&1 &")) {}
            return 0;
        }
        toque_falso(ORIG_X[i], ORIG_Y[i]);
        return 2;
    }
    if (abs(y - Y_PROG) < 34) {
        if (e->ok && strcmp(e->mode, "radio") && *e->path && e->dur > 0) {
            int x0 = MX + 72, x1 = MD - 90;
            snprintf(o, sizeof o, "seek %ld", (long)(fraccion(x, x0, x1) * e->dur));
            orden(o);
            return 1;
        }
        return 0;
    }
    if (abs(y - CY_CTRL) < 64) {
        if (x < BX_SIG + 70) {
            int b = x < (BX_ANT + BX_TOG) / 2 ? 1 : x < (BX_TOG + BX_SIG) / 2 ? 2 : 3;
            zona_controles_p(e, b); /* que se vea el toque al instante */
            orden(b == 1 ? "prev" : b == 2 ? "toggle" : "next");
            return 3;
        }
        if (x > VX_MENOS - 50) {
            int v;
            if (x < V0 - 6) v = e->vol / 10 * 10 - (e->vol % 10 ? 0 : 10);
            else if (x > V1 + 10) v = e->vol / 10 * 10 + 10;
            else v = (int)(fraccion(x, V0, V1) * 10 + 0.5) * 10;
            v = v < 0 ? 0 : v > 100 ? 100 : v;
            snprintf(o, sizeof o, "vol %d", v);
            Estado prev = *e;
            prev.vol = v;
            zona_volumen(&prev); /* mover la perilla ya, sin esperar a kapd */
            orden(o);
            return 1;
        }
    }
    return 0;
}

/* ================================================================== */

static volatile sig_atomic_t terminar = 0;
static void al_senal(int s) { (void)s; terminar = 1; }

static long ahora_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000;
}

static void registrar(const char *s) {
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    fprintf(stderr, "%02d:%02d:%02d %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, s);
}

/* El último estado conocido de los iconos: se pinta con él al abrir (leerlo por LIPC tarda
   unos 300 ms) y enseguida se corrige si cambió. */
static Iconos ico_guardado;

/* El menú está abierto: componemos y atendemos hasta que se cierre. t_aviso: cuándo lo vimos. */
static void sesion(long t_aviso) {
    long t0 = ahora_ms();
    Estado e, antes;
    Iconos ico = ico_guardado, ico2;
    for (int k = 0; k < 8 && !menu_presente(); k++) usleep(75000); /* puede estar dibujándose */
    if (!menu_presente()) { registrar("aviso de menú abierto, pero no está en pantalla"); return; }
    leer_idioma();
    leer_estado(&e);
    componer(&e, &ico);
    long t_pintado = ahora_ms();
    comer_toques(1);
    vaciar_tactil();
    antes = e;
    char m[128];
    snprintf(m, sizeof m, "menú abierto: pintado %ld ms tras el aviso (componer %ld ms)%s", t_pintado - t_aviso,
             t_pintado - t0, oscuro ? " (modo oscuro)" : "");
    registrar(m);
    leer_iconos(&ico2);
    if (!iconos_iguales(&ico, &ico2)) {
        ico = ico2;
        dibujar_iconos(&ico);
        refrescar(0, ZY0, AN, Y_SEP + 2 - ZY0, 1);
        anotar(ZY0, Y_SEP + 2);
        registrar("iconos al día");
    }

    long prox_estado = ahora_ms() + 1000, prox_mirar = ahora_ms() + 250, prox_visible = ahora_ms() + 3000;
    long prox_iconos = ahora_ms() + 3000, rapido_hasta = 0; /* tras tocar un icono, mirar seguido */
    while (!terminar) {
        struct pollfd p[2] = { { tfd, POLLIN, 0 }, { ino, POLLIN, 0 } };
        poll(p, 2, ahora_ms() < rapido_hasta ? 60 : 250);
        if (p[1].revents & POLLIN) {
            if (leer_registro() < 0) { registrar("menú cerrado"); break; }
        }
        int pedir_ya = 0, soltar_boton = 0;
        int x0, y0, x1, y1;
        if (tfd >= 0 && (p[0].revents & POLLIN) && leer_toque(&x0, &y0, &x1, &y1)) {
            int dx = x1 - x0, dy = y1 - y0;
            if (dy < -150 && abs(dy) > abs(dx)) {
                toque_falso(536, 1262); /* deslizar hacia arriba: cerrar, como la flecha */
            } else if (y0 >= ZY0 && y0 < ZY1 && y1 >= ZY0 - 40 && y1 < ZY1 + 40) {
                int r = tocar_kap(x1, y1 < ZY0 ? ZY0 : y1 >= ZY1 ? ZY1 - 1 : y1, &e);
                if (r == 2) { rapido_hasta = ahora_ms() + 4000; prox_iconos = ahora_ms() + 600; }
                else if (r == 3) { pedir_ya = 1; soltar_boton = 1; }
                else pedir_ya = r;
                prox_mirar = ahora_ms() + 60; /* el menú marca el icono tocado */
            } else {
                toque_falso(x1, y1); /* brillo, volumen, flecha, fuera del menú… */
            }
        }
        long ya = ahora_ms();
        if (ya >= prox_mirar) {
            int n = repintado();
            if (n > 0) {
                /* antes de pintar encima: ¿se está cerrando el menú? */
                if (leer_registro() < 0) { registrar("menú cerrado"); break; }
                if (!menu_presente()) { registrar("el menú ya no está en pantalla: no se pinta"); break; }
                if (n > 20000 && !menu_visible()) { registrar("menú ya no visible"); break; }
                usleep(40000); /* que termine de pintar */
                leer_iconos(&ico);
                componer(&e, &ico);
                snprintf(m, sizeof m, "el menú repintó %d px: recompuesto", n);
                registrar(m);
            }
            prox_mirar = ya + (ya < rapido_hasta ? 60 : 250); /* tras tocar un icono, mirar seguido */
        }
        if (ya >= prox_iconos) {
            leer_iconos(&ico2);
            if (!iconos_iguales(&ico, &ico2) && menu_presente()) {
                ico = ico2;
                dibujar_iconos(&ico);
                refrescar(0, ZY0, AN, Y_SEP + 2 - ZY0, 1);
                anotar(ZY0, Y_SEP + 2);
                registrar("iconos al día");
            }
            prox_iconos = ahora_ms() + (ahora_ms() < rapido_hasta ? 700 : 3000);
        }
        if (ya >= prox_visible) {
            if (leer_registro() < 0) { registrar("menú cerrado"); break; }
            if (!menu_visible()) { registrar("menú ya no visible"); break; }
            prox_visible = ya + 3000;
        }
        if (pedir_ya || ya >= prox_estado) {
            if (pedir_ya) usleep(soltar_boton ? 300000 : 150000); /* que el botón pulsado alcance a verse */
            if (!menu_presente()) { registrar("el menú ya no está en pantalla: no se pinta"); break; }
            if (repintado() > 0) prox_mirar = 0; /* lo del menú primero */
            leer_estado(&e);
            char t1[512], t2[512];
            nombre_cancion(&e, t1, sizeof t1);
            nombre_cancion(&antes, t2, sizeof t2);
            if (e.ok != antes.ok || strcmp(t1, t2) || e.index != antes.index || e.count != antes.count ||
                strcmp(e.mode, antes.mode))
                zona_linea1(&e);
            if (e.ok != antes.ok || (long)e.pos != (long)antes.pos || (long)e.dur != (long)antes.dur ||
                strcmp(t1, t2) || strcmp(e.state, antes.state) || e.sin_bt != antes.sin_bt)
                zona_progreso(&e);
            if (soltar_boton || sonando(&e) != sonando(&antes)) zona_controles(&e);
            if (e.vol != antes.vol || e.ok != antes.ok) zona_volumen(&e);
            antes = e;
            prox_estado = ahora_ms() + 1000;
        }
    }
    comer_toques(0);
    ico_guardado = ico;
}

int main(int argc, char **argv) {
    const char *volcar = getenv("KAPMENU_VOLCAR");
    if (volcar) {
        /* revisar el diseño sin tocar la pantalla: compone sobre una captura del menú abierto */
        if (argc < 2) { fprintf(stderr, "uso: KAPMENU_VOLCAR=salida %s captura.raw\n", argv[0]); return 2; }
        fb = pantalla = malloc((size_t)PASO * AL);
        FILE *f = fopen(argv[1], "rb");
        if (!fb || !f || fread(fb, 1, (size_t)PASO * AL, f) != (size_t)PASO * AL) { fprintf(stderr, "captura ilegible\n"); return 1; }
        fclose(f);
        Estado e;
        Iconos ico;
        leer_idioma();
        if (getenv("KAPMENU_IDIOMA")) es_kap = es_kindle = !strcmp(getenv("KAPMENU_IDIOMA"), "es");
        leer_estado(&e);
        leer_iconos(&ico);
        componer(&e, &ico);
        f = fopen(volcar, "wb");
        if (!f) return 1;
        fwrite(fb, 1, (size_t)PASO * AL, f);
        fclose(f);
        return 0;
    }

    signal(SIGTERM, al_senal);
    signal(SIGINT, al_senal);
    signal(SIGHUP, al_senal);
    signal(SIGPIPE, SIG_IGN);
    if (abrir_fb() < 0) return 1;
    abrir_tactil();
    abrir_registro();
    if (reg < 0 || ino < 0) { perror(REGISTRO); return 1; }
    comer_toques(0); /* por si quedó puesto de una vez anterior */
    leer_iconos(&ico_guardado);
    int retardo = getenv("KAPMENU_RETARDO") ? atoi(getenv("KAPMENU_RETARDO")) : 200;
    registrar("kap-menu: esperando el menú desplegable");

    while (!terminar) {
        struct pollfd p = { ino, POLLIN, 0 };
        poll(&p, 1, 2000); /* con tope: así se nota también una rotación sin eventos */
        if (leer_registro() > 0) {
            long t_aviso = ahora_ms();
            usleep(retardo * 1000); /* que el menú termine de dibujarse */
            /* si en ese rato ya se cerró, no pintar */
            if (leer_registro() < 0) continue;
            sesion(t_aviso);
        }
    }
    if (comiendo) comer_toques(0);
    registrar("kap-menu: fin");
    return 0;
}
