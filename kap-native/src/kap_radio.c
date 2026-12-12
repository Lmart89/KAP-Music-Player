/* KAP nativo: la pestaña «Radio», copiada de la de la app de KOReader.

   Arriba el título con el volumen; una tarjeta con la emisora puesta (o la última que sonó):
   icono, nombre, qué es y el estado («LIVE · 12:30 listened», «Connecting…», «Stopped»); sus tres
   botones (anterior, play / detener, siguiente) y las emisoras por páginas (deslizar de lado).
   Tocar una emisora la pone. Las emisoras son las de kapd: /mnt/us/kap/emisoras.txt
   («nombre|info|url» por línea, # comenta). «Edit» abre la lista para quitar las propias, añadir
   sugeridas o una emisora propia (nombre y dirección con el teclado). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kap_comun.h"

#define EMISORAS "/mnt/us/kap/emisoras.txt"
#define FILA 92
#define Y_FILAS 792

typedef struct { char nombre[160], info[200], url[600]; } Emisora;

static Emisora emis[64];
static int n_emis;
static int pagina, paginas = 1, por_pagina = 5, pagina_puesta;

static lv_obj_t *pan, *r_vol, *r_estado, *r_estado_t, *r_oidos, *r_play;
static int p_emisora = -1, p_suena = -1, p_vol = -1, p_estado_n = -1, p_oidos = -1;

/* Sin el archivo: las dos de la app (vacío es vacío: el usuario las quitó) */
static void leer_emisoras(void) {
    n_emis = 0;
    FILE *f = fopen(EMISORAS, "r");
    if (!f) {
        static const Emisora def[] = {
            {"Radio Swiss Classic", "SRG SSR · AAC 96 kbps", "http://stream.srg-ssr.ch/m/rsc_de/aacp_96"},
            {"Radio Paradise", "Radio Paradise · AAC 128 kbps", "http://stream.radioparadise.com/aac-128"},
        };
        memcpy(emis, def, sizeof def);
        n_emis = 2;
        return;
    }
    char l[1100];
    while (n_emis < 64 && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (l[0] == '#') continue;
        char *a = strchr(l, '|');
        if (!a || a == l) continue;
        char *b = strchr(a + 1, '|');
        if (!b || !b[1]) continue;
        *a = *b = 0;
        snprintf(emis[n_emis].nombre, sizeof emis[n_emis].nombre, "%s", l);
        snprintf(emis[n_emis].info, sizeof emis[n_emis].info, "%s", a + 1);
        snprintf(emis[n_emis].url, sizeof emis[n_emis].url, "%s", b + 1);
        n_emis++;
    }
    fclose(f);
}

/* La que suena (0..n-1) o -1 */
static int suena(void) {
    if (!st.radio || st.station_n < 1 || st.station_n > n_emis) return -1;
    return st.station_n - 1;
}

/* La última escuchada (para empezar ahí) */
static int ultima(void) {
    for (int i = 0; i < n_emis; i++) if (!strcmp(emis[i].url, st.last_station)) return i;
    return 0;
}

static int en_vivo(void) { return suena() >= 0 && !strcmp(st.state, "playing"); }

/* «HE-AAC 64 kbps»: lo que va tras el último «·» */
static void formato(const char *info, char *b, size_t n) {
    const char *p = info, *q;
    while ((q = strstr(p, "·"))) p = q + strlen("·");
    while (*p == ' ') p++;
    snprintf(b, n, "%s", p);
    size_t k = strlen(b);
    while (k && b[k - 1] == ' ') b[--k] = 0;
}

static void poner(const char *orden) { mandar(orden); rad_tick(); }

static void al_ant(lv_event_t *e) {
    (void)e;
    if (!n_emis) return;
    char o[32];
    if (suena() >= 0) { poner("prev"); return; }
    snprintf(o, sizeof o, "station %d", (ultima() + n_emis - 1) % n_emis + 1);
    poner(o);
}

static void al_sig(lv_event_t *e) {
    (void)e;
    if (!n_emis) return;
    char o[32];
    if (suena() >= 0) { poner("next"); return; }
    snprintf(o, sizeof o, "station %d", (ultima() + 1) % n_emis + 1);
    poner(o);
}

static void al_play(lv_event_t *e) {
    (void)e;
    if (!n_emis) return;
    char o[32];
    if (suena() >= 0) { poner("toggle"); return; }
    snprintf(o, sizeof o, "station %d", ultima() + 1);
    poner(o);
}

static void al_emisora(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_emis) return;
    if (i == suena() && en_vivo()) return; /* la que ya suena: tocarla otra vez no la corta */
    char o[32];
    snprintf(o, sizeof o, "station %d", i + 1);
    poner(o);
}

static void construir(void);

/* ------------------------------------------------------------------ */
/* «Edit»: elegir emisoras (como StationsEditor de la app)              */
/* ------------------------------------------------------------------ */

/* Las del usuario (con «Remove»), la fila «Add your own station…» y las sugeridas por grupos
   (emisoras-sugeridas.txt: «## Grupo» y «+nombre|info|url»), con «+ Add» o «✓ Added». Por páginas. */
#define SUGERIDAS "/mnt/us/kap/emisoras-sugeridas.txt"
#define ED_Y 236
#define ED_FIN (1202 - 12)
#define ED_SECCION 72
#define ED_FILA 120
#define ED_PROPIA 112
#define ED_VACIA 96

typedef enum { I_SECCION, I_MIA, I_VACIA, I_PROPIA, I_SUG } Tipo;
typedef struct { Tipo t; int i; } Item;   /* i: en emis (I_MIA), en sug (I_SUG) o el grupo (I_SECCION, -1 = las tuyas) */

static Emisora sug[64];
static int sug_g[64], n_sug;
static char grupos[16][64];
static int n_grupos;
static Item items[160];
static int n_items, pag_ini[64], n_pags, ed_pag, editando;
static void leer_sugeridas(void) {
    n_sug = n_grupos = 0;
    FILE *f = fopen(SUGERIDAS, "r");
    if (!f) return;
    char l[1100];
    while (n_sug < 64 && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "##", 2)) {
            if (n_grupos == 16) break;
            char *g = l + 2;
            while (*g == ' ') g++;
            snprintf(grupos[n_grupos++], sizeof grupos[0], "%s", g);
            continue;
        }
        if (l[0] == '#') continue;
        char *p = l[0] == '+' ? l + 1 : l;
        char *a = strchr(p, '|');
        if (!a || a == p) continue;
        char *b = strchr(a + 1, '|');
        if (!b || !b[1]) continue;
        *a = *b = 0;
        if (!n_grupos) snprintf(grupos[n_grupos++], sizeof grupos[0], "%s", "");
        snprintf(sug[n_sug].nombre, sizeof sug[0].nombre, "%s", p);
        snprintf(sug[n_sug].info, sizeof sug[0].info, "%s", a + 1);
        snprintf(sug[n_sug].url, sizeof sug[0].url, "%s", b + 1);
        sug_g[n_sug++] = n_grupos - 1;
    }
    fclose(f);
}

/* Índice en la lista del usuario, o -1 */
static int indice_de(const char *url) {
    for (int i = 0; i < n_emis; i++) if (!strcmp(emis[i].url, url)) return i;
    return -1;
}

static int es_sugerida(const char *url) {
    for (int i = 0; i < n_sug; i++) if (!strcmp(sug[i].url, url)) return 1;
    return 0;
}

/* Sin «|» ni saltos (romperían la línea) */
static void limpio(FILE *f, const char *s) {
    for (; *s; s++) fputc(*s == '|' || *s == '\r' || *s == '\n' ? ' ' : *s, f);
}

/* Guarda la lista y se lo dice a kapd (la emisora que suena sigue, con su índice nuevo) */
static int guardar(void) {
    FILE *f = fopen(EMISORAS ".tmp", "w");
    if (!f) return 0;
    fputs("# KAP radio stations: name|info|url (one per line; # starts a comment).\n"
          "# Edited by KAP (Radio → Edit). Streams must be AAC or HE-AAC, over http or https.\n", f);
    for (int i = 0; i < n_emis; i++) {
        limpio(f, emis[i].nombre); fputc('|', f);
        limpio(f, emis[i].info); fputc('|', f);
        limpio(f, emis[i].url); fputc('\n', f);
    }
    if (fclose(f) != 0 || rename(EMISORAS ".tmp", EMISORAS) != 0) {
        remove(EMISORAS ".tmp");
        return 0;
    }
    mandar("stations");
    return 1;
}

static int anadir(const Emisora *e) {
    if (indice_de(e->url) >= 0) return 1;
    if (n_emis >= 64) return 0;
    emis[n_emis++] = *e;
    if (guardar()) return 1;
    n_emis--;
    return 0;
}

static void quitar(const char *url) {
    int i = indice_de(url);
    if (i < 0) return;
    Emisora copia[64];
    int n = n_emis;
    memcpy(copia, emis, sizeof copia);
    memmove(&emis[i], &emis[i + 1], (size_t)(n_emis - i - 1) * sizeof emis[0]);
    n_emis--;
    if (!guardar()) {   /* no se pudo: la lista queda como estaba */
        memcpy(emis, copia, sizeof copia);
        n_emis = n;
        avisar("Could not save the station list.");
    }
}

static int alto_item(const Item *it) {
    switch (it->t) {
    case I_SECCION: return ED_SECCION;
    case I_PROPIA: return ED_PROPIA;
    case I_VACIA: return ED_VACIA;
    default: return ED_FILA;
    }
}

static void armar_items(void) {
    n_items = 0;
    items[n_items++] = (Item){I_SECCION, -1};
    for (int i = 0; i < n_emis; i++) items[n_items++] = (Item){I_MIA, i};
    if (!n_emis) items[n_items++] = (Item){I_VACIA, 0};
    items[n_items++] = (Item){I_PROPIA, 0};
    int g = -1;
    for (int i = 0; i < n_sug && n_items < 158; i++) {
        if (sug_g[i] != g) { g = sug_g[i]; items[n_items++] = (Item){I_SECCION, g}; }
        items[n_items++] = (Item){I_SUG, i};
    }
    /* páginas: un rótulo no se queda solo al pie */
    n_pags = 0;
    int usado = 0;
    for (int i = 0; i < n_items; i++) {
        int h = alto_item(&items[i]);
        int need = h + (items[i].t == I_SECCION && i + 1 < n_items ? alto_item(&items[i + 1]) : 0);
        if (!n_pags || (usado > 0 && usado + need > ED_FIN - ED_Y)) {
            if (n_pags < 64) pag_ini[n_pags++] = i;
            usado = 0;
        }
        usado += h;
    }
    if (ed_pag >= n_pags) ed_pag = n_pags - 1;
    if (ed_pag < 0) ed_pag = 0;
}

/* -- diálogos (kap_dialogo.c) -- */

static char quitar_url[600];

static void quitar_si(void) {
    quitar(quitar_url);
    construir();
}

/* Quitar una propia (no está en las sugeridas): se pierde su dirección, así que se pregunta */
static void preguntar_quitar(const Emisora *em) {
    char b[900];
    snprintf(quitar_url, sizeof quitar_url, "%s", em->url);
    snprintf(b, sizeof b, tr("Remove “%s”?\n\nTo add it again you will need its address."), em->nombre);
    dlg_confirmar(b, "Remove", quitar_si);
}

/* Añadir la propia: nombre y dirección; se añade y se pone para probarla */
static const char *propia_hecha(const char *const *v) {
    static char b[300];
    char nombre[160], url[600];
    const char *n = v[0], *u = v[1];
    while (*n == ' ') n++;
    snprintf(nombre, sizeof nombre, "%s", n);
    size_t k = strlen(nombre);
    while (k && nombre[k - 1] == ' ') nombre[--k] = 0;
    k = 0;   /* la dirección sin espacios */
    for (; *u && k < sizeof url - 1; u++) if (*u != ' ' && *u != '\t') url[k++] = *u;
    url[k] = 0;
    const char *h = !strncmp(url, "http://", 7) ? url + 7 : !strncmp(url, "https://", 8) ? url + 8 : NULL;
    if (!*nombre || !h || !*h || *h == '/') return "Type a name and an address that starts with http:// or https://";
    if (indice_de(url) >= 0) return "That station is already in your list.";
    Emisora em;
    snprintf(em.nombre, sizeof em.nombre, "%s", nombre);
    snprintf(em.info, sizeof em.info, "%s · AAC", tr("Your station"));
    snprintf(em.url, sizeof em.url, "%s", url);
    if (!anadir(&em)) return "Could not save the station list.";
    /* ponerla: así se ve enseguida si conecta («LIVE») o no («No connection») */
    char o[32];
    snprintf(o, sizeof o, "station %d", indice_de(url) + 1);
    mandar(o);
    construir();
    snprintf(b, sizeof b, tr("“%s” added. Playing it to test it."), nombre);
    avisar_largo(b);
    return NULL;
}

static void anadir_propia(void) {
    static const char *pistas[] = {"Name", "http://…"};
    dlg_pedir("Add your own station", "The stream must be AAC or HE-AAC (not MP3), over http or https.",
              2, pistas, NULL, "Add", propia_hecha);
}

/* -- la lista -- */

static void al_volver(lv_event_t *e) {
    (void)e;
    editando = 0;
    leer_emisoras();
    pagina_puesta = 0;
    construir();
}

static void al_ed_pagina(lv_event_t *e) {
    int p = ed_pag + (int)(intptr_t)lv_event_get_user_data(e);
    if (p < 0 || p >= n_pags) return;
    ed_pag = p;
    construir();
}

static void al_ed_poner(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_emis || (i == suena() && en_vivo())) return;
    char o[32];
    snprintf(o, sizeof o, "station %d", i + 1);
    poner(o);
}

static void al_ed_quitar(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_emis) return;
    if (!es_sugerida(emis[i].url)) { preguntar_quitar(&emis[i]); return; }
    quitar(emis[i].url);
    construir();
}

static void al_ed_sug(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_sug) return;
    if (indice_de(sug[i].url) >= 0) quitar(sug[i].url);
    else if (!anadir(&sug[i])) avisar("Could not save the station list.");
    construir();
}

static void al_propia(lv_event_t *e) { (void)e; anadir_propia(); }

static void ed_fila(int y, const Emisora *em, int sonando, lv_event_cb_t cb_fila, int tipo, lv_event_cb_t cb_pild, int idx) {
    lv_obj_t *f = boton(pan, 32, y, 1008, ED_FILA, 28, sonando ? GRIS_CLARO : BLANCO, cb_fila, (void *)(intptr_t)idx);
    int32_t w = U(1008 - 24 - 24 - 24) - pildora_accion(f, tipo, cb_pild, (void *)(intptr_t)idx);
    const lv_font_t *fn = sonando ? f_r_fila_s : f_r_fila;
    lv_obj_t *n = texto(f, fn, NEGRO, em->nombre);
    lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(n, w, lv_font_get_line_height(fn));
    lv_obj_set_pos(n, U(24), U(16));
    lv_obj_t *d = texto(f, f_mini_s, GRIS_TEXTO, em->info);
    lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(d, w, lv_font_get_line_height(f_mini_s));
    lv_obj_set_pos(d, U(24), U(70));
    if (!sonando) {
        lv_obj_t *r = caja(pan, 56, y + ED_FILA - 2, 960, 2);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r, GRIS_CLARO, 0);
    }
}

static void construir_editor(void) {
    armar_items();
    lv_obj_t *at = boton(pan, 32, 84, 10, 56, 20, BLANCO, al_volver, NULL);
    lv_obj_set_width(at, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(at, U(16), 0);
    lv_obj_center(texto(at, f_atras, NEGRO, "‹  Radio"));
    lv_obj_t *t = texto(pan, f_can_titulo, NEGRO, "Stations");
    lv_obj_set_pos(t, U(48), U(144));

    int on = suena();
    int y = ED_Y;
    int fin = ed_pag + 1 < n_pags ? pag_ini[ed_pag + 1] : n_items;
    char b[200];
    for (int k = pag_ini[ed_pag]; k < fin; k++) {
        const Item *it = &items[k];
        if (it->t == I_SECCION) {
            if (it->i < 0) snprintf(b, sizeof b, tr("Your stations · %d"), n_emis);
            else if (*grupos[it->i]) snprintf(b, sizeof b, "%s · %s", tr("Suggested"), tr(grupos[it->i]));
            else snprintf(b, sizeof b, "%s", tr("Suggested"));
            lv_obj_t *l = texto(pan, f_r_cab, GRIS_TEXTO, b);
            lv_obj_set_pos(l, U(56), U(y + ED_SECCION - 44));
        } else if (it->t == I_VACIA) {
            lv_obj_t *l = texto(pan, f_dato, GRIS_TEXTO, "Your list is empty: add stations from the suggestions below.");
            lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_size(l, U(960), lv_font_get_line_height(f_dato));
            lv_obj_set_pos(l, U(56), U(y + 28));
        } else if (it->t == I_PROPIA) {
            lv_obj_t *p = boton(pan, 32, y + 12, 1008, 88, 44, GRIS_CLARO, al_propia, NULL);
            lv_obj_center(texto(p, f_chip, NEGRO, "+  Add your own station…"));
        } else if (it->t == I_MIA) {
            ed_fila(y, &emis[it->i], it->i == on, al_ed_poner, 0, al_ed_quitar, it->i);
        } else {
            ed_fila(y, &sug[it->i], 0, al_ed_sug, indice_de(sug[it->i].url) >= 0 ? 1 : 2, al_ed_sug, it->i);
        }
        y += alto_item(it);
    }

    /* páginas: «‹ Previous», «Page 1 of 5», «Next ›» */
    int y_pag = 1202;
    if (ed_pag > 0) {
        lv_obj_t *pa = boton(pan, 32, y_pag, 260, 88, 28, BLANCO, al_ed_pagina, (void *)(intptr_t)-1);
        lv_obj_center(texto(pa, f_pag, NEGRO, "‹  Previous"));
    }
    lv_obj_t *pp = caja(pan, 0, y_pag + 14, 10, 60);
    lv_obj_set_width(pp, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(pp, U(24), 0);
    lv_obj_set_style_radius(pp, U(28), 0);
    lv_obj_set_style_bg_opa(pp, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(pp, GRIS_CLARO, 0);
    snprintf(b, sizeof b, tr("Page %d of %d"), ed_pag + 1, n_pags);
    lv_obj_center(texto(pp, f_pag, NEGRO, b));
    lv_obj_align(pp, LV_ALIGN_TOP_MID, 0, U(y_pag + 14));
    if (ed_pag < n_pags - 1) {
        lv_obj_t *ns = boton(pan, 1040 - 260, y_pag, 260, 88, 28, BLANCO, al_ed_pagina, (void *)(intptr_t)1);
        lv_obj_center(texto(ns, f_pag, NEGRO, "Next  ›"));
    }
    p_emisora = on;
    p_suena = st.radio;
}

static void al_editar(lv_event_t *e) {
    (void)e;
    leer_emisoras();
    leer_sugeridas();
    editando = 1;
    ed_pag = 0;
    construir();
}

static void al_gesto(lv_event_t *e) {
    (void)e;
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
    if (editando) {
        int q = ed_pag + (d == LV_DIR_LEFT ? 1 : d == LV_DIR_RIGHT ? -1 : 0);
        if (q < 0 || q >= n_pags || q == ed_pag) return;
        ed_pag = q;
        construir();
        return;
    }
    int p = pagina + (d == LV_DIR_LEFT ? 1 : d == LV_DIR_RIGHT ? -1 : 0);
    if (p < 0 || p >= paginas || p == pagina) return;
    pagina = p;
    construir();
}

/* El estado de la tarjeta: la etiqueta (negra si suena) y «12:30 listened» */
static void pintar_estado(void) {
    const char *t = "Stopped";
    int on = suena() >= 0;
    if (on) {
        if (!strcmp(st.state, "playing")) t = "LIVE";
        else if (!strcmp(st.state, "connecting")) t = "Connecting…";
        else if (!strcmp(st.state, "error")) t = "No connection";
    }
    int vivo = en_vivo();
    poner_texto(r_estado_t, t);
    lv_obj_set_style_bg_color(r_estado, vivo ? NEGRO : BLANCO, 0);
    lv_obj_set_style_text_color(r_estado_t, vivo ? BLANCO : NEGRO, 0);
    char b[48] = "", c[16];
    if (vivo) {
        tiempo_txt(c, sizeof c, st.pos);
        snprintf(b, sizeof b, tr("%s listened"), c);
    }
    poner_texto(r_oidos, b);
    p_oidos = vivo ? (int)st.pos / 30 : -1;
    icono_cambiar(r_play, vivo || (on && !strcmp(st.state, "connecting")) ? IC_PAUSA : IC_PLAY);
    p_estado_n = (int)vivo * 2 + on + (!strcmp(st.state, "connecting") ? 4 : 0) + (!strcmp(st.state, "error") ? 8 : 0);
}

static void pintar_vol(void) {
    char b[32];
    snprintf(b, sizeof b, tr("Volume %d %%"), st.vol);
    poner_texto(r_vol, b);
    p_vol = st.vol;
}

static void construir(void) {
    lv_obj_clean(pan);
    if (editando) { construir_editor(); return; }
    int on = suena();

    /* título y volumen */
    lv_obj_t *t = texto(pan, f_can_titulo, NEGRO, "Radio");
    lv_obj_set_pos(t, U(48), U(88));
    lv_obj_t *s = texto(pan, f_can_sub, GRIS_TEXTO, "Internet radio · needs Wi-Fi");
    lv_obj_set_pos(s, U(48), U(162));
    lv_obj_t *v = boton(pan, 784, 100, 240, 88, -1, BLANCO, abrir_volumen, NULL);
    lv_obj_set_style_border_width(v, U(3), 0);
    lv_obj_set_style_border_color(v, GRIS_BORDE, 0);
    r_vol = texto(v, f_chip, NEGRO, "");
    lv_obj_center(r_vol);
    pintar_vol();

    /* la tarjeta de la emisora */
    lv_obj_t *c = caja(pan, 32, 240, 1008, 256);
    lv_obj_set_style_radius(c, U(48), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, GRIS_CLARO, 0);
    lv_obj_t *cara = caja(c, 36, 32, 192, 192);
    lv_obj_set_style_radius(cara, U(40), 0);
    lv_obj_set_style_bg_opa(cara, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(cara, BLANCO, 0);
    const Emisora *e = n_emis ? &emis[on >= 0 ? on : ultima()] : NULL;
    /* el logo de la emisora (logos/<nombre>.png o .jpg), si no el icono de radio */
    const lv_image_dsc_t *logo = e ? portada_emisora(e->nombre, U(192)) : NULL;
    if (logo) {
        lv_obj_set_style_clip_corner(cara, true, 0);
        lv_obj_t *im = lv_image_create(cara);
        lv_image_set_src(im, logo);
        lv_obj_set_pos(im, 0, 0);
    } else
        lv_obj_center(icono(cara, IC_RADIO_G, 88, 88, GRIS_NOTA));
    lv_obj_t *nom = texto(c, f_r_nombre, NEGRO, e ? e->nombre : "No stations");
    lv_label_set_long_mode(nom, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(nom, U(1008 - 264 - 36));
    lv_obj_set_pos(nom, U(264), U(40));
    lv_obj_t *inf = texto(c, f_dato, GRIS_TEXTO, e ? e->info : "");
    lv_label_set_long_mode(inf, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(inf, U(1008 - 264 - 36));
    lv_obj_set_pos(inf, U(264), U(112));
    r_estado = caja(c, 264, 164, 10, 48);
    lv_obj_set_width(r_estado, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(r_estado, U(20), 0);
    lv_obj_set_style_radius(r_estado, U(24), 0);
    lv_obj_set_style_bg_opa(r_estado, LV_OPA_COVER, 0);
    r_estado_t = texto(r_estado, f_r_estado, NEGRO, "");
    lv_obj_center(r_estado_t);
    r_oidos = texto(c, f_mini_s, GRIS_TEXTO, "");
    lv_obj_align_to(r_oidos, r_estado, LV_ALIGN_OUT_RIGHT_MID, U(20), 0);

    /* anterior, play / detener, siguiente */
    lv_obj_t *b = boton(pan, 232, 541, 120, 120, -1, BLANCO, al_ant, NULL);
    lv_obj_center(icono(b, IC_ANT, 44, 44, NEGRO));
    b = boton(pan, 425, 530, 222, 142, -1, NEGRO, al_play, NULL);
    lv_obj_set_style_bg_color(b, GRIS_TEXTO, LV_STATE_PRESSED);
    r_play = icono(b, IC_PLAY, 40, 40, BLANCO);
    lv_obj_center(r_play);
    b = boton(pan, 720, 541, 120, 120, -1, BLANCO, al_sig, NULL);
    lv_obj_center(icono(b, IC_SIG, 44, 44, NEGRO));
    pintar_estado();
    /* el estado cambia de ancho: «12:30 listened» va detrás */
    lv_obj_update_layout(r_estado);
    lv_obj_set_pos(r_oidos, lv_obj_get_x(r_estado) + lv_obj_get_width(r_estado) + U(20), U(164 + 10));

    /* emisoras */
    por_pagina = (1302 - 12 - Y_FILAS) / FILA;
    paginas = n_emis ? (n_emis + por_pagina - 1) / por_pagina : 1;
    if (!pagina_puesta && on >= 0) pagina = on / por_pagina;
    pagina_puesta = 1;
    if (pagina >= paginas) pagina = paginas - 1;
    char cab[64];
    if (paginas > 1) snprintf(cab, sizeof cab, tr("STATIONS  ·  page %d of %d"), pagina + 1, paginas);
    else snprintf(cab, sizeof cab, "%s", tr("STATIONS"));
    lv_obj_t *h = texto(pan, f_r_cab, GRIS_TEXTO, cab);
    lv_obj_set_pos(h, U(56), U(722));
    lv_obj_t *ed = boton(pan, 940, 708, 100, 58, 28, GRIS_CLARO, al_editar, NULL);
    lv_obj_center(texto(ed, f_pag, NEGRO, "Edit"));

    int y = Y_FILAS;
    char fmt[200];
    for (int i = pagina * por_pagina; i < n_emis && i < (pagina + 1) * por_pagina; i++, y += FILA) {
        int es = i == on;
        lv_obj_t *f = boton(pan, 32, y, 1008, FILA, 28, es ? NEGRO : BLANCO, al_emisora, (void *)(intptr_t)i);
        if (es) lv_obj_set_style_bg_color(f, GRIS_TEXTO, LV_STATE_PRESSED);
        formato(emis[i].info, fmt, sizeof fmt);
        lv_obj_t *d = texto(f, f_mini_s, es ? BLANCO : GRIS_TEXTO, fmt);
        lv_obj_align(d, LV_ALIGN_RIGHT_MID, -U(24), 0);
        lv_obj_update_layout(d);
        lv_obj_t *n = texto(f, es ? f_r_fila_s : f_r_fila, es ? BLANCO : NEGRO, emis[i].nombre);
        lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(n, U(1008 - 48 - 16) - lv_obj_get_width(d));
        lv_obj_align(n, LV_ALIGN_LEFT_MID, U(24), 0);
        if (!es) {
            lv_obj_t *r = caja(pan, 56, y + FILA - 2, 960, 2);
            lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(r, GRIS_CLARO, 0);
        }
    }
    if (!n_emis) {
        lv_obj_t *l = texto(pan, f_dato, GRIS_TEXTO, "No stations: add some with Edit.");
        lv_obj_set_pos(l, U(56), U(Y_FILAS + 28));
    }
    p_emisora = on;
    p_suena = st.radio;
}

lv_obj_t *rad_crear(lv_obj_t *padre) {
    pan = caja(padre, 0, 0, 1072, 1302);
    lv_obj_set_clickable(pan, true); /* para deslizar de lado (pasar página) */
    lv_obj_set_gesture_bubble(pan, false); /* el deslizamiento se queda aquí (no sube a la pantalla) */
    lv_obj_add_event_cb(pan, al_gesto, LV_EVENT_GESTURE, NULL);
    lv_obj_set_hidden(pan, true);
    return pan;
}

void rad_mostrar(void) {
    leer_emisoras();
    pagina_puesta = 0;
    construir();
}

/* Cada segundo (y tras cada toque): solo lo que cambió */
void rad_tick(void) {
    if (!pan || lv_obj_is_hidden(pan)) return;
    if (editando) {   /* en «Edit» solo cambia qué emisora suena */
        if (suena() != p_emisora || st.radio != p_suena) construir();
        return;
    }
    if (suena() != p_emisora || st.radio != p_suena) { construir(); return; }
    if (st.vol != p_vol) pintar_vol();
    int vivo = en_vivo(), on = suena() >= 0;
    int n = vivo * 2 + on + (!strcmp(st.state, "connecting") ? 4 : 0) + (!strcmp(st.state, "error") ? 8 : 0);
    /* «listened» cada 30 s, como la app (cada repintado gasta) */
    if (n != p_estado_n || (vivo && (int)st.pos / 30 != p_oidos)) {
        pintar_estado();
        lv_obj_update_layout(r_estado);
        lv_obj_set_x(r_oidos, lv_obj_get_x(r_estado) + lv_obj_get_width(r_estado) + U(20));
    }
}
