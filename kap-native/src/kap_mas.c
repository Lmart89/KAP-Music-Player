/* KAP nativo: «More», copiado de la app de KOReader.

   No es una pestaña: una tarjeta flotante sobre la barra de pestañas con las opciones en
   píldoras, de dos en dos y por secciones (Playback, Library, Kindle); «Exit KAP» va en negro.
   Cada píldora cierra la tarjeta y hace lo suyo; tocar fuera o ✕ la cierra. «Sleep timer» y
   «Repeat» abren una lista para elegir (con ✓ en la actual).

   Los iconos son los de la app: la fuente de símbolos de KOReader (nerdfonts/symbols.ttf).
   «Go to minute» abre un teclado de números (1:30 o solo los minutos).
   «Album covers» enciende o apaga las portadas (kap_portada.c).
   «Music folder…» abre un explorador de carpetas (desde /mnt/us) para elegir la de la música.
   «Songs over Wi-Fi» abre la pantalla del servidor web (kap_wifi.c).
   «Connectivity»: el Wi-Fi (encender, apagar, redes guardadas) y el Bluetooth (conectar los emparejados).
   «Language» elige el idioma (kap_idioma.c) y vuelve a abrir la app.
   «About KAP»: el logo, qué es, el parlante, la carpeta y los créditos. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "kap_comun.h"

static const lv_font_t *f_titulo, *f_cab, *f_pild, *f_sim, *f_opc, *f_tecla;
static void (*salir)(lv_event_t *);
static lv_obj_t *fondo;   /* lo de encima (tarjeta o lista); tocarlo fuera lo cierra */

#define S_RELOJ ""
#define S_VOLUMEN ""
#define S_REPETIR ""
#define S_ALEATORIO ""
#define S_IR ""
#define S_PARAR ""
#define S_LISTA ""
#define S_MUSICA ""
#define S_CARPETA ""
#define S_SUBIR ""
#define S_RED ""
#define S_IDIOMA ""
#define S_INFO ""
#define S_SALIR ""

static void cargar_letras(void) {
    if (f_titulo) return;
    f_titulo = letra_inter(2, 44);
    f_cab = letra_inter(2, 22);
    f_pild = letra_inter(1, 28);
    f_opc = letra_inter(0, 32);
    f_tecla = letra_inter(1, 40);
    static void *sim;
    static size_t n;
    if (!sim) sim = leer_archivo("symbols.ttf", &n);
    lv_font_t *f = sim ? lv_tiny_ttf_create_data(sim, n, U(30)) : NULL;
    f_sim = f ? f : f_pild;
}

static void cerrar(void) {
    if (fondo) { lv_obj_delete_async(fondo); fondo = NULL; }
}

static void al_fuera(lv_event_t *e) {
    if (lv_event_get_target_obj(e) == lv_event_get_current_target_obj(e)) cerrar();
}

/* Lo de encima: un fondo transparente a toda pantalla y la tarjeta abajo, sobre las pestañas */
static lv_obj_t *tarjeta(int alto) {
    cerrar();
    fondo = caja(lv_layer_top(), 0, 0, 1072, 1448);
    lv_obj_set_clickable(fondo, true);
    lv_obj_add_event_cb(fondo, al_fuera, LV_EVENT_CLICKED, NULL);
    lv_obj_t *t = caja(fondo, 32, 1278 - alto, 1008, alto);
    lv_obj_set_clickable(t, true); /* tocar la tarjeta (fuera de una píldora) no la cierra */
    lv_obj_set_style_radius(t, U(56), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(t, BLANCO, 0);
    lv_obj_set_style_border_width(t, U(3), 0);
    lv_obj_set_style_border_color(t, NEGRO, 0);
    return t;
}

static void al_x(lv_event_t *e) { (void)e; cerrar(); }

static void titulo(lv_obj_t *t, const char *txt) {
    lv_obj_t *l = texto(t, f_titulo, NEGRO, txt);
    lv_obj_set_pos(l, U(40), U(36));
    lv_obj_t *x = boton(t, 1008 - 40 - 88 + 12, 18, 88, 88, -1, BLANCO, al_x, NULL);
    lv_obj_center(texto(x, f_sim, NEGRO, "\uF00D"));
}

/* ------------------------------------------------------------------ */
/* Elegir de una lista (temporizador, repetir)                          */
/* ------------------------------------------------------------------ */

#define OPC_MAX 8
static char opc_orden[OPC_MAX][24];

static void al_opcion(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    cerrar();
    mandar(opc_orden[i]);
}

static void elegir(const char *tit, const char **textos, const char **ordenes, int n, int actual) {
    int alto = 124 + n * 96 + 28;
    lv_obj_t *t = tarjeta(alto);
    titulo(t, tit);
    for (int i = 0; i < n && i < OPC_MAX; i++) {
        snprintf(opc_orden[i], sizeof opc_orden[i], "%s", ordenes[i]);
        lv_obj_t *f = boton(t, 16, 124 + i * 96, 1008 - 32 - 6, 96, 28, i == actual ? GRIS_CLARO : BLANCO,
                            al_opcion, (void *)(intptr_t)i);
        lv_obj_t *l = texto(f, i == actual ? f_pild : f_opc, NEGRO, textos[i]);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, U(28), 0);
        if (i == actual) {
            lv_obj_t *v = texto(f, f_sim, NEGRO, "\uF00C");
            lv_obj_align(v, LV_ALIGN_RIGHT_MID, -U(32), 0);
        }
    }
}

static void temporizador(void) {
    static const char *t[] = {"15 minutes", "30 minutes", "45 minutes", "60 minutes", "90 minutes", "No timer"};
    static const char *o[] = {"sleep 15", "sleep 30", "sleep 45", "sleep 60", "sleep 90", "sleep 0"};
    elegir("Stop the music in…", t, o, 6, st.sleep > 0 ? -1 : 5);
}

static void repetir(void) {
    static const char *t[] = {"Repeat: all", "Repeat: one", "Repeat: off"};
    static const char *o[] = {"repeat all", "repeat one", "repeat off"};
    elegir("Repeat", t, o, 3, st.repetir == 1 ? 0 : st.repetir == 2 ? 1 : 2);
}

/* ------------------------------------------------------------------ */
/* Ir al minuto: un teclado de números (como «1:30» o solo los minutos) */
/* ------------------------------------------------------------------ */

static char min_txt[8];
static lv_obj_t *min_etq, *min_aviso;

static void min_pintar(void) {
    lv_label_set_text(min_etq, *min_txt ? min_txt : "1:30");
    lv_obj_set_style_text_color(min_etq, *min_txt ? NEGRO : GRIS_BORDE, 0);
}

static void al_tecla(lv_event_t *e) {
    const char *k = lv_event_get_user_data(e);
    size_t n = strlen(min_txt);
    char *dos = strchr(min_txt, ':');
    if (!strcmp(k, "⌫")) {
        if (n) min_txt[n - 1] = 0;
    } else if (!strcmp(k, ":")) {
        if (n && !dos) strcat(min_txt, ":");
    } else if (dos ? strlen(dos + 1) < 2 : n < 3) {
        strcat(min_txt, k);
    }
    poner_texto(min_aviso, "");
    min_pintar();
}

static void al_ir_minuto(lv_event_t *e) {
    (void)e;
    if (!*min_txt) return;
    int m = atoi(min_txt), sg = 0;
    char *dos = strchr(min_txt, ':');
    if (dos) sg = atoi(dos + 1);
    if (sg > 59) { poner_texto(min_aviso, "Seconds go from 00 to 59."); return; }
    int total = m * 60 + sg;
    if (st.dur > 0 && total >= (int)st.dur) {
        char b[64], d[16];
        tiempo_txt(d, sizeof d, st.dur);
        snprintf(b, sizeof b, tr("The song is only %s long."), d);
        poner_texto(min_aviso, b);
        return;
    }
    cerrar();
    char o[32];
    snprintf(o, sizeof o, "seek %d", total);
    mandar(o);
}

static void ir_a_minuto(void) {
    if (st.radio) { avisar("The radio is live: there is no minute to go to"); return; }
    if (!*st.path) { avisar("No song is playing"); return; }
    min_txt[0] = 0;
    lv_obj_t *t = tarjeta(930);
    titulo(t, "Go to minute");
    char b[96], d[16];
    tiempo_txt(d, sizeof d, st.dur);
    snprintf(b, sizeof b, tr("Type minutes:seconds or just the minutes. This song lasts %s."), d);
    lv_obj_t *l = texto(t, f_dato, GRIS_TEXTO, b);
    lv_obj_set_width(l, U(928));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_pos(l, U(40), U(120));
    /* lo que se va escribiendo */
    lv_obj_t *c = caja(t, 40, 200, 928, 112);
    lv_obj_set_style_radius(c, U(28), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, GRIS_CLARO, 0);
    min_etq = texto(c, f_can_titulo, GRIS_BORDE, "");
    lv_obj_center(min_etq);
    min_pintar();
    min_aviso = texto(t, f_dato, NEGRO, "");
    lv_obj_set_width(min_aviso, U(928));
    lv_obj_set_style_text_align(min_aviso, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(min_aviso, U(40), U(322));
    /* el teclado */
    static const char *teclas[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", ":", "0", "⌫"};
    for (int i = 0; i < 12; i++) {
        int x = 40 + (i % 3) * (299 + 15), y = 366 + (i / 3) * (96 + 14);
        lv_obj_t *k = boton(t, x, y, 299, 96, 28, GRIS_CLARO, al_tecla, (void *)teclas[i]);
        lv_obj_center(texto(k, f_tecla, NEGRO, teclas[i]));
    }
    /* Cancel / Go */
    lv_obj_t *no = boton(t, 40, 812, 456, 92, -1, BLANCO, al_x, NULL);
    lv_obj_set_style_border_width(no, U(3), 0);
    lv_obj_set_style_border_color(no, GRIS_BORDE, 0);
    lv_obj_center(texto(no, f_pild, NEGRO, "Cancel"));
    lv_obj_t *si = boton(t, 512, 812, 456, 92, -1, NEGRO, al_ir_minuto, NULL);
    lv_obj_set_style_bg_color(si, GRIS_TEXTO, LV_STATE_PRESSED);
    lv_obj_center(texto(si, f_pild, BLANCO, "Go"));
}

/* ------------------------------------------------------------------ */
/* La carpeta de música: navegar por las carpetas y elegir una          */
/* ------------------------------------------------------------------ */

#define RAIZ "/mnt/us"
#define CARP_MAX 256
#define CARP_FILAS 8

static char carp_ruta[1024];
static char *carp_hijas[CARP_MAX];
static int carp_n, carp_mp3, carp_pag;

static int por_nombre(const void *a, const void *b) {
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static int es_mp3(const char *n) {
    size_t k = strlen(n);
    return k > 4 && !strcasecmp(n + k - 4, ".mp3");
}

/* Las subcarpetas de carp_ruta (sin las ocultas) y cuántos MP3 tiene ella misma */
static void carp_leer(void) {
    for (int i = 0; i < carp_n; i++) free(carp_hijas[i]);
    carp_n = carp_mp3 = 0;
    DIR *d = opendir(carp_ruta);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char r[1300];
        snprintf(r, sizeof r, "%s/%s", carp_ruta, e->d_name);
        struct stat st_;
        if (stat(r, &st_)) continue;
        if (S_ISDIR(st_.st_mode)) {
            if (carp_n < CARP_MAX) carp_hijas[carp_n++] = strdup(e->d_name);
        } else if (es_mp3(e->d_name)) carp_mp3++;
    }
    closedir(d);
    qsort(carp_hijas, (size_t)carp_n, sizeof *carp_hijas, por_nombre);
}

static void carp_pintar(void);

static void al_carp_hija(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= carp_n) return;
    size_t k = strlen(carp_ruta);
    snprintf(carp_ruta + k, sizeof carp_ruta - k, "/%s", carp_hijas[i]);
    carp_pag = 0;
    carp_leer();
    carp_pintar();
}

static void al_carp_subir(lv_event_t *e) {
    (void)e;
    char *b = strrchr(carp_ruta, '/');
    if (!b || !strcmp(carp_ruta, RAIZ)) return;
    *b = 0;
    carp_pag = 0;
    carp_leer();
    carp_pintar();
}

static void al_carp_pagina(lv_event_t *e) {
    carp_pag += (int)(intptr_t)lv_event_get_user_data(e);
    carp_pintar();
}

static void al_carp_usar(lv_event_t *e) {
    (void)e;
    char o[1100], b[1100];
    snprintf(o, sizeof o, "folder %s", carp_ruta);
    const char *nom = strrchr(carp_ruta, '/');
    snprintf(b, sizeof b, tr("Music folder: %s"), nom ? nom + 1 : carp_ruta);
    cerrar();
    mandar(o);
    refrescar_pestana();
    avisar(b);
}

static void carp_pintar(void) {
    lv_obj_t *t = tarjeta(1178);
    titulo(t, "Music folder");
    /* dónde se está y cuántas canciones hay aquí */
    char b[1200];
    snprintf(b, sizeof b, "%s", carp_ruta);
    lv_obj_t *l = texto(t, f_pild, NEGRO, b);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(l, U(928));
    lv_obj_set_pos(l, U(40), U(118));
    if (carp_mp3 == 1) snprintf(b, sizeof b, "%s", tr("1 MP3 file here"));
    else snprintf(b, sizeof b, tr("%d MP3 files here"), carp_mp3);
    lv_obj_t *m = texto(t, f_dato, GRIS_TEXTO, b);
    lv_obj_set_pos(m, U(40), U(166));

    /* «‹ Up» y las subcarpetas, por páginas */
    int y = 214;
    int filas = CARP_FILAS, ini = 0;
    int sube = strcmp(carp_ruta, RAIZ) != 0;
    int total = carp_n + sube, paginas = total ? (total + filas - 1) / filas : 1;
    if (carp_pag >= paginas) carp_pag = paginas - 1;
    if (carp_pag < 0) carp_pag = 0;
    ini = carp_pag * filas;
    for (int k = ini; k < total && k < ini + filas; k++, y += 92) {
        int arriba = sube && k == 0;
        int i = k - sube;
        lv_obj_t *f = boton(t, 16, y, 1008 - 32 - 6, 92, 28, BLANCO, arriba ? al_carp_subir : al_carp_hija,
                            (void *)(intptr_t)i);
        lv_obj_t *s = texto(f, f_sim, arriba ? GRIS_TEXTO : NEGRO, arriba ? "" : "");
        lv_obj_set_width(s, U(36));
        lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(s, LV_ALIGN_LEFT_MID, U(28), 0);
        lv_obj_t *n = texto(f, f_opc, NEGRO, arriba ? "Up one folder" : carp_hijas[i]);
        lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(n, U(1008 - 32 - 6 - 28 - 36 - 24 - 28));
        lv_obj_align(n, LV_ALIGN_LEFT_MID, U(28 + 36 + 24), 0);
        lv_obj_t *r = caja(t, 44, y + 90, 920, 2);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r, GRIS_CLARO, 0);
    }
    if (!total) {
        lv_obj_t *v = texto(t, f_dato, GRIS_TEXTO, "No folders here.");
        lv_obj_set_pos(v, U(44), U(y + 28));
    }

    /* páginas */
    int yp = 214 + filas * 92 + 12;
    if (paginas > 1) {
        if (carp_pag > 0) {
            lv_obj_t *p = boton(t, 24, yp, 240, 80, 28, BLANCO, al_carp_pagina, (void *)(intptr_t)-1);
            lv_obj_center(texto(p, f_pag, NEGRO, "‹  Previous"));
        }
        snprintf(b, sizeof b, tr("Page %d of %d"), carp_pag + 1, paginas);
        lv_obj_t *pp = texto(t, f_pag, GRIS_TEXTO, b);
        lv_obj_align(pp, LV_ALIGN_TOP_MID, 0, U(yp + 26));
        if (carp_pag < paginas - 1) {
            lv_obj_t *p = boton(t, 1008 - 6 - 24 - 240, yp, 240, 80, 28, BLANCO, al_carp_pagina, (void *)(intptr_t)1);
            lv_obj_center(texto(p, f_pag, NEGRO, "Next  ›"));
        }
    }

    /* Cancel / Use this folder */
    lv_obj_t *no = boton(t, 40, 1178 - 28 - 92, 456, 92, -1, BLANCO, al_x, NULL);
    lv_obj_set_style_border_width(no, U(3), 0);
    lv_obj_set_style_border_color(no, GRIS_BORDE, 0);
    lv_obj_center(texto(no, f_pild, NEGRO, "Cancel"));
    lv_obj_t *si = boton(t, 512, 1178 - 28 - 92, 456, 92, -1, NEGRO, al_carp_usar, NULL);
    lv_obj_set_style_bg_color(si, GRIS_TEXTO, LV_STATE_PRESSED);
    lv_obj_center(texto(si, f_pild, BLANCO, "Use this folder"));
}

static void elegir_carpeta(void) {
    snprintf(carp_ruta, sizeof carp_ruta, "%s", *st.folder ? st.folder : "/mnt/us/music");
    size_t k = strlen(carp_ruta);
    while (k > 1 && carp_ruta[k - 1] == '/') carp_ruta[--k] = 0;
    if (strncmp(carp_ruta, RAIZ, strlen(RAIZ))) snprintf(carp_ruta, sizeof carp_ruta, "%s", RAIZ);
    carp_pag = 0;
    carp_leer();
    carp_pintar();
}

/* ------------------------------------------------------------------ */
/* Conectividad: el Wi-Fi y el Bluetooth (con lipc, como la app)        */
/* ------------------------------------------------------------------ */

/* Una entrada de lipc-hash-prop: claves y valores (sin comillas ni paréntesis) */
#define ENT_MAX 16
#define CAMPOS 14
typedef struct { char k[CAMPOS][24]; char v[CAMPOS][96]; int n; } Ent;

static int leer_hash(const char *orden, Ent *e, int max) {
    FILE *p = popen(orden, "r");
    if (!p) return 0;
    char l[300];
    int n = -1;
    while (fgets(l, sizeof l, p)) {
        if (!strncmp(l, "Hash Index:", 11)) {
            if (n + 1 >= max) break;
            n++;
            e[n].n = 0;
            continue;
        }
        char *ig = strstr(l, " = ");
        if (n < 0 || !ig || e[n].n >= CAMPOS) continue;
        char *k = l;
        while (*k == ' ' || *k == '\t') k++;
        *ig = 0;
        char *v = ig + 3;
        size_t z = strlen(v);
        while (z && (v[z - 1] == '\n' || v[z - 1] == '\r')) v[--z] = 0;
        if (z >= 2 && ((v[0] == '"' && v[z - 1] == '"') || (v[0] == '(' && v[z - 1] == ')'))) { v[z - 1] = 0; v++; }
        snprintf(e[n].k[e[n].n], sizeof e[n].k[0], "%s", k);
        snprintf(e[n].v[e[n].n], sizeof e[n].v[0], "%s", v);
        e[n].n++;
    }
    pclose(p);
    return n + 1;
}

static const char *campo(const Ent *e, const char *k) {
    for (int i = 0; i < e->n; i++) if (!strcmp(e->k[i], k)) return e->v[i];
    return "";
}

static void leer_linea(const char *orden, char *b, size_t n) {
    *b = 0;
    FILE *p = popen(orden, "r");
    if (!p) return;
    if (!fgets(b, (int)n, p)) *b = 0;
    pclose(p);
    size_t z = strlen(b);
    while (z && (b[z - 1] == '\n' || b[z - 1] == ' ')) b[--z] = 0;
}

static int es_direccion(const char *d) {   /* 41:42:64:F3:7B:97 */
    if (strlen(d) != 17) return 0;
    for (int i = 0; i < 17; i++)
        if (i % 3 == 2 ? d[i] != ':' : !strchr("0123456789abcdefABCDEF", d[i])) return 0;
    return 1;
}

static void conectividad(void);

/* --- Wi-Fi --- */

static void al_wifi_onoff(lv_event_t *e) {
    int encender = (int)(intptr_t)lv_event_get_user_data(e);
    cerrar();
    if (system(encender ? "lipc-set-prop com.lab126.cmd wirelessEnable 1 >/dev/null 2>&1"
                        : "lipc-set-prop com.lab126.cmd wirelessEnable 0 >/dev/null 2>&1")) {}
    avisar(encender ? "Wi-Fi turned on: it connects to a saved network by itself" : "Wi-Fi turned off");
}

static char redes[ENT_MAX][64];

static void al_red(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    cerrar();
    if (!*redes[i]) {
        avisar("This network is not saved on the Kindle: connect to it once in the Kindle settings");
        return;
    }
    /* el nombre va entre comillas simples para el shell (sin comillas simples dentro) */
    if (strchr(redes[i], '\'')) { avisar("Could not connect to that network"); return; }
    char o[160], b[140];
    snprintf(o, sizeof o, "lipc-set-prop com.lab126.wifid cmConnect '%s' >/dev/null 2>&1", redes[i]);
    if (system(o)) {}
    snprintf(b, sizeof b, tr("Connecting to %s…"), redes[i]);
    avisar(b);
}

static void al_redes(lv_event_t *e) {
    (void)e;
    if (system("lipc-set-prop com.lab126.wifid scan '' >/dev/null 2>&1")) {}   /* para la próxima vez */
    static Ent l[ENT_MAX];
    int n = leer_hash("echo '{}' | lipc-hash-prop com.lab126.wifid scanList 2>/dev/null", l, ENT_MAX);
    Ent cur[1];
    int hay = leer_hash("echo '{}' | lipc-hash-prop com.lab126.wifid currentEssid 2>/dev/null", cur, 1);
    const char *actual = hay && !strcmp(campo(cur, "connected"), "yes") ? campo(cur, "essid") : "";
    /* sin repetidas (la misma red en varias antenas) ni sin nombre; las guardadas primero */
    int orden[ENT_MAX], k = 0;
    for (int pasada = 0; pasada < 2; pasada++)
        for (int i = 0; i < n; i++) {
            const char *nom = campo(&l[i], "essid");
            int guardada = !strcmp(campo(&l[i], "known"), "yes");
            if (!*nom || guardada != !pasada) continue;
            int rep = 0;
            for (int j = 0; j < k; j++) if (!strcmp(campo(&l[orden[j]], "essid"), nom)) rep = 1;
            if (!rep && k < 8) orden[k++] = i;
        }
    int alto = 124 + (k ? k : 1) * 96 + 92 + 28;
    lv_obj_t *t = tarjeta(alto);
    titulo(t, "Wi-Fi networks");
    for (int j = 0; j < k; j++) {
        Ent *r = &l[orden[j]];
        const char *nom = campo(r, "essid");
        int guardada = !strcmp(campo(r, "known"), "yes"), esta = !strcmp(nom, actual);
        snprintf(redes[j], sizeof redes[j], "%s", guardada ? nom : "");
        lv_obj_t *f = boton(t, 16, 124 + j * 96, 1008 - 32 - 6, 96, 28, esta ? GRIS_CLARO : BLANCO, al_red,
                            (void *)(intptr_t)j);
        lv_obj_t *nl = texto(f, esta ? f_pild : f_opc, guardada ? NEGRO : GRIS_TEXTO, nom);
        lv_label_set_long_mode(nl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(nl, U(600));
        lv_obj_align(nl, LV_ALIGN_LEFT_MID, U(28), 0);
        char d[48];
        snprintf(d, sizeof d, "%s%s · %s/5", esta ? tr("connected · ") : "", guardada ? tr("saved") : tr("new"),
                 *campo(r, "signal") ? campo(r, "signal") : "?");
        lv_obj_t *dl = texto(f, f_dato, esta ? NEGRO : GRIS_TEXTO, d);
        lv_obj_align(dl, LV_ALIGN_RIGHT_MID, -U(28), 0);
    }
    if (!k) {
        lv_obj_t *v = texto(t, f_dato, GRIS_TEXTO, "No networks found. Try again in a few seconds.");
        lv_obj_set_pos(v, U(44), U(150));
    }
    lv_obj_t *nota = texto(t, f_dato, GRIS_TEXTO, "New networks need their password: add them in the Kindle settings.");
    lv_label_set_long_mode(nota, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(nota, U(920));
    lv_obj_set_pos(nota, U(44), U(alto - 28 - 76));
}

/* --- Bluetooth --- */

static Ent aparatos[ENT_MAX];
static int n_aparatos;
static char bt_dir[18], bt_nombre[64];
static lv_timer_t *t_bt;
static int bt_intentos;

static void bt_mirar(lv_timer_t *tm) {
    char ahora[96];
    leer_linea("lipc-get-prop com.lab126.btfd BTconnectedDevName 2>/dev/null", ahora, sizeof ahora);
    if (!strcmp(ahora, bt_nombre) || ++bt_intentos >= 20) {
        char b[160];
        if (!strcmp(ahora, bt_nombre)) snprintf(b, sizeof b, tr("Connected to %s"), bt_nombre);
        else snprintf(b, sizeof b, tr("%s did not connect. Check that it is on and nearby."), bt_nombre);
        lv_timer_delete(tm);
        t_bt = NULL;
        avisar(b);
    }
}

static void bt_orden(const char *accion) {
    if (!es_direccion(bt_dir)) return;
    char o[120];
    snprintf(o, sizeof o, "lipc-set-prop com.lab126.btfd %s '%s' >/dev/null 2>&1", accion, bt_dir);
    if (system(o)) {}
}

static void al_bt_desconectar(lv_event_t *e) {
    (void)e;
    cerrar();
    if (sonando_ahora()) mandar("toggle");   /* si no, seguiría sin salir por ningún lado */
    bt_orden("Disconnect");
    char b[120];
    snprintf(b, sizeof b, tr("Disconnected %s"), bt_nombre);
    avisar(b);
}

static void al_bt(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_aparatos) return;
    snprintf(bt_dir, sizeof bt_dir, "%s", campo(&aparatos[i], "bd_address"));
    snprintf(bt_nombre, sizeof bt_nombre, "%s", *campo(&aparatos[i], "bd_name") ? campo(&aparatos[i], "bd_name") : bt_dir);
    if (atoi(campo(&aparatos[i], "is_connected")) == 1) {
        /* desconectar: confirmar (la música se pausa) */
        int alto = 124 + 110 + 92 + 40;
        lv_obj_t *t = tarjeta(alto);
        char b[120];
        snprintf(b, sizeof b, tr("Disconnect %s?"), bt_nombre);
        titulo(t, b);
        lv_obj_t *d = texto(t, f_opc, GRIS_TEXTO, sonando_ahora() ? "The music will pause." : "KAP plays through Bluetooth only.");
        lv_obj_set_pos(d, U(40), U(140));
        lv_obj_t *no = boton(t, 40, alto - 40 - 92, 456, 92, -1, BLANCO, al_x, NULL);
        lv_obj_set_style_border_width(no, U(3), 0);
        lv_obj_set_style_border_color(no, GRIS_BORDE, 0);
        lv_obj_center(texto(no, f_pild, NEGRO, "Cancel"));
        lv_obj_t *si = boton(t, 512, alto - 40 - 92, 456, 92, -1, NEGRO, al_bt_desconectar, NULL);
        lv_obj_set_style_bg_color(si, GRIS_TEXTO, LV_STATE_PRESSED);
        lv_obj_center(texto(si, f_pild, BLANCO, "Disconnect"));
        return;
    }
    cerrar();
    bt_orden("Connect");
    char b[120];
    snprintf(b, sizeof b, tr("Connecting to %s…"), bt_nombre);
    avisar(b);
    bt_intentos = 0;
    if (t_bt) lv_timer_delete(t_bt);
    t_bt = lv_timer_create(bt_mirar, 1000, NULL);
}

/* --- la tarjeta --- */

static void boton_pild(lv_obj_t *t, int col, int y, const char *sim, const char *txt, lv_event_cb_t cb, void *dato) {
    int x = 40 + col * (456 + 16);
    lv_obj_t *b = boton(t, x, y, 456, 92, -1, GRIS_CLARO, cb, dato);
    lv_obj_t *s = texto(b, f_sim, NEGRO, sim);
    lv_obj_set_width(s, U(36));
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s, LV_ALIGN_LEFT_MID, U(30), 0);
    lv_obj_t *l = texto(b, f_pild, NEGRO, txt);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, U(30 + 36 + 20), 0);
}

static int seccion(lv_obj_t *t, int y, const char *nombre);

static void conectividad(void) {
    cargar_letras();
    char estado[64], enc[16];
    leer_linea("lipc-get-prop com.lab126.wifid cmState 2>/dev/null", estado, sizeof estado);
    leer_linea("lipc-get-prop com.lab126.cmd wirelessEnable 2>/dev/null", enc, sizeof enc);
    int encendido = atoi(enc) == 1, conectado = !strcmp(estado, "CONNECTED");
    Ent cur[1], intf[1];
    int hay = conectado && leer_hash("echo '{}' | lipc-hash-prop com.lab126.wifid currentEssid 2>/dev/null", cur, 1);
    int hay_ip = conectado && leer_hash("echo '{}' | lipc-hash-prop com.lab126.wifid cmIntfInfo 2>/dev/null", intf, 1);
    n_aparatos = leer_hash("echo '{}' | lipc-hash-prop com.lab126.btfd ListPaired 2>/dev/null", aparatos, ENT_MAX);
    /* solo los que tienen dirección y están emparejados */
    int k = 0;
    for (int i = 0; i < n_aparatos; i++)
        if (es_direccion(campo(&aparatos[i], "bd_address")) && atoi(campo(&aparatos[i], "is_paired")) == 1)
            aparatos[k++] = aparatos[i];
    n_aparatos = k > 6 ? 6 : k;
    const char *bt = "";
    for (int i = 0; i < n_aparatos; i++)
        if (atoi(campo(&aparatos[i], "is_connected")) == 1) bt = campo(&aparatos[i], "bd_name");

    const int fila = 92 + 16;
    int alto = 124 + 52 + 48 + fila + 52 + (n_aparatos ? n_aparatos : 1) * 96 + 16 + 76 + 28;
    lv_obj_t *t = tarjeta(alto);
    titulo(t, "Connectivity");

    char b[200];
    if (conectado) snprintf(b, sizeof b, tr("WI-FI · CONNECTED TO %s"), hay ? campo(cur, "essid") : tr("A NETWORK"));
    else snprintf(b, sizeof b, tr("WI-FI · %s"), encendido ? tr("ON, NOT CONNECTED") : tr("TURNED OFF"));
    int y = seccion(t, 124, b);
    if (conectado) snprintf(b, sizeof b, tr("Signal %s/5  ·  IP %s"), hay ? campo(cur, "signal") : "?",
                            hay_ip ? campo(intf, "cmIpAddr") : "?");
    else snprintf(b, sizeof b, "%s", encendido ? tr("Looking for a saved network…") : tr("Radio and Songs over Wi-Fi need it on."));
    lv_obj_t *l = texto(t, f_dato, GRIS_TEXTO, b);
    lv_obj_set_pos(l, U(48), U(y));
    y += 48;
    boton_pild(t, 0, y, "\uF1EB", encendido ? "Turn Wi-Fi off" : "Turn Wi-Fi on", al_wifi_onoff, (void *)(intptr_t)!encendido);
    boton_pild(t, 1, y, S_LISTA, "Wi-Fi networks…", al_redes, NULL);
    y += fila;

    snprintf(b, sizeof b, tr("BLUETOOTH · %s%s"), *bt ? tr("CONNECTED TO ") : tr("NO DEVICE CONNECTED"), bt);
    y = seccion(t, y, b);
    for (int i = 0; i < n_aparatos; i++, y += 96) {
        int con = atoi(campo(&aparatos[i], "is_connected")) == 1;
        lv_obj_t *f = boton(t, 16, y, 1008 - 32 - 6, 96, 28, con ? GRIS_CLARO : BLANCO, al_bt, (void *)(intptr_t)i);
        lv_obj_t *s = texto(f, f_sim, NEGRO, "");
        lv_obj_align(s, LV_ALIGN_LEFT_MID, U(28), 0);
        const char *nom = campo(&aparatos[i], "bd_name");
        lv_obj_t *nl = texto(f, con ? f_pild : f_opc, NEGRO, *nom ? nom : campo(&aparatos[i], "bd_address"));
        lv_label_set_long_mode(nl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(nl, U(560));
        lv_obj_align(nl, LV_ALIGN_LEFT_MID, U(28 + 36 + 24), 0);
        lv_obj_t *d = texto(f, f_dato, con ? NEGRO : GRIS_TEXTO, con ? "connected · tap to disconnect" : "tap to connect");
        lv_obj_align(d, LV_ALIGN_RIGHT_MID, -U(28), 0);
    }
    if (!n_aparatos) {
        lv_obj_t *v = texto(t, f_opc, GRIS_TEXTO, "No paired devices");
        lv_obj_set_pos(v, U(48), U(y + 28));
        y += 96;
    }
    lv_obj_t *nota = texto(t, f_dato, GRIS_TEXTO,
                           "To pair new speakers or headphones, use Bluetooth in the Kindle settings. "
                           "Then they show up here.");
    lv_label_set_long_mode(nota, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(nota, U(920));
    lv_obj_set_pos(nota, U(48), U(y + 16));
}

/* ------------------------------------------------------------------ */
/* Acerca de KAP                                                        */
/* ------------------------------------------------------------------ */

/* Como la pantalla «About KAP» de la app: el logo, el nombre, qué es, el parlante conectado,
   la carpeta de la música y los créditos (con la nota de FAAD2 que pide su licencia). */

/* Una línea gris centrada: el símbolo (fuente de símbolos; Inter no lo tiene) y el texto */
static void fila_info(lv_obj_t *t, int y, const char *sim, const char *txt) {
    lv_obj_t *f = lv_obj_create(t);
    lv_obj_remove_style_all(f);
    lv_obj_set_size(f, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(f, U(900), 0);
    lv_obj_set_flex_flow(f, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(f, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(f, U(16), 0);
    lv_obj_set_scrollable(f, false);
    texto(f, f_sim, GRIS_TEXTO, sim);
    lv_obj_t *l = texto(f, f_dato, GRIS_TEXTO, txt);
    lv_obj_set_style_max_width(l, U(840), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(l, lv_font_get_line_height(f_dato));
    lv_obj_align(f, LV_ALIGN_TOP_MID, 0, U(y));
}

/* ------------------------------------------------------------------ */
/* Actualizar desde GitHub (kap/actualizar.sh, en segundo plano)        */
/* ------------------------------------------------------------------ */

#define ACT_SH "/mnt/us/kap/actualizar.sh"
#define ACT_RC "/var/tmp/kap-act.rc"
/* 0 nada · 1 buscando · 2 hay una nueva · 3 instalando · 4 al día · 5 sin internet · 6 falló */
static int act_estado;
static char act_nueva[32];
static lv_obj_t *act_boton, *act_etq;
static lv_timer_t *act_timer;

static void act_pintar(void) {
    if (!act_etq) return;
    char b[96];
    const char *t;
    switch (act_estado) {
    case 1: t = tr("Checking for updates…"); break;
    case 2: snprintf(b, sizeof b, tr("Install version %s"), act_nueva); t = b; break;
    case 3: t = tr("Installing… KAP will reopen"); break;
    case 4: t = tr("KAP is up to date"); break;
    case 5: t = tr("No internet: turn on Wi-Fi"); break;
    case 6: t = tr("The update failed: see kap/actualizar.log"); break;
    default: t = tr("Check for updates"); break;
    }
    lv_label_set_text(act_etq, t);
    int oscura = act_estado == 2;
    lv_obj_set_style_bg_color(act_boton, oscura ? NEGRO : BLANCO, 0);
    lv_obj_set_style_text_color(act_etq, oscura ? BLANCO : NEGRO, 0);
}

static void act_olvidar(lv_event_t *e) { (void)e; act_boton = act_etq = NULL; }

static void act_vigilar(lv_timer_t *tm) {
    (void)tm;
    FILE *f = fopen(ACT_RC, "r");
    if (!f) return;               /* todavía corre */
    int rc = -1;
    if (fscanf(f, "%d", &rc) != 1) rc = -1;
    fclose(f);
    unlink(ACT_RC);
    lv_timer_delete(act_timer);
    act_timer = NULL;
    if (act_estado == 1) {
        act_estado = rc == 11 ? 2 : rc == 10 ? 4 : rc == 20 ? 5 : 6;
        if (rc == 11) {
            leer_linea("sed -n 's/^  latest: *//p' /mnt/us/kap/actualizar.log", act_nueva, sizeof act_nueva);
            if (!*act_nueva) strcpy(act_nueva, "?");
        }
    } else if (rc == 0) {
        reiniciar_app();          /* el programa nuevo ya está en su sitio */
        act_estado = 0;
    } else {
        act_estado = rc == 20 ? 5 : 6;
    }
    act_pintar();
}

static void act_correr(const char *opcion) {
    char orden[256];
    unlink(ACT_RC);
    snprintf(orden, sizeof orden, "(sh " ACT_SH " %s >/dev/null 2>&1; echo $? >" ACT_RC ".tmp; mv " ACT_RC ".tmp " ACT_RC
             ") </dev/null >/dev/null 2>&1 &", opcion);
    if (system(orden) != 0) { act_estado = 6; return; }
    act_timer = lv_timer_create(act_vigilar, 700, NULL);
}

static void al_actualizar(lv_event_t *e) {
    (void)e;
    if (act_estado == 1 || act_estado == 3) return;   /* ya corre */
    if (act_estado == 2) { act_estado = 3; act_correr(""); }
    else { act_estado = 1; act_correr("--check"); }
    act_pintar();
}

static void acerca(void) {
    static const lv_font_t *f_logo, *f_nombre;
    static void *sim;
    static size_t n;
    if (!f_nombre) {
        f_nombre = letra_inter(2, 48);
        if (!sim) sim = leer_archivo("symbols.ttf", &n);
        f_logo = sim ? lv_tiny_ttf_create_data(sim, n, U(84)) : f_titulo;
    }
    lv_obj_t *t = tarjeta(1170);
    titulo(t, "About KAP");

    lv_obj_t *logo = caja(t, (1008 - 6 - 168) / 2, 120, 168, 168);
    lv_obj_set_style_radius(logo, U(40), 0);
    lv_obj_set_style_bg_opa(logo, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(logo, NEGRO, 0);
    lv_obj_center(texto(logo, f_logo, BLANCO, S_MUSICA));

    lv_obj_t *l = texto(t, f_nombre, NEGRO, "KAP");
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, U(304));
    l = texto(t, f_opc, NEGRO, "Music and internet radio on the Kindle, through Bluetooth speakers or headphones.");
    lv_obj_set_width(l, U(880));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, U(376));

    char bt[128], ver[64], vtxt[96];
    leer_linea("cat /mnt/us/kap/VERSION 2>/dev/null", ver, sizeof ver);
    snprintf(vtxt, sizeof vtxt, tr("Version %s"), *ver ? ver : "?");
    fila_info(t, 468, S_INFO, vtxt);
    leer_linea("lipc-get-prop com.lab126.btfd BTconnectedDevName 2>/dev/null", bt, sizeof bt);
    fila_info(t, 520,"", *bt ? bt : tr("No Bluetooth connected"));
    fila_info(t, 572, S_CARPETA, *st.folder ? st.folder : "/mnt/us/music");

    /* actualizar desde GitHub */
    act_boton = boton(t, 40, 640, 1008 - 6 - 80, 88, -1, BLANCO, al_actualizar, NULL);
    lv_obj_set_style_border_width(act_boton, U(3), 0);
    lv_obj_set_style_border_color(act_boton, NEGRO, 0);
    act_etq = texto(act_boton, f_pild, NEGRO, "");
    lv_obj_center(act_etq);
    lv_obj_add_event_cb(act_boton, act_olvidar, LV_EVENT_DELETE, NULL);
    if (act_estado >= 4) act_estado = 0;   /* un resultado viejo no se queda */
    act_pintar();

    /* créditos: una columna que se acomoda sola */
    lv_obj_t *c = lv_obj_create(t);
    lv_obj_remove_style_all(c);
    lv_obj_set_pos(c, U(32), U(756));
    lv_obj_set_size(c, U(1008 - 6 - 64), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, GRIS_CLARO, 0);
    lv_obj_set_style_radius(c, U(32), 0);
    lv_obj_set_style_pad_all(c, U(32), 0);
    lv_obj_set_style_pad_row(c, U(14), 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(c, false);
    texto(c, f_cab, GRIS_TEXTO, "CREDITS");
    static const char *cred[] = {
        "Built with LVGL (MIT).",
        "MP3: minimp3, by lieff (CC0).",
        "AAC radio: FAAD2 2.11.4 (GPL v2 or later). Code from FAAD2 is copyright (c) Nero AG, www.nero.com",
        "Fonts: Inter (SIL OFL 1.1) and Nerd Fonts symbols (MIT).",
        "Cross-compiled for the Kindle with Zig. Thank you!",
    };
    for (size_t i = 0; i < sizeof cred / sizeof *cred; i++) {
        l = texto(c, f_dato, NEGRO, cred[i]);
        lv_obj_set_width(l, lv_pct(100));
    }
}

/* ------------------------------------------------------------------ */
/* La tarjeta «More»                                                 */
/* ------------------------------------------------------------------ */

static void al_idioma(lv_event_t *e) {
    static const char *v[] = {"auto", "en", "es"};
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    cerrar();
    if (!strcmp(idioma_ajuste(), v[i])) return;
    idioma_poner(v[i]);
    reiniciar_app();   /* todo sale en el idioma nuevo (la música sigue) */
}

static void elegir_idioma(void) {
    static const char *t[] = {"Automatic (the Kindle's language)", "English", "Español"};
    const char *a = idioma_ajuste();
    int actual = !strcmp(a, "en") ? 1 : !strcmp(a, "es") ? 2 : 0;
    lv_obj_t *c = tarjeta(124 + 3 * 96 + 28);
    titulo(c, "Language");
    for (int i = 0; i < 3; i++) {
        lv_obj_t *f = boton(c, 16, 124 + i * 96, 1008 - 32 - 6, 96, 28, i == actual ? GRIS_CLARO : BLANCO,
                            al_idioma, (void *)(intptr_t)i);
        lv_obj_t *l = texto(f, i == actual ? f_pild : f_opc, NEGRO, t[i]);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, U(28), 0);
        if (i == actual) {
            lv_obj_t *v = texto(f, f_sim, NEGRO, "\uF00C");
            lv_obj_align(v, LV_ALIGN_RIGHT_MID, -U(32), 0);
        }
    }
}

typedef enum { A_TEMPO, A_VOLUMEN, A_REPETIR, A_ALEATORIO, A_MINUTO, A_PARAR, A_LISTAS, A_PORTADAS,
               A_CARPETA, A_WIFI, A_CONECTIVIDAD, A_IDIOMA, A_ACERCA, A_SALIR } Accion;

static void al_pildora(lv_event_t *e) {
    Accion a = (Accion)(intptr_t)lv_event_get_user_data(e);
    cerrar();
    switch (a) {
    case A_TEMPO: temporizador(); break;
    case A_VOLUMEN: abrir_volumen(NULL); break;
    case A_REPETIR: repetir(); break;
    case A_ALEATORIO: mandar(st.aleatorio ? "shuffle 0" : "shuffle 1"); break;
    case A_PARAR: mandar("stop"); break;
    case A_LISTAS: can_ver_listas(); ir_pestana(1); break;
    case A_MINUTO: ir_a_minuto(); break;
    case A_PORTADAS:
        portadas_cambiar();
        refrescar_pestana();
        mandar("refresh"); /* (repinta Sonando con la portada o sin ella) */
        avisar(portadas_activas() ? "Album covers: on" : "Album covers: off");
        break;
    case A_CARPETA: elegir_carpeta(); break;
    case A_WIFI: wifi_abrir(); break;
    case A_CONECTIVIDAD: conectividad(); break;
    case A_IDIOMA: elegir_idioma(); break;
    case A_ACERCA: acerca(); break;
    case A_SALIR: if (salir) salir(NULL); break;
    }
}

static void pildora(lv_obj_t *t, int col, int y, const char *sim, const char *txt, Accion a, int oscura) {
    int x = 40 + col * (456 + 16);
    lv_obj_t *b = boton(t, x, y, 456, 92, -1, oscura ? NEGRO : GRIS_CLARO, al_pildora, (void *)(intptr_t)a);
    if (oscura) lv_obj_set_style_bg_color(b, GRIS_TEXTO, LV_STATE_PRESSED);
    lv_color_t c = oscura ? BLANCO : NEGRO;
    lv_obj_t *s = texto(b, f_sim, c, sim);
    lv_obj_set_width(s, U(36));
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s, LV_ALIGN_LEFT_MID, U(30), 0);
    lv_obj_t *l = texto(b, f_pild, c, txt);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(l, U(456 - 30 - 36 - 20 - 24));
    lv_obj_align(l, LV_ALIGN_LEFT_MID, U(30 + 36 + 20), 0);
}

static int seccion(lv_obj_t *t, int y, const char *nombre) {
    lv_obj_t *l = texto(t, f_cab, GRIS_TEXTO, nombre);
    lv_obj_set_pos(l, U(48), U(y + 14));
    return y + 52;
}

static void abrir(void) {
    cargar_letras();
    char tempo[48], vol[32], rep[32], ale[32];
    if (st.sleep > 0) snprintf(tempo, sizeof tempo, tr("Sleep timer · %d min"), st.sleep);
    else snprintf(tempo, sizeof tempo, "%s", tr("Sleep timer · off"));
    snprintf(vol, sizeof vol, tr("Volume · %d %%"), st.vol);
    static const char *rn[] = {"off", "all", "one"};
    snprintf(rep, sizeof rep, tr("Repeat · %s"), tr(rn[st.repetir]));
    snprintf(ale, sizeof ale, tr("Shuffle · %s"), st.aleatorio ? tr("on") : tr("off"));

    const int fila = 92 + 16;
    int alto = 124 + 3 * 52 + 7 * fila + 8;
    lv_obj_t *t = tarjeta(alto);
    titulo(t, "More");
    int y = seccion(t, 124, "PLAYBACK");
    pildora(t, 0, y, S_RELOJ, tempo, A_TEMPO, 0);
    pildora(t, 1, y, S_VOLUMEN, vol, A_VOLUMEN, 0);
    y += fila;
    pildora(t, 0, y, S_REPETIR, rep, A_REPETIR, 0);
    pildora(t, 1, y, S_ALEATORIO, ale, A_ALEATORIO, 0);
    y += fila;
    pildora(t, 0, y, S_IR, "Go to minute…", A_MINUTO, 0);
    pildora(t, 1, y, S_PARAR, "Stop the music", A_PARAR, 0);
    y = seccion(t, y + fila, "LIBRARY");
    pildora(t, 0, y, S_LISTA, "Playlists", A_LISTAS, 0);
    pildora(t, 1, y, S_MUSICA, portadas_activas() ? "Album covers · on" : "Album covers · off", A_PORTADAS, 0);
    y += fila;
    pildora(t, 0, y, S_CARPETA, "Music folder…", A_CARPETA, 0);
    pildora(t, 1, y, S_SUBIR, "Songs over Wi-Fi", A_WIFI, 0);
    y = seccion(t, y + fila, "KINDLE");
    pildora(t, 0, y, S_RED, "Connectivity", A_CONECTIVIDAD, 0);
    char idi[64];
    const char *aj = idioma_ajuste();
    snprintf(idi, sizeof idi, tr("Language · %s"), !strcmp(aj, "en") ? "English" : !strcmp(aj, "es") ? "Español" : tr("Auto"));
    pildora(t, 1, y, S_IDIOMA, idi, A_IDIOMA, 0);
    y += fila;
    pildora(t, 0, y, S_INFO, "About KAP", A_ACERCA, 0);
    pildora(t, 1, y, S_SALIR, "Exit KAP", A_SALIR, 1);
}

static void al_mas(lv_event_t *e) { (void)e; abrir(); }

void mas_preparar(lv_obj_t *pestana_mas, void (*al_salir)(lv_event_t *)) {
    salir = al_salir;
    lv_obj_add_event_cb(pestana_mas, al_mas, LV_EVENT_CLICKED, NULL);
}
