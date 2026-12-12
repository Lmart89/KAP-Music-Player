/* KAP nativo: las portadas de los álbumes, como kap_portada.lua de la app.

   Una canción tiene portada si el MP3 la trae dentro (etiqueta ID3v2: el marco APIC, o PIC en la
   versión 2.2) o si en su carpeta hay una imagen como cover.jpg, folder.jpg o front.png. La de un
   álbum (una carpeta) es esa imagen de la carpeta o, si no hay, la que traiga una de sus canciones.

   La imagen (JPEG con TJpgDec, PNG con LodePNG; los dos vienen con LVGL) se pasa a grises y se
   ajusta a un cuadrado de lado × lado, sin deformarla y con blanco alrededor. Se guarda en
   portadas/ (bytes en gris, sin cabecera) y la próxima vez se lee de ahí, que es mucho más rápido.
   TJpgDec no lee JPEG progresivos: esas canciones se quedan sin portada.

   Se activan en More («Album covers»); el ajuste va en kap_nativo.cfg. */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "kap_comun.h"
#include "src/libs/lodepng/lodepng.h"
#include "src/libs/tjpgd/tjpgd.h"

#define CFG "kap_nativo.cfg"
#define CACHE "portadas"
#define LOGOS "/mnt/us/kap/logos"   /* los logos de las emisoras (los pone el usuario) */
#define MAX_ETIQUETA (16 * 1024 * 1024)

/* ------------------------------------------------------------------ */
/* El ajuste                                                           */
/* ------------------------------------------------------------------ */

static int activas = -1;

int portadas_activas(void) {
    if (activas < 0) {
        activas = 0;
        FILE *f = fopen(CFG, "r");
        if (f) {
            char l[128];
            while (fgets(l, sizeof l, f))
                if (!strncmp(l, "portadas=", 9)) activas = atoi(l + 9) != 0;
            fclose(f);
        }
    }
    return activas;
}

void portadas_cambiar(void) {
    activas = !portadas_activas();
    FILE *f = fopen(CFG, "w");
    if (f) {
        fprintf(f, "portadas=%d\n", activas);
        fclose(f);
    }
}

/* ------------------------------------------------------------------ */
/* ID3v2: la imagen que trae el MP3                                    */
/* ------------------------------------------------------------------ */

static uint32_t syncsafe(const uint8_t *p) {
    return (uint32_t)(p[0] & 0x7f) << 21 | (uint32_t)(p[1] & 0x7f) << 14 | (uint32_t)(p[2] & 0x7f) << 7 | (p[3] & 0x7f);
}

static uint32_t be(const uint8_t *p, int n) {
    uint32_t v = 0;
    for (int k = 0; k < n; k++) v = v << 8 | p[k];
    return v;
}

/* Quita la «des-sincronización» (cada FF 00 vuelve a ser FF); devuelve el largo nuevo */
static size_t resincronizar(uint8_t *s, size_t n) {
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        s[j++] = s[i];
        if (s[i] == 0xff && i + 1 < n && s[i + 1] == 0) i++;
    }
    return j;
}

/* Salta un texto terminado en cero según la codificación (1 y 2 son UTF-16) */
static size_t saltar_texto(const uint8_t *s, size_t i, size_t n, int enc) {
    if (enc == 1 || enc == 2) {
        for (; i + 1 < n; i += 2)
            if (!s[i] && !s[i + 1]) return i + 2;
        return 0;
    }
    for (; i < n; i++)
        if (!s[i]) return i + 1;
    return 0;
}

/* La imagen de un marco APIC / PIC: devuelve dónde empieza dentro de d (0 = nada) y su tipo */
static size_t imagen_de_marco(const uint8_t *d, size_t n, int v22, int *tipo) {
    if (n < 4) return 0;
    int enc = d[0];
    size_t i;
    if (v22) i = 4;
    else {
        i = 1;
        while (i < n && d[i]) i++;
        if (i >= n) return 0;
        i++;
    }
    if (i >= n) return 0;
    *tipo = d[i];
    i = saltar_texto(d, i + 1, n, enc);
    return i && i < n ? i : 0;
}

/* Los bytes de la portada que trae el MP3 (malloc; prefiere la delantera, tipo 3), o NULL */
static uint8_t *de_mp3(const char *ruta, size_t *largo) {
    FILE *f = fopen(ruta, "rb");
    if (!f) return NULL;
    uint8_t h[10];
    if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3)) { fclose(f); return NULL; }
    int ver = h[3], flags = h[5];
    uint32_t tam = syncsafe(h + 6);
    if (ver < 2 || ver > 4 || !tam || tam > MAX_ETIQUETA) { fclose(f); return NULL; }
    uint8_t *tag = malloc(tam);
    if (!tag || fread(tag, 1, tam, f) != tam) { free(tag); fclose(f); return NULL; }
    fclose(f);
    size_t n = tam;
    int unsync = flags & 0x80;
    if (unsync && ver < 4) n = resincronizar(tag, n);
    size_t pos = 0;
    if ((flags & 0x40) && ver >= 3 && n >= 4) pos = ver == 3 ? 4 + be(tag, 4) : syncsafe(tag);
    int v22 = ver == 2;
    size_t hl = v22 ? 6 : 10;
    uint8_t *mejor = NULL;
    size_t mejor_n = 0;
    int mejor_delantera = 0;
    while (pos + hl <= n) {
        uint8_t *m = tag + pos;
        int ok = 1;
        for (int k = 0; k < (v22 ? 3 : 4); k++)
            if (!((m[k] >= 'A' && m[k] <= 'Z') || (m[k] >= '0' && m[k] <= '9'))) ok = 0;
        if (!ok) break; /* relleno */
        size_t ft = v22 ? be(m + 3, 3) : ver == 4 ? syncsafe(m + 4) : be(m + 4, 4);
        if (!ft || pos + hl + ft > n) break;
        if (!memcmp(m, v22 ? "PIC" : "APIC", v22 ? 3 : 4)) {
            uint8_t *d = m + hl;
            size_t dn = ft;
            if (ver == 4) {
                int ff = m[9];
                if ((ff & 0x01) && dn > 4) { d += 4; dn -= 4; }
                if ((ff & 0x02) || unsync) dn = resincronizar(d, dn);
            }
            int tipo = 0;
            size_t ini = imagen_de_marco(d, dn, v22, &tipo);
            if (ini && dn - ini > 16 && (!mejor || (tipo == 3 && !mejor_delantera))) {
                mejor = d + ini;
                mejor_n = dn - ini;
                mejor_delantera = tipo == 3;
            }
        }
        pos += hl + ft;
    }
    uint8_t *r = NULL;
    if (mejor) {
        r = malloc(mejor_n);
        if (r) { memcpy(r, mejor, mejor_n); *largo = mejor_n; }
    }
    free(tag);
    return r;
}

/* ------------------------------------------------------------------ */
/* La imagen de la carpeta                                             */
/* ------------------------------------------------------------------ */

static const char *NOMBRES[] = {"cover", "folder", "front", "album", "albumart", "albumartsmall", "thumb"};

static int de_carpeta(const char *dir, char *ruta, size_t n) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    int rango = 99;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *nom = e->d_name;
        if (nom[0] == '.') continue;
        const char *punto = strrchr(nom, '.');
        if (!punto || (strcasecmp(punto, ".jpg") && strcasecmp(punto, ".jpeg") && strcasecmp(punto, ".png"))) continue;
        size_t base = (size_t)(punto - nom);
        for (int k = 0; k < 7 && k < rango; k++) {
            size_t l = strlen(NOMBRES[k]);
            if (base >= l && !strncasecmp(nom, NOMBRES[k], l) &&
                (base == l || strchr(" _-.", nom[l]))) {
                snprintf(ruta, n, "%s/%s", dir, nom);
                rango = k;
            }
        }
    }
    closedir(d);
    return rango < 99;
}

static uint8_t *leer_todo(const char *ruta, size_t *n) {
    FILE *f = fopen(ruta, "rb"); /* (sin el aviso de leer_archivo si no existe) */
    if (!f) return NULL;
    fclose(f);
    return leer_archivo(ruta, n);
}

/* ------------------------------------------------------------------ */
/* Decodificar y ajustar al cuadrado                                   */
/* ------------------------------------------------------------------ */

typedef struct {
    const uint8_t *datos;
    size_t n, pos;
    int w, h, lado, ox, oy, fw, fh;
    uint32_t *suma;
    uint16_t *cuenta;
} Ajuste;

/* Un píxel de la imagen (x,y de w×h) va a la casilla que le toca del cuadrado */
static inline void sumar(Ajuste *a, int x, int y, int gris) {
    int tx = a->ox + x * a->fw / a->w, ty = a->oy + y * a->fh / a->h;
    size_t i = (size_t)ty * a->lado + tx;
    a->suma[i] += gris;
    a->cuenta[i]++;
}

static int preparar(Ajuste *a, int w, int h, int lado) {
    a->w = w;
    a->h = h;
    a->lado = lado;
    if (w >= h) { a->fw = lado; a->fh = h * lado / w; }
    else { a->fh = lado; a->fw = w * lado / h; }
    if (a->fw < 1) a->fw = 1;
    if (a->fh < 1) a->fh = 1;
    a->ox = (lado - a->fw) / 2;
    a->oy = (lado - a->fh) / 2;
    a->suma = calloc((size_t)lado * lado, sizeof *a->suma);
    a->cuenta = calloc((size_t)lado * lado, sizeof *a->cuenta);
    return a->suma && a->cuenta;
}

static uint8_t *terminar(Ajuste *a) {
    uint8_t *g = malloc((size_t)a->lado * a->lado);
    if (g)
        for (size_t i = 0; i < (size_t)a->lado * a->lado; i++)
            g[i] = a->cuenta[i] ? (uint8_t)(a->suma[i] / a->cuenta[i]) : 0xff;
    free(a->suma);
    free(a->cuenta);
    return g;
}

static size_t jpg_leer(JDEC *jd, uint8_t *buf, size_t n) {
    Ajuste *a = jd->device;
    if (n > a->n - a->pos) n = a->n - a->pos;
    if (buf) memcpy(buf, a->datos + a->pos, n);
    a->pos += n;
    return n;
}

static int jpg_salida(JDEC *jd, void *bitmap, JRECT *r) {
    Ajuste *a = jd->device;
    const uint8_t *p = bitmap; /* RGB888 */
    for (int y = r->top; y <= r->bottom; y++)
        for (int x = r->left; x <= r->right; x++, p += 3)
            sumar(a, x, y, (p[0] * 77 + p[1] * 150 + p[2] * 29) >> 8);
    return 1;
}

static uint8_t *cuadrado(const uint8_t *datos, size_t n, int lado) {
    Ajuste a = {.datos = datos, .n = n};
    if (n > 3 && datos[0] == 0xff && datos[1] == 0xd8) {
        static uint8_t pool[16384];
        JDEC jd;
        if (jd_prepare(&jd, jpg_leer, pool, sizeof pool, &a) != JDR_OK) return NULL;
        if (!preparar(&a, jd.width, jd.height, lado)) { free(a.suma); free(a.cuenta); return NULL; }
        if (jd_decomp(&jd, jpg_salida, 0) != JDR_OK) { free(a.suma); free(a.cuenta); return NULL; }
        return terminar(&a);
    }
    if (n > 8 && !memcmp(datos, "\x89PNG", 4)) {
        /* El LodePNG de LVGL está retocado: no da píxeles sino un lv_draw_buf_t en ARGB8888
           (4 bytes por píxel, alfa el cuarto). Con alfa, sobre blanco: los logos con fondo
           transparente no salen negros. R y B pesan igual, así da igual en qué orden vengan. */
        unsigned char *sal = NULL;
        unsigned w, h;
        if (lodepng_decode_memory(&sal, &w, &h, datos, n, LCT_RGBA, 8) || !sal) return NULL;
        lv_draw_buf_t *db = (lv_draw_buf_t *)sal;
        if (!preparar(&a, (int)w, (int)h, lado)) { free(a.suma); free(a.cuenta); lv_draw_buf_destroy(db); return NULL; }
        for (unsigned y = 0; y < h; y++) {
            const uint8_t *p = db->data + (size_t)y * db->header.stride;
            for (unsigned x = 0; x < w; x++, p += 4) {
                int g = ((p[0] + p[2]) * 53 + p[1] * 150) >> 8;
                sumar(&a, (int)x, (int)y, (g * p[3] + 255 * (255 - p[3])) / 255);
            }
        }
        lv_draw_buf_destroy(db);
        return terminar(&a);
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Caché: en memoria y en disco                                        */
/* ------------------------------------------------------------------ */

#define EN_MEMORIA 24
typedef struct { char clave[1100]; int lado; lv_image_dsc_t img; int vacia; } Guardada;
static Guardada mem[EN_MEMORIA];
static int mem_sig;

static uint32_t hash(const char *s) {
    uint32_t h = 5381;
    while (*s) h = h * 33 + (uint8_t)*s++;
    return h;
}

static const lv_image_dsc_t *guardar(const char *clave, int lado, uint8_t *gris) {
    Guardada *g = &mem[mem_sig];
    mem_sig = (mem_sig + 1) % EN_MEMORIA;
    if (g->img.data) free((void *)g->img.data);
    memset(g, 0, sizeof *g);
    snprintf(g->clave, sizeof g->clave, "%s", clave);
    g->lado = lado;
    g->vacia = !gris;
    if (gris) {
        g->img.header.magic = LV_IMAGE_HEADER_MAGIC;
        g->img.header.cf = LV_COLOR_FORMAT_L8;
        g->img.header.w = (uint32_t)lado;
        g->img.header.h = (uint32_t)lado;
        g->img.header.stride = (uint32_t)lado;
        g->img.data = gris;
        g->img.data_size = (uint32_t)lado * lado;
    }
    return gris ? &g->img : NULL;
}

/* La imagen de una fuente (clave que cambia si cambia la imagen); leer() da sus bytes */
static const lv_image_dsc_t *imagen(const char *clave, int lado, uint8_t *(*leer)(const char *, size_t *),
                                   const char *de) {
    for (int i = 0; i < EN_MEMORIA; i++)
        if (mem[i].lado == lado && !strcmp(mem[i].clave, clave)) return mem[i].vacia ? NULL : &mem[i].img;
    char archivo[64];
    snprintf(archivo, sizeof archivo, CACHE "/%08x_%d.gris", (unsigned)hash(clave), lado);
    size_t n = 0;
    uint8_t *gris = leer_todo(archivo, &n);
    if (gris && n != (size_t)lado * lado) { free(gris); gris = NULL; }
    if (!gris) {
        uint8_t *datos = leer(de, &n);
        if (datos) {
            gris = cuadrado(datos, n, lado);
            free(datos);
        }
        if (gris) {
            mkdir(CACHE, 0755);
            FILE *f = fopen(archivo, "wb");
            if (f) { fwrite(gris, 1, (size_t)lado * lado, f); fclose(f); }
        }
    }
    return guardar(clave, lado, gris);
}

static void clave_de(const char *ruta, char *b, size_t n) {
    struct stat s;
    long long t = stat(ruta, &s) ? 0 : (long long)s.st_size;
    snprintf(b, n, "%s|%lld", ruta, t);
}

const lv_image_dsc_t *portada_cancion(const char *ruta, int lado) {
    if (!ruta || !*ruta) return NULL;
    char clave[1100];
    clave_de(ruta, clave, sizeof clave);
    const lv_image_dsc_t *i = imagen(clave, lado, de_mp3, ruta);
    if (i) return i;
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", ruta);
    char *b = strrchr(dir, '/');
    if (!b) return NULL;
    *b = 0;
    return portada_carpeta(dir, lado, 0);
}

/* El logo de una emisora: una imagen en logos/ con el nombre de la emisora (sin fijarse en
   mayúsculas, espacios ni signos: «BBN Radio Español» casa con bbn-radio-espanol.png o
   «BBN Radio Español.jpg»). Las letras con tilde valen como la letra sola (ñ = n, é = e). */
static void normalizar(const char *s, char *b, size_t n) {
    /* U+00C0..U+00FF (en UTF-8: C3 80..C3 BF) → su letra sin tilde; «.» = se ignora */
    static const char latin1[] = "aaaaaaaceeeeiiii.nooooo.ouuuuy..aaaaaaaceeeeiiii.nooooo.ouuuuy.y";
    size_t k = 0;
    for (; *s && k + 1 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == 0xC3 && (unsigned char)s[1] >= 0x80 && (unsigned char)s[1] <= 0xBF) {
            char l = latin1[(unsigned char)s[1] - 0x80];
            if (l != '.') b[k++] = l;
            s++;
        } else if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')) b[k++] = (char)c;
        else if (c >= 'A' && c <= 'Z') b[k++] = (char)(c - 'A' + 'a');
    }
    b[k] = 0;
}

const lv_image_dsc_t *portada_emisora(const char *nombre, int lado) {
    if (!nombre || !*nombre) return NULL;
    char quiero[200], tiene[300], img[600], clave[700];
    normalizar(nombre, quiero, sizeof quiero);
    if (!*quiero) return NULL;
    DIR *d = opendir(LOGOS);
    if (!d) return NULL;
    struct dirent *e;
    int hallado = 0;
    while (!hallado && (e = readdir(d))) {
        const char *punto = strrchr(e->d_name, '.');
        if (e->d_name[0] == '.' || !punto ||
            (strcasecmp(punto, ".jpg") && strcasecmp(punto, ".jpeg") && strcasecmp(punto, ".png"))) continue;
        char base[300];
        snprintf(base, sizeof base, "%.*s", (int)(punto - e->d_name), e->d_name);
        normalizar(base, tiene, sizeof tiene);
        if (!strcmp(tiene, quiero)) {
            snprintf(img, sizeof img, LOGOS "/%s", e->d_name);
            hallado = 1;
        }
    }
    closedir(d);
    if (!hallado) return NULL;
    clave_de(img, clave, sizeof clave);
    return imagen(clave, lado, leer_todo, img);
}

/* La de una carpeta: su imagen o (con_canciones) la de una de sus primeras canciones */
const lv_image_dsc_t *portada_carpeta(const char *dir, int lado, int con_canciones) {
    char img[1100], clave[1200];
    if (de_carpeta(dir, img, sizeof img)) {
        clave_de(img, clave, sizeof clave);
        return imagen(clave, lado, leer_todo, img);
    }
    if (!con_canciones) return NULL;
    DIR *d = opendir(dir);
    if (!d) return NULL;
    struct dirent *e;
    int vistas = 0;
    const lv_image_dsc_t *r = NULL;
    while (!r && vistas < 3 && (e = readdir(d))) {
        size_t k = strlen(e->d_name);
        if (e->d_name[0] == '.' || k < 5 || strcasecmp(e->d_name + k - 4, ".mp3")) continue;
        char ruta[1100];
        snprintf(ruta, sizeof ruta, "%s/%s", dir, e->d_name);
        clave_de(ruta, clave, sizeof clave);
        r = imagen(clave, lado, de_mp3, ruta);
        vistas++;
    }
    closedir(d);
    return r;
}
