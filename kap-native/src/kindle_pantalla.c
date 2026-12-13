/*
 * Driver de pantalla de LVGL para Kindle (tinta electrónica).
 *
 * LVGL dibuja en un búfer propio de 8 bits en gris (L8, 0 = negro, 255 = blanco),
 * del tamaño de la pantalla (modo DIRECT). En cada cuadro copiamos al
 * framebuffer solo las zonas que cambiaron y, al terminar el cuadro, pedimos al
 * controlador de tinta UN refresco parcial (onda AUTO, sin destello) del
 * rectángulo que las abarca. La primera vez se hace un refresco completo GC16.
 *
 * El código del EPDC viene de la Consola (nativo/consola/consola.c):
 *  - PW2/PW3 (estructura PW2), Oasis 2/3 (Zelda), PW4/KT4 (Rex): ioctl 0x2E
 *  - K3/K4 (firmware 2.x-4.x): controlador einkfb, ioctl 0x46dd, colores invertidos
 */
#include "kindle_pantalla.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* EPDC (copiado de la Consola)                                        */
/* ------------------------------------------------------------------ */

struct mxcfb_rect { uint32_t top, left, width, height; };
struct mxcfb_alt_buffer_data {
    uint32_t phys_addr, width, height;
    struct mxcfb_rect alt_update_region;
};
struct upd_pw2 {
    struct mxcfb_rect update_region;
    uint32_t waveform_mode, update_mode, update_marker;
    uint32_t hist_bw_waveform_mode, hist_gray_waveform_mode;
    int temp;
    unsigned int flags;
    struct mxcfb_alt_buffer_data alt_buffer_data;
};
struct upd_zelda {
    struct mxcfb_rect update_region;
    uint32_t waveform_mode, update_mode, update_marker;
    int temp;
    unsigned int flags;
    int dither_mode, quant_bit;
    struct mxcfb_alt_buffer_data alt_buffer_data;
    uint32_t hist_bw_waveform_mode, hist_gray_waveform_mode;
    uint32_t ts_pxp, ts_epdc;
};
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
#define ONDA_DU 1
#define ONDA_GC16 2
#define ONDA_AUTO 257
#define TEMP_AMBIENTE 0x1000

struct update_area_t { int x1, y1, x2, y2; int which_fx; uint8_t *buffer; };
#define FBIO_EINK_UPDATE_DISPLAY_AREA 0x46dd

static int fbfd = -1;
static uint8_t *fb_mapa;     /* inicio del mmap */
static uint8_t *fb;          /* página visible */
static size_t fb_tam;
static int AN, AL, PASO;
static int variante = 0;     /* 0 sin probar, 1 pw2, 2 zelda, 3 rex, 4 einkfb, -1 ninguna */
static int invertido = 0;    /* einkfb: 0 = blanco */
static int bpp = 8;          /* 8 (PW3/PW4/K4) o 4 (K3, dos píxeles por byte) */
static uint32_t marcador = 1;
static uint8_t *copia;       /* lo que había en pantalla al abrir, para devolverlo */
static uint8_t *bufer_mem;   /* búfer de dibujo de LVGL (sin alinear) */
static int primer_cuadro = 1;  /* también lo pone kp_limpiar(): el próximo cuadro va completo */
/* Zonas cambiadas en el cuadro. Cada una se refresca por separado: si se
   juntaran en un solo rectángulo, una tecla abajo y el texto del campo arriba
   refrescarían toda la franja de pantalla entre ambos. */
#define MAX_ZONAS 16
static struct { int x0, y0, x1, y1; } zona[MAX_ZONAS];
static int n_zonas = 0;

/* Añade una zona; si toca o pisa otra (con margen de 8 px) se unen */
static void anotar_zona(int x0, int y0, int x1, int y1) {
    for (int i = 0; i < n_zonas; i++) {
        if (x0 <= zona[i].x1 + 8 && x1 + 8 >= zona[i].x0 &&
            y0 <= zona[i].y1 + 8 && y1 + 8 >= zona[i].y0) {
            if (zona[i].x0 < x0) x0 = zona[i].x0;
            if (zona[i].y0 < y0) y0 = zona[i].y0;
            if (zona[i].x1 > x1) x1 = zona[i].x1;
            if (zona[i].y1 > y1) y1 = zona[i].y1;
            zona[i] = zona[--n_zonas];   /* se quita y la unión vuelve a probarse */
            anotar_zona(x0, y0, x1, y1);
            return;
        }
    }
    if (n_zonas == MAX_ZONAS) {          /* demasiadas: se une a la última */
        int i = n_zonas - 1;
        if (zona[i].x0 < x0) x0 = zona[i].x0;
        if (zona[i].y0 < y0) y0 = zona[i].y0;
        if (zona[i].x1 > x1) x1 = zona[i].x1;
        if (zona[i].y1 > y1) y1 = zona[i].y1;
        n_zonas--;
        anotar_zona(x0, y0, x1, y1);
        return;
    }
    zona[n_zonas].x0 = x0; zona[n_zonas].y0 = y0;
    zona[n_zonas].x1 = x1; zona[n_zonas].y1 = y1;
    n_zonas++;
}

#define LLENAR_UPD(u)                                  \
    do {                                               \
        memset(&(u), 0, sizeof(u));                    \
        (u).update_region = r;                         \
        (u).waveform_mode = onda;                      \
        (u).update_mode = completo ? 1 : 0;            \
        (u).update_marker = marcador++;                \
        (u).hist_bw_waveform_mode = ONDA_DU;           \
        (u).hist_gray_waveform_mode = ONDA_GC16;       \
        (u).temp = TEMP_AMBIENTE;                      \
    } while (0)

static int enviar(int var, struct mxcfb_rect r, int completo, uint32_t onda) {
    if (var == 1) {
        struct upd_pw2 u;
        LLENAR_UPD(u);
        return ioctl(fbfd, IOW_F(0x2E, sizeof u), &u);
    } else if (var == 2) {
        struct upd_zelda u;
        LLENAR_UPD(u);
        return ioctl(fbfd, IOW_F(0x2E, sizeof u), &u);
    } else {
        struct upd_rex u;
        LLENAR_UPD(u);
        return ioctl(fbfd, IOW_F(0x2E, sizeof u), &u);
    }
}

static void refrescar(int x, int y, int w, int h, int completo) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > AN) w = AN - x;
    if (y + h > AL) h = AL - y;
    if (w <= 0 || h <= 0 || variante < 0) return;
    if (variante == 4) {
        struct update_area_t a = { x, y, x + w, y + h, completo ? 1 : 0, NULL };
        if (ioctl(fbfd, FBIO_EINK_UPDATE_DISPLAY_AREA, &a) < 0)
            fprintf(stderr, "refresco einkfb falló: %s\n", strerror(errno));
        return;
    }
    /* alinear a 8 px en horizontal */
    int x0 = x & ~7, x1 = (x + w + 7) & ~7;
    if (x1 > AN) x1 = AN;
    struct mxcfb_rect r = { (uint32_t)y, (uint32_t)x0, (uint32_t)(x1 - x0), (uint32_t)h };
#ifdef VER_ZONAS
    fprintf(stderr, "zona %d,%d %dx%d%s\n", x0, y, x1 - x0, h, completo ? " completo" : "");
#endif
    uint32_t onda = completo ? ONDA_GC16 : ONDA_AUTO;
    if (variante > 0) {
        if (enviar(variante, r, completo, onda) < 0)
            fprintf(stderr, "refresco falló: %s\n", strerror(errno));
        return;
    }
    static const char *NOMBRES[] = {"", "PW2", "Zelda", "Rex"};
    for (int v = 1; v <= 3; v++) {
        if (enviar(v, r, completo, onda) == 0) {
            variante = v;
            fprintf(stderr, "EPDC: variante %s\n", NOMBRES[v]);
            return;
        }
        fprintf(stderr, "EPDC: %s no (%s)\n", NOMBRES[v], strerror(errno));
    }
    variante = -1;
}

/* Refresco completo GC16 de toda la pantalla en el próximo cuadro. Los cuadros
   normales van en parcial AUTO, rápido pero sin limpiar del todo: tras quitar
   una capa gris (el fondo de un diálogo o de un menú) quedan tramas y velos. */
void kp_limpiar(void) {
    primer_cuadro = 1;
    lv_obj_t *scr = lv_screen_active();  /* NULL al cerrar LVGL */
    if (scr) lv_obj_invalidate(scr);     /* que haya un cuadro aunque nada cambie */
}

/* Espera a que el EPDC termine el último refresco enviado (como mucho lo que tarde la tinta,
   ~0,5 s en GC16). Para la pantalla de reposo: que nada la corte a medias ni choque con un
   refresco anterior (dejaba restos de la pantalla de antes). */
#define IOWR_F(nr, tam) ((3u << 30) | ((uint32_t)(tam) << 16) | ((uint32_t)'F' << 8) | (nr))
void kp_esperar(void) {
    if (fbfd < 0 || variante <= 0 || variante == 4 || marcador <= 1) return;
    if (variante == 1) {                 /* PW2: solo el marcador */
        uint32_t m = marcador - 1;
        ioctl(fbfd, IOW_F(0x2F, sizeof m), &m);
    } else {                             /* Zelda y Rex: marcador + prueba de choque */
        struct { uint32_t marcador, choque; } d = { marcador - 1, 0 };
        if (ioctl(fbfd, IOWR_F(0x2F, sizeof d), &d) < 0)
            fprintf(stderr, "esperar refresco: %s\n", strerror(errno));
    }
}

const char *kp_variante(void) {
    static const char *N[] = {"sin probar", "PW2", "Zelda", "Rex", "einkfb"};
    return variante < 0 ? "ninguna" : N[variante];
}

/* ------------------------------------------------------------------ */
/* LVGL                                                                */
/* ------------------------------------------------------------------ */

static void al_volcar(lv_display_t *disp, const lv_area_t *area, uint8_t *px) {
    /* Modo DIRECT: px es el búfer entero; copiamos solo las filas del área */
    uint32_t paso_lv = lv_draw_buf_width_to_stride(AN, LV_COLOR_FORMAT_L8);
    int x0 = area->x1 < 0 ? 0 : area->x1;
    int y0 = area->y1 < 0 ? 0 : area->y1;
    int x1 = area->x2 >= AN ? AN - 1 : area->x2;
    int y1 = area->y2 >= AL ? AL - 1 : area->y2;
    if (x0 <= x1 && y0 <= y1) {
        if (bpp == 4) {
            /* K3: dos píxeles por byte, el de la izquierda en el nibble alto
               (SIN PROBAR). Se amplía el área a pares de píxeles. */
            x0 &= ~1;
            if (!(x1 & 1) && x1 + 1 < AN) x1++;
            for (int y = y0; y <= y1; y++) {
                const uint8_t *o = px + (size_t)y * paso_lv;
                uint8_t *d = fb + (size_t)y * PASO;
                for (int x = x0; x <= x1; x += 2) {
                    uint8_t a = o[x] >> 4, b = (x + 1 < AN ? o[x + 1] : o[x]) >> 4;
                    if (invertido) { a ^= 0xF; b ^= 0xF; }
                    d[x / 2] = (uint8_t)(a << 4 | b);
                }
            }
        } else {
            int w = x1 - x0 + 1;
            for (int y = y0; y <= y1; y++) {
                const uint8_t *o = px + (size_t)y * paso_lv + x0;
                uint8_t *d = fb + (size_t)y * PASO + x0;
                if (invertido) for (int i = 0; i < w; i++) d[i] = 255 - o[i];
                else memcpy(d, o, w);
            }
        }
        anotar_zona(x0, y0, x1, y1);
    }
    if (lv_display_flush_is_last(disp) && n_zonas) {
        if (primer_cuadro) { refrescar(0, 0, AN, AL, 1); primer_cuadro = 0; }
        else for (int i = 0; i < n_zonas; i++)
            refrescar(zona[i].x0, zona[i].y0, zona[i].x1 - zona[i].x0 + 1, zona[i].y1 - zona[i].y0 + 1, 0);
        n_zonas = 0;
    }
    lv_display_flush_ready(disp);
}

static uint32_t reloj_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

lv_display_t *kp_crear(void) {
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    fbfd = open("/dev/fb0", O_RDWR);
    if (fbfd < 0) { perror("/dev/fb0"); return NULL; }
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &f) < 0) {
        perror("FBIOGET"); return NULL;
    }
    AN = v.xres; AL = v.yres; PASO = f.line_length;
    if (strstr(f.id, "eink")) { variante = 4; invertido = 1; }
    bpp = v.bits_per_pixel;
    /* 4 bpp solo en el einkfb (K3) */
    if (bpp != 8 && !(bpp == 4 && variante == 4)) {
        fprintf(stderr, "profundidad no soportada: %d bpp\n", bpp);
        return NULL;
    }
    if (bpp == 4) fprintf(stderr, "4 bpp: dos píxeles por byte (K3, sin probar)\n");
    fprintf(stderr, "fb id «%.16s» %dx%d paso %d yoffset %u%s\n", f.id, AN, AL, PASO,
            v.yoffset, invertido ? " (einkfb, invertido)" : "");
    fb_tam = f.smem_len;
    fb_mapa = mmap(NULL, fb_tam, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fb_mapa == MAP_FAILED) { perror("mmap"); return NULL; }
    fb = fb_mapa + (size_t)v.yoffset * PASO + v.xoffset;

    /* guardar lo que se ve para devolverlo al salir */
    copia = malloc((size_t)PASO * AL);
    if (copia) memcpy(copia, fb, (size_t)PASO * AL);

    lv_tick_set_cb(reloj_ms);
    lv_display_t *disp = lv_display_create(AN, AL);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_L8);
    uint32_t tam = lv_draw_buf_width_to_stride(AN, LV_COLOR_FORMAT_L8) * AL;
    bufer_mem = malloc(tam + LV_DRAW_BUF_ALIGN);
    if (!bufer_mem) { fprintf(stderr, "sin memoria para el búfer\n"); return NULL; }
    void *buf = lv_draw_buf_align(bufer_mem, LV_COLOR_FORMAT_L8);
    lv_display_set_buffers(disp, buf, NULL, tam, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, al_volcar);
    /* ~300 ppp en PW3/PW4, 167 en K3/K4 */
    lv_display_set_dpi(disp, AN >= 1000 ? 300 : 167);
    return disp;
}

void kp_cerrar(void) {
    if (fb && copia) {
        memcpy(fb, copia, (size_t)PASO * AL);
        refrescar(0, 0, AN, AL, 1);
    }
    free(copia); copia = NULL;
    if (fb_mapa && fb_mapa != MAP_FAILED) munmap(fb_mapa, fb_tam);
    if (fbfd >= 0) close(fbfd);
    fbfd = -1;
}

int kp_ancho(void) { return AN; }
int kp_alto(void) { return AL; }
