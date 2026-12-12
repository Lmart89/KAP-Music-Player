/*
 * Teclado en pantalla para el Kindle, con la distribución y el comportamiento
 * del teclado de Folio (folio_src/folio_keyboard.lua), sobre un lv_buttonmatrix.
 *
 *   letras   q w e r t y u i o p / a s d f g h j k l ñ / ⇧ z x c v b n m ⌫ / 123 , espacio . ↵
 *   123, #+= números y signos, dos capas
 *
 *   ⇧            una mayúscula → bloqueo de mayúsculas → apagado; al empezar
 *                una frase la mayúscula se pone sola
 *   mantener     una letra o signo muestra sus variantes (á à ä…, ¿, «»…);
 *                soltar sobre una, o tocarla
 *   ⌫ mantenido  borra seguido y, pasado un rato, palabra por palabra
 *   espacio      dos espacios tras una palabra escriben «. »; arrastrar a lo
 *                largo del espacio mueve el cursor
 *
 * Para la tinta: teclas planas, sin sombras ni transiciones; al pulsar solo se
 * engruesa el borde y LVGL refresca solo esa tecla. El teclado entero se
 * repinta solo cuando cambia de cara (capa o mayúsculas).
 *
 * Las flechas (⇧ ⇪ ⌫ ↵) no están en Noto Sans: se usan los símbolos de LVGL,
 * que salen de la Montserrat de respaldo.
 */
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "teclado_kindle.h"

#define SHIFT   LV_SYMBOL_UP
#define BLOQUEO LV_SYMBOL_UPLOAD   /* flecha sobre una raya: parecida a ⇪ */
#define BORRAR  LV_SYMBOL_BACKSPACE
#define INTRO   LV_SYMBOL_NEW_LINE
#define ESPACIO " "

enum { LETRAS, NUM, SIM };

/* Atributos: ancho en unidades (una letra = 2, la fila mide 20) */
#define TECLA  (2 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT)
#define ANCHA  (3 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT)
#define TBORRA 3  /* al pulsar y repitiendo mientras se mantiene */
#define TESPAC (10 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT)
#define ESPECIAL LV_BUTTONMATRIX_CTRL_CUSTOM_1 /* fondo gris */

static const char *const MIN[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "ñ", "\n",
    SHIFT, "z", "x", "c", "v", "b", "n", "m", BORRAR, "\n",
    "123", ",", ESPACIO, ".", INTRO, ""};
static const char *const MAY[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ñ", "\n",
    SHIFT, "Z", "X", "C", "V", "B", "N", "M", BORRAR, "\n",
    "123", ",", ESPACIO, ".", INTRO, ""};
static const char *const NUMS[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "-", "/", ":", ";", "(", ")", "$", "&", "@", "\"", "\n",
    "#+=", ".", ",", "?", "!", "'", "¿", "¡", BORRAR, "\n",
    "ABC", ",", ESPACIO, ".", INTRO, ""};
static const char *const SIMS[] = {
    "[", "]", "{", "}", "#", "%", "^", "*", "+", "=", "\n",
    "_", "\\", "|", "~", "<", ">", "€", "£", "¥", "•", "\n",
    "123", "…", "«", "»", "—", "–", "°", "§", BORRAR, "\n",
    "ABC", ",", ESPACIO, ".", INTRO, ""};

/* Los atributos son iguales en las tres capas: 10 / 10 / 1+7+1 / 5 teclas */
static const lv_buttonmatrix_ctrl_t CTRL[] = {
    TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA,
    TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA,
    ANCHA | ESPECIAL, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TECLA, TBORRA | ESPECIAL,
    ANCHA | ESPECIAL, TECLA, TESPAC, TECLA, ANCHA | ESPECIAL};
#define ID_SHIFT 20
#define ID_BORRAR 28
#define ID_ESPACIO 31

/* Lo que ofrece mantener una tecla (como en Folio) */
static const struct { const char *tecla; const char *v[7]; } VARIANTES[] = {
    {"a", {"á", "à", "ä", "â", "ã", "ª"}}, {"e", {"é", "è", "ë", "ê", "€"}},
    {"i", {"í", "ì", "ï", "î"}},           {"o", {"ó", "ò", "ö", "ô", "õ", "º"}},
    {"u", {"ú", "ù", "ü", "û"}},           {"n", {"ñ"}},
    {"c", {"ç", "©"}},                     {"s", {"ß", "§"}},
    {"?", {"¿"}},                          {"!", {"¡"}},
    {".", {"…", "·"}},                     {",", {";", ":"}},
    {"-", {"—", "–", "_"}},                {"\"", {"«", "»", "“", "”"}},
    {"'", {"‘", "’"}},                     {"0", {"°"}},
    {"1", {"¹", "½"}},                     {"2", {"²"}},
    {"3", {"³"}},                          {"$", {"€", "£", "¥"}},
};

/* Mayúsculas de las letras acentuadas (toupper solo sabe ASCII) */
static const char *const PARES[][2] = {
    {"á", "Á"}, {"à", "À"}, {"ä", "Ä"}, {"â", "Â"}, {"ã", "Ã"}, {"é", "É"}, {"è", "È"},
    {"ë", "Ë"}, {"ê", "Ê"}, {"í", "Í"}, {"ì", "Ì"}, {"ï", "Ï"}, {"î", "Î"}, {"ó", "Ó"},
    {"ò", "Ò"}, {"ö", "Ö"}, {"ô", "Ô"}, {"õ", "Õ"}, {"ú", "Ú"}, {"ù", "Ù"}, {"ü", "Ü"},
    {"û", "Û"}, {"ñ", "Ñ"}, {"ç", "Ç"},
};

static const char *mayuscula(const char *s) {
    for (unsigned i = 0; i < sizeof PARES / sizeof PARES[0]; i++)
        if (!strcmp(s, PARES[i][0])) return PARES[i][1];
    return s;
}

/* ------------------------------------------------------------------ */

static lv_obj_t *kt;            /* la matriz */
static lv_obj_t *campo;         /* el campo de texto que recibe */
static lv_obj_t *globo;         /* capa de variantes (en lv_layer_top) */
static lv_obj_t *globo_fila;
static const lv_font_t *f_letra;
static int capa = LETRAS;
static int mayus = 0;           /* 0 apagado, 1 una mayúscula, 2 bloqueo */
static const char *mapa[40];    /* copia de la capa actual (cambia ⇧/⇪) */
static int tras_largo = 0;      /* la pulsación larga abrió el globo: no escribir al soltar */
static int repeticiones = 0;    /* de ⌫ mantenido */
static int en_espacio = 0, movido = 0;
static int32_t x_espacio;

static void poner_cara_ya(void);
static int cara_pendiente = 0;

static void aplicar_cara(void *d) {
    (void)d;
    cara_pendiente = 0;
    if (kt) poner_cara_ya();
}

/* El mapa no se cambia dentro de un evento de la propia matriz (que aún lo está
   usando): se aplaza a después del evento. */
static void poner_cara(void) {
    if (cara_pendiente) return;
    cara_pendiente = 1;
    lv_async_call(aplicar_cara, NULL);
}

static void poner_cara_ya(void) {
    const char *const *base = capa == NUM ? NUMS : capa == SIM ? SIMS : mayus ? MAY : MIN;
    int i = 0;
    for (; base[i][0]; i++) mapa[i] = base[i];
    mapa[i] = "";
    if (capa == LETRAS) mapa[ID_SHIFT + 2] = mayus == 2 ? BLOQUEO : SHIFT; /* +2 por los "\n" */
    lv_buttonmatrix_set_map(kt, mapa);
    lv_buttonmatrix_set_ctrl_map(kt, CTRL);
    if (capa == LETRAS && mayus)
        lv_buttonmatrix_set_button_ctrl(kt, ID_SHIFT, LV_BUTTONMATRIX_CTRL_CHECKED);
}

/* Texto del campo y posición en bytes del cursor */
static const char *antes_del_cursor(size_t *bytes) {
    const char *t = lv_textarea_get_text(campo);
    uint32_t cur = lv_textarea_get_cursor_pos(campo);
    size_t b = 0;
    for (uint32_t n = 0; t[b] && n < cur; n++) {
        b++;
        while ((t[b] & 0xC0) == 0x80) b++;
    }
    *bytes = b;
    return t;
}

/* ¿El cursor está donde empieza una frase (inicio, o tras . ? ! … y espacio)? */
static int inicio_frase(void) {
    if (!campo) return 0;
    size_t i;
    const char *t = antes_del_cursor(&i);
    if (i == 0) return 1;
    if (t[i - 1] == '\n') return 1;
    if (t[i - 1] != ' ') return 0;
    size_t j = i - 1;
    while (j > 0 && t[j - 1] == ' ') j--;
    if (j == 0) return 1;
    char c = t[j - 1];
    if (c == '.' || c == '?' || c == '!' || c == '\n') return 1;
    return j >= 3 && !memcmp(t + j - 3, "…", 3);
}

/* Tras escribir: mayúscula sola al empezar una frase (sin tocar el bloqueo) */
static void revisar_mayus(void) {
    if (mayus == 2 || capa != LETRAS) return;
    int antes = mayus;
    mayus = inicio_frase();
    if (antes != mayus) poner_cara();
}

static void escribir(const char *s) {
    if (!campo) return;
    lv_textarea_add_text(campo, s);
    if (mayus == 1) { mayus = 0; poner_cara(); }
    revisar_mayus();
}

static void borrar_palabra(void) {
    size_t i;
    const char *t = antes_del_cursor(&i);
    while (i > 0 && t[i - 1] == ' ') { lv_textarea_delete_char(campo); t = antes_del_cursor(&i); }
    while (i > 0 && t[i - 1] != ' ' && t[i - 1] != '\n') { lv_textarea_delete_char(campo); t = antes_del_cursor(&i); }
}

static void espacio(void) {
    size_t i;
    const char *t = antes_del_cursor(&i);
    /* dos espacios tras una palabra: «. » */
    if (i >= 2 && t[i - 1] == ' ' && !strchr(" \n.,;:!?-", t[i - 2]) &&
        !(i >= 3 && (!memcmp(t + i - 3, "¿", 2) || !memcmp(t + i - 3, "¡", 2)))) {
        lv_textarea_delete_char(campo);
        lv_textarea_add_text(campo, ". ");
    } else {
        lv_textarea_add_text(campo, " ");
    }
    revisar_mayus();
}

/* --- Globo de variantes ------------------------------------------- */

static void cerrar_globo(void) {
    if (!globo) return;
    lv_obj_delete_async(globo);  /* se cierra desde sus propios eventos */
    globo = globo_fila = NULL;
}

static void al_elegir_variante(lv_event_t *e) {
    const char *s = lv_event_get_user_data(e);
    cerrar_globo();
    escribir(s);
}

static void al_tocar_fuera(lv_event_t *e) {
    if (lv_event_get_target(e) == globo) cerrar_globo();
}

static int abrir_globo(const char *tecla, const lv_point_t *p) {
    char min[8];
    snprintf(min, sizeof min, "%s", tecla);
    /* la tecla puede venir en mayúscula: buscar por su minúscula ASCII */
    if (min[0] >= 'A' && min[0] <= 'Z' && !min[1]) min[0] = (char)(min[0] - 'A' + 'a');
    const char *const *v = NULL;
    for (unsigned i = 0; i < sizeof VARIANTES / sizeof VARIANTES[0]; i++)
        if (!strcmp(min, VARIANTES[i].tecla)) { v = VARIANTES[i].v; break; }
    if (!v) return 0;
    int n = 0;
    while (n < 7 && v[n]) n++;

    /* capa transparente a pantalla completa: tocar fuera cierra */
    globo = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(globo);
    lv_obj_set_size(globo, LV_PCT(100), LV_PCT(100));
    lv_obj_add_event_cb(globo, al_tocar_fuera, LV_EVENT_CLICKED, NULL);

    int32_t celda = lv_obj_get_width(kt) / 10;
    int32_t alto = celda * 6 / 5;
    globo_fila = lv_obj_create(globo);
    lv_obj_remove_style_all(globo_fila);
    lv_obj_set_style_bg_color(globo_fila, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(globo_fila, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(globo_fila, lv_dpx(10), 0);
    lv_obj_set_size(globo_fila, celda * n, alto);
    lv_obj_set_flex_flow(globo_fila, LV_FLEX_FLOW_ROW);
    int32_t x = p->x - celda * n / 2;
    int32_t ancho_pant = lv_obj_get_width(lv_layer_top());
    if (x < 0) x = 0;
    if (x + celda * n > ancho_pant) x = ancho_pant - celda * n;
    lv_obj_set_pos(globo_fila, x, p->y - alto - celda);

    for (int i = 0; i < n; i++) {
        const char *s = mayus ? mayuscula(v[i]) : v[i];
        lv_obj_t *c = lv_obj_create(globo_fila);
        lv_obj_remove_style_all(c);
        lv_obj_set_size(c, celda, alto);
        lv_obj_add_event_cb(c, al_elegir_variante, LV_EVENT_CLICKED, (void *)s);
        lv_obj_t *l = lv_label_create(c);
        lv_label_set_text(l, s);
        lv_obj_set_style_text_color(l, lv_color_white(), 0);
        lv_obj_set_style_text_font(l, f_letra, 0);
        lv_obj_center(l);
    }
    return 1;
}

/* Si el dedo se suelta sobre una variante, se escribe esa */
static void soltar_sobre_globo(const lv_point_t *p) {
    if (!globo_fila) return;
    lv_area_t a;
    lv_obj_get_coords(globo_fila, &a);
    if (p->x < a.x1 || p->x > a.x2 || p->y < a.y1 || p->y > a.y2) return; /* sigue abierto para tocar */
    uint32_t n = lv_obj_get_child_count(globo_fila);
    uint32_t i = (uint32_t)(p->x - a.x1) * n / (uint32_t)lv_area_get_width(&a);
    if (i >= n) i = n - 1;
    lv_obj_send_event(lv_obj_get_child(globo_fila, (int32_t)i), LV_EVENT_CLICKED, NULL);
}

/* --- Eventos de la matriz ----------------------------------------- */

static void al_teclado(lv_event_t *e) {
    lv_event_code_t cod = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t p = {0, 0};
    if (indev) lv_indev_get_point(indev, &p);
    uint32_t id = lv_buttonmatrix_get_selected_button(kt);

    if (cod == LV_EVENT_PRESSED) {
        tras_largo = 0;
        repeticiones = 0;
        movido = 0;
        en_espacio = id == ID_ESPACIO;
        x_espacio = p.x;
    } else if (cod == LV_EVENT_PRESSING && en_espacio && campo) {
        /* arrastrar a lo largo del espacio mueve el cursor, letra a letra */
        int32_t paso = lv_obj_get_width(kt) / 20;
        while (p.x - x_espacio >= paso) { lv_textarea_cursor_right(campo); x_espacio += paso; movido = 1; }
        while (x_espacio - p.x >= paso) { lv_textarea_cursor_left(campo); x_espacio -= paso; movido = 1; }
    } else if (cod == LV_EVENT_LONG_PRESSED) {
        if (id == LV_BUTTONMATRIX_BUTTON_NONE || en_espacio) return;
        const char *t = lv_buttonmatrix_get_button_text(kt, id);
        if (t && abrir_globo(t, &p)) tras_largo = 1;
    } else if (cod == LV_EVENT_RELEASED) {
        if (tras_largo) soltar_sobre_globo(&p);
        en_espacio = 0;
        tras_largo = 0;
    } else if (cod == LV_EVENT_VALUE_CHANGED) {
        id = *(uint32_t *)lv_event_get_param(e);
        if (tras_largo || !campo) return;
        const char *t = lv_buttonmatrix_get_button_text(kt, id);
        if (!t) return;
        if (id == ID_BORRAR) {
            /* ⌫ mantenido: letra a letra y, tras ~1,5 s, palabra a palabra */
            if (++repeticiones > 15) borrar_palabra();
            else lv_textarea_delete_char(campo);
            revisar_mayus();
        } else if (id == ID_ESPACIO) {
            if (!movido) espacio();
        } else if (!strcmp(t, INTRO)) {
            if (lv_textarea_get_one_line(campo)) lv_obj_send_event(kt, LV_EVENT_READY, NULL);
            else { lv_textarea_add_text(campo, "\n"); revisar_mayus(); }
        } else if (capa == LETRAS && id == ID_SHIFT) {
            mayus = (mayus + 1) % 3;
            poner_cara();
        } else if (!strcmp(t, "123")) {
            capa = NUM; poner_cara();
        } else if (!strcmp(t, "#+=")) {
            capa = SIM; poner_cara();
        } else if (!strcmp(t, "ABC")) {
            capa = LETRAS; mayus = 0; poner_cara(); revisar_mayus();
        } else {
            escribir(t);
        }
    }
}

/* Teclas especiales en gris y borde grueso en la pulsada (no hay estilo por
   tecla: se cambia al dibujar) */
static void al_dibujar(lv_event_t *e) {
    lv_draw_task_t *t = lv_event_get_draw_task(e);
    lv_draw_dsc_base_t *b = lv_draw_task_get_draw_dsc(t);
    if (b->part != LV_PART_ITEMS) return;
    uint32_t id = b->id1;
    if (lv_draw_task_get_type(t) == LV_DRAW_TASK_TYPE_BORDER) {
        if (lv_obj_has_state(kt, LV_STATE_PRESSED) && id == lv_buttonmatrix_get_selected_button(kt)) {
            lv_draw_border_dsc_t *bd = lv_draw_task_get_border_dsc(t);
            bd->width = lv_dpx(3);
            bd->color = lv_color_black();
        }
        return;
    }
    if (lv_draw_task_get_type(t) != LV_DRAW_TASK_TYPE_FILL) return;
    if (id >= sizeof CTRL / sizeof CTRL[0] || !(CTRL[id] & ESPECIAL)) return;
    if (lv_buttonmatrix_has_button_ctrl(kt, id, LV_BUTTONMATRIX_CTRL_CHECKED)) return;
    lv_draw_task_get_fill_dsc(t)->color = lv_color_hex(0xC8C8C8);
}

lv_obj_t *kt_crear(lv_obj_t *padre, const lv_font_t *letra, const lv_font_t *especial) {
    f_letra = letra;
    kt = lv_buttonmatrix_create(padre);
    lv_obj_set_click_focusable(kt, false);  /* no quita el foco al campo */
    lv_obj_set_send_draw_task_events(kt, true);
    capa = LETRAS;
    mayus = 0;
    poner_cara();

    int32_t alto_tecla = lv_dpx(56), hueco = lv_dpx(3), margen = lv_dpx(4);
    lv_obj_set_size(kt, LV_PCT(100), 4 * alto_tecla + 3 * hueco + 2 * margen);

    /* fondo: gris claro con una raya arriba */
    lv_obj_set_style_bg_color(kt, lv_color_hex(0xE8E8E8), 0);
    lv_obj_set_style_bg_opa(kt, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(kt, 0, 0);
    lv_obj_set_style_border_side(kt, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(kt, 1, 0);
    lv_obj_set_style_border_color(kt, lv_color_hex(0x808080), 0);
    lv_obj_set_style_pad_all(kt, margen, 0);
    lv_obj_set_style_pad_row(kt, hueco, 0);
    lv_obj_set_style_pad_column(kt, hueco, 0);
    lv_obj_set_style_text_font(kt, especial, 0);

    /* teclas: blancas, borde fino gris, sin sombra ni transición. Se quitan los
       estilos del tema (traen transiciones); no vale lv_obj_set_style_transition
       con NULL: LVGL lee la transición sin comprobarla y se cae al pulsar */
    lv_obj_remove_style(kt, NULL, LV_PART_ITEMS | LV_STATE_ANY);
    lv_obj_set_style_bg_color(kt, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(kt, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_text_color(kt, lv_color_black(), LV_PART_ITEMS);
    lv_obj_set_style_text_font(kt, letra, LV_PART_ITEMS);
    lv_obj_set_style_radius(kt, lv_dpx(6), LV_PART_ITEMS);
    lv_obj_set_style_border_width(kt, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_color(kt, lv_color_hex(0x808080), LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(kt, 0, LV_PART_ITEMS);
    /* pulsada: el borde se engruesa, pero en al_dibujar y no con un estilo
       LV_STATE_PRESSED. Al pulsar, la matriz entera pasa a «pulsada» y, si
       algún estilo cambia con ese estado, LVGL la redibuja toda: la tinta
       refrescaba todo el teclado con cada tecla, al pulsar y al soltar. */
    /* mayúsculas puestas: negra con letra blanca */
    lv_obj_set_style_bg_color(kt, lv_color_black(), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(kt, lv_color_white(), LV_PART_ITEMS | LV_STATE_CHECKED);

    lv_obj_add_event_cb(kt, al_teclado, LV_EVENT_ALL, NULL);
    lv_obj_add_event_cb(kt, al_dibujar, LV_EVENT_DRAW_TASK_ADDED, NULL);
    return kt;
}

void kt_set_campo(lv_obj_t *teclado, lv_obj_t *ta) {
    (void)teclado;
    cerrar_globo();
    campo = ta;
    if (ta) {
        /* cursor fijo: el parpadeo sería un refresco de tinta cada 400 ms */
        lv_obj_set_style_anim_duration(ta, 0, LV_PART_CURSOR);
        lv_obj_set_style_anim_duration(ta, 0, LV_PART_CURSOR | LV_STATE_FOCUSED); /* el del tema */
        lv_textarea_set_cursor_pos(ta, lv_textarea_get_cursor_pos(ta)); /* para la animación */
    }
    capa = LETRAS;
    if (mayus != 2) mayus = inicio_frase();
    poner_cara();
}

lv_obj_t *kt_get_campo(lv_obj_t *teclado) {
    (void)teclado;
    return campo;
}

void kt_cerrar_globo(void) { cerrar_globo(); }
