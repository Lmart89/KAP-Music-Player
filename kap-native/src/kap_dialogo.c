/* KAP nativo: lo que va encima de las pestañas, compartido por Radio y Canciones.

   - dlg_confirmar: una pregunta con «Cancel» y un botón negro (quitar una emisora, borrar una lista).
   - dlg_elegir: una tarjeta abajo con opciones (los menús de mantener pulsado, «Add to playlist»).
   - dlg_pedir: uno o dos campos con el teclado a toda pantalla (nombre de lista, emisora propia).
     hecho() recibe los textos: devuelve NULL (se cierra) o el aviso que se pone en el diálogo.
   - pildora_accion: «Remove», «✓ Added» o «+ Add» a la derecha de una fila.
   Los textos van en inglés y se traducen al pintarlos (texto() y poner_texto() llaman a tr()). */
#include <stdio.h>
#include <string.h>

#include "kap_comun.h"
#include "teclado_kindle.h"

static lv_obj_t *capa, *teclado, *aviso, *campos[2];
static int n_campos;
static DlgHecho al_hecho;
static void (*al_si)(void);
static void (*al_elegida)(int);
static const lv_font_t *f_sim, *f_tit, *f_campo, *f_opc;

static void cargar_letras(void) {
    if (f_sim) return;
    f_tit = letra_inter(2, 44);
    f_campo = letra_inter(0, 34);
    f_opc = letra_inter(0, 32);
    static void *sim;
    static size_t n;
    if (!sim) sim = leer_archivo("symbols.ttf", &n);
    lv_font_t *f = sim ? lv_tiny_ttf_create_data(sim, n, U(28)) : NULL;
    f_sim = f ? f : f_pag;
}

const lv_font_t *letra_simbolos(void) { cargar_letras(); return f_sim; }

void dlg_cerrar(void) {
    if (!capa) return;
    if (teclado) { kt_cerrar_globo(); teclado = NULL; }
    lv_obj_delete_async(capa);
    capa = NULL;
}

int dlg_abierto(void) { return capa != NULL; }

static void al_cancelar(lv_event_t *e) { (void)e; dlg_cerrar(); }

static void al_fuera(lv_event_t *e) {
    if (lv_event_get_target_obj(e) == lv_event_get_current_target_obj(e)) dlg_cerrar();
}

lv_obj_t *boton_texto(lv_obj_t *padre, int x, int y, int w, int h, int oscuro, const char *t, lv_event_cb_t cb) {
    lv_obj_t *b = boton(padre, x, y, w, h, 28, oscuro ? NEGRO : BLANCO, cb, NULL);
    if (oscuro) lv_obj_set_style_bg_color(b, GRIS_TEXTO, LV_STATE_PRESSED);
    else {
        lv_obj_set_style_border_width(b, U(3), 0);
        lv_obj_set_style_border_color(b, GRIS_BORDE, 0);
    }
    lv_obj_center(texto(b, f_chip, oscuro ? BLANCO : NEGRO, t));
    return b;
}

/* La tarjeta de abajo, sobre las pestañas; tocar fuera la cierra */
static lv_obj_t *tarjeta(int alto) {
    dlg_cerrar();
    cargar_letras();
    capa = caja(lv_layer_top(), 0, 0, 1072, 1448);
    lv_obj_set_clickable(capa, true);
    lv_obj_add_event_cb(capa, al_fuera, LV_EVENT_CLICKED, NULL);
    lv_obj_t *t = caja(capa, 32, 1278 - alto, 1008, alto);
    lv_obj_set_clickable(t, true);
    lv_obj_set_style_radius(t, U(56), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(t, BLANCO, 0);
    lv_obj_set_style_border_width(t, U(3), 0);
    lv_obj_set_style_border_color(t, NEGRO, 0);
    return t;
}

/* ---- confirmar ---- */

static void al_ok(lv_event_t *e) {
    (void)e;
    void (*si)(void) = al_si;
    dlg_cerrar();
    if (si) si();
}

void dlg_confirmar(const char *txt, const char *ok, void (*si)(void)) {
    int alto = 380;
    lv_obj_t *t = tarjeta(alto);
    al_si = si;
    lv_obj_t *l = texto(t, f_dato, NEGRO, txt);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(l, U(1008 - 96));
    lv_obj_set_pos(l, U(48), U(48));
    boton_texto(t, 48, alto - 48 - 96 - 6, 440, 96, 0, "Cancel", al_cancelar);
    boton_texto(t, 1008 - 48 - 440 - 6, alto - 48 - 96 - 6, 440, 96, 1, ok, al_ok);
}

/* ---- elegir ---- */

static void al_opcion(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    void (*elegida)(int) = al_elegida;
    dlg_cerrar();
    if (elegida) elegida(i);
}

void dlg_elegir(const char *titulo, const char *const *opciones, int n, void (*elegida)(int)) {
    if (n > DLG_OPC_MAX) n = DLG_OPC_MAX;
    lv_obj_t *t = tarjeta(124 + n * 96 + 28);
    al_elegida = elegida;
    lv_obj_t *l = texto(t, f_tit, NEGRO, titulo);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(l, U(1008 - 40 - 120), lv_font_get_line_height(f_tit));
    lv_obj_set_pos(l, U(40), U(36));
    lv_obj_t *x = boton(t, 1008 - 40 - 88 + 12, 18, 88, 88, -1, BLANCO, al_cancelar, NULL);
    lv_obj_center(texto(x, f_sim, NEGRO, ""));
    for (int i = 0; i < n; i++) {
        lv_obj_t *f = boton(t, 16, 124 + i * 96, 1008 - 32 - 6, 96, 28, BLANCO, al_opcion, (void *)(intptr_t)i);
        lv_obj_t *o = texto(f, f_opc, NEGRO, opciones[i]);
        lv_label_set_long_mode(o, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(o, U(1008 - 32 - 6 - 56), lv_font_get_line_height(f_opc));
        lv_obj_align(o, LV_ALIGN_LEFT_MID, U(28), 0);
    }
}

/* ---- pedir textos con el teclado ---- */

static void campo_activo(lv_obj_t *ta) {
    for (int i = 0; i < n_campos; i++) lv_obj_remove_state(campos[i], LV_STATE_FOCUSED);
    lv_obj_add_state(ta, LV_STATE_FOCUSED);
    kt_set_campo(teclado, ta);
}

static void al_campo(lv_event_t *e) { campo_activo(lv_event_get_target_obj(e)); }

static void al_aceptar(lv_event_t *e) {
    (void)e;
    const char *v[2] = {"", ""};
    for (int i = 0; i < n_campos; i++) v[i] = lv_textarea_get_text(campos[i]);
    const char *malo = al_hecho ? al_hecho(v) : NULL;
    if (malo) { poner_texto(aviso, malo); return; }
    dlg_cerrar();
}

static void al_intro(lv_event_t *e) {
    (void)e;
    lv_obj_t *ta = kt_get_campo(teclado);
    if (n_campos == 2 && ta == campos[0]) campo_activo(campos[1]);
    else al_aceptar(NULL);
}

static lv_obj_t *campo(lv_obj_t *padre, int y, const char *pista, const char *inicial) {
    lv_obj_t *ta = lv_textarea_create(padre);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_placeholder_text(ta, tr(pista));
    if (inicial) lv_textarea_set_text(ta, inicial);
    lv_obj_set_pos(ta, U(48), U(y));
    lv_obj_set_size(ta, U(1072 - 96), U(100));
    lv_obj_set_style_text_font(ta, f_campo, 0);
    lv_obj_set_style_text_color(ta, NEGRO, 0);
    lv_obj_set_style_text_color(ta, GRIS_TEXTO, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_bg_color(ta, BLANCO, 0);
    lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ta, U(24), 0);
    lv_obj_set_style_border_width(ta, U(3), 0);
    lv_obj_set_style_border_color(ta, GRIS_BORDE, 0);
    lv_obj_set_style_border_color(ta, NEGRO, LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(ta, U(5), LV_STATE_FOCUSED);
    lv_obj_set_style_pad_hor(ta, U(24), 0);
    lv_obj_set_style_pad_ver(ta, U(26), 0);
    lv_obj_set_style_anim_duration(ta, 0, LV_PART_CURSOR);   /* sin parpadeo: cada parpadeo repinta */
    lv_obj_add_event_cb(ta, al_campo, LV_EVENT_CLICKED, NULL);
    return ta;
}

void dlg_pedir(const char *titulo, const char *explica, int n, const char *const *pistas,
               const char *const *iniciales, const char *boton_ok, DlgHecho hecho) {
    dlg_cerrar();
    cargar_letras();
    al_hecho = hecho;
    n_campos = n < 1 ? 1 : n > 2 ? 2 : n;
    capa = caja(lv_layer_top(), 0, 0, 1072, 1448);
    lv_obj_set_clickable(capa, true);
    lv_obj_set_style_bg_opa(capa, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(capa, BLANCO, 0);
    lv_obj_t *l = texto(capa, f_tit, NEGRO, titulo);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(l, U(1072 - 96), lv_font_get_line_height(f_tit));
    lv_obj_set_pos(l, U(48), U(72));
    int y = 170;
    if (explica && *explica) {
        l = texto(capa, f_dato, GRIS_TEXTO, explica);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_width(l, U(1072 - 96));
        lv_obj_set_pos(l, U(48), U(150));
        y = 270;
    }
    for (int i = 0; i < n_campos; i++, y += 130)
        campos[i] = campo(capa, y, pistas[i], iniciales ? iniciales[i] : NULL);
    y += 10;
    boton_texto(capa, 48, y, 470, 96, 0, "Cancel", al_cancelar);
    boton_texto(capa, 1072 - 48 - 470, y, 470, 96, 1, boton_ok, al_aceptar);
    aviso = texto(capa, f_chip, NEGRO, "");
    lv_label_set_long_mode(aviso, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(aviso, U(1072 - 96));
    lv_obj_set_pos(aviso, U(48), U(y + 140));
    /* las teclas especiales (mayúscula, borrar, intro) son LV_SYMBOL_*: Inter no los tiene */
    lv_font_t *let = (lv_font_t *)letra_inter(1, 40), *esp = (lv_font_t *)letra_inter(1, 30);
    let->fallback = &lv_font_montserrat_40;
    esp->fallback = &lv_font_montserrat_28;
    teclado = kt_crear(capa, let, esp);
    lv_obj_set_size(teclado, U(1072), U(540));
    lv_obj_set_pos(teclado, 0, U(1448 - 540));
    lv_obj_add_event_cb(teclado, al_intro, LV_EVENT_READY, NULL);
    campo_activo(campos[0]);
}

/* ---- la píldora de la derecha de una fila ---- */

int32_t pildora_accion(lv_obj_t *fila, int tipo, lv_event_cb_t cb, void *dato) {
    cargar_letras();
    lv_color_t fondo = tipo == PILD_ANADIR ? NEGRO : tipo == PILD_ANADIDA ? GRIS_CLARO : BLANCO;
    lv_obj_t *p = boton(fila, 0, 0, 10, 68, 34, fondo, cb, dato);
    lv_obj_set_width(p, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(p, U(28), 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(p, U(10), 0);
    if (tipo == PILD_QUITAR) {
        lv_obj_set_style_border_width(p, U(3), 0);
        lv_obj_set_style_border_color(p, GRIS_BORDE, 0);
    }
    if (tipo == PILD_ANADIR) lv_obj_set_style_bg_color(p, GRIS_TEXTO, LV_STATE_PRESSED);
    lv_color_t c = tipo == PILD_ANADIR ? BLANCO : tipo == PILD_ANADIDA ? GRIS_TEXTO : NEGRO;
    if (tipo != PILD_QUITAR) texto(p, f_sim, c, tipo == PILD_ANADIDA ? "" : "");
    texto(p, f_pag, c, tipo == PILD_QUITAR ? "Remove" : tipo == PILD_ANADIDA ? "Added" : "Add");
    lv_obj_align(p, LV_ALIGN_RIGHT_MID, -U(24), 0);
    lv_obj_update_layout(p);
    return lv_obj_get_width(p);
}
