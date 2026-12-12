/* KAP nativo: la pestaña «Canciones» (la biblioteca), copiada de la de la app de KOReader.

   Vistas: «All songs» (toda la música), «Albums» (las carpetas con MP3 propios) y
   «Playlists» (los .m3u de /mnt/us/kap/listas); tocar un álbum o una lista abre su detalle.
   Tocar una canción la pone a sonar dentro de esa vista (kapd cambia la cola) y lleva a
   «Sonando»; «Play» y «Shuffle» ponen toda la vista. Páginas en vez de desplazamiento (en tinta
   se ve mejor): «‹ Previous» / «Next ›» o deslizar de lado. Abajo, el reproductor pequeño.

   La biblioteca se lee igual que en kapd y en la app (mismo orden: por ruta, sin mayúsculas).
   Listas como en la app: «+ New playlist…»; en una lista, «Edit» (↑ ↓ ✕ en cada canción y
   Add songs / Rename / Delete playlist) y «Add songs» (toda la música con + Add / ✓ Added).
   Mantener pulsado: una canción o un álbum se añaden a una lista; una lista se renombra o borra.
   Aún no: duraciones. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "kap_comun.h"

#define DIR_LISTAS "/mnt/us/kap/listas"
#define PROFUNDIDAD 8
#define FILA 96

typedef struct { char *ruta, *titulo; } Cancion;
typedef struct { char *ruta, *nombre; int n, raiz; } Album;
typedef struct { char *nombre, *archivo; int n; } Lista;

static Cancion *todas;
static int n_todas, cap_todas;
static Album *albumes;
static int n_albumes, cap_albumes;
static Lista *listas;
static int n_listas;
static Cancion *vista;          /* las canciones de la vista de canciones que se ve */
static int n_vista;
static int vista_propia;        /* vista es una copia (álbum o lista), no «todas» */

typedef enum { V_TODAS, V_ALBUMES, V_LISTAS, V_ALBUM, V_LISTA, V_ELEGIR } Vista;
static Vista v = V_TODAS;
static int editando;   /* la lista abierta, en «Edit»: ↑ ↓ ✕ y Add songs / Rename / Delete */
static char sel_album[1024], sel_lista[512];  /* el álbum o la lista abiertos */
static int pagina = 0, paginas = 1, por_pagina = 1, pagina_puesta = 0;

static lv_obj_t *pan;
/* del reproductor pequeño, para el tick: el tiempo que va y el total van aparte (cada segundo
   solo se repinta el que va); el fondo de la franja se llena de gris más oscuro según avanza */
static lv_obj_t *m_tiempo, *m_total, *m_barra, *m_play;
#define MINI_W 1008
#define MINI_TOTAL_X 576   /* el total, alineado a la derecha hasta 24 antes del botón de pausa */
static char ruta_pintada[1024];       /* la canción que sonaba al pintar */
static int estado_pintado;

/* ------------------------------------------------------------------ */
/* Biblioteca                                                          */
/* ------------------------------------------------------------------ */

static const char *carpeta(void) { return *st.folder ? st.folder : "/mnt/us/music"; }

static int es_mp3(const char *n) {
    size_t k = strlen(n);
    return k > 4 && !strcasecmp(n + k - 4, ".mp3");
}

static void anadir_cancion(Cancion **l, int *n, int *cap, const char *ruta) {
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 64;
        *l = realloc(*l, sizeof **l * (size_t)*cap);
    }
    char t[512];
    titulo_de(ruta, t, sizeof t);
    (*l)[*n].ruta = strdup(ruta);
    (*l)[*n].titulo = strdup(t);
    (*n)++;
}

static void liberar_canciones(Cancion *l, int n) {
    for (int i = 0; i < n; i++) { free(l[i].ruta); free(l[i].titulo); }
    free(l);
}

/* Los MP3 de dir; con profundidad, también los de sus subcarpetas. Anota los álbumes. */
static void leer_carpeta(const char *dir, int prof, Cancion **l, int *n, int *cap, int anotar) {
    DIR *d = opendir(dir);
    if (!d) return;
    int propias = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char r[1024];
        snprintf(r, sizeof r, "%s/%s", dir, e->d_name);
        struct stat s;
        if (stat(r, &s)) continue;
        if (S_ISDIR(s.st_mode)) {
            if (prof > 0) leer_carpeta(r, prof - 1, l, n, cap, anotar);
        } else if (S_ISREG(s.st_mode) && es_mp3(e->d_name)) {
            anadir_cancion(l, n, cap, r);
            propias++;
        }
    }
    closedir(d);
    if (anotar && propias) {
        if (n_albumes == cap_albumes) {
            cap_albumes = cap_albumes ? cap_albumes * 2 : 16;
            albumes = realloc(albumes, sizeof *albumes * (size_t)cap_albumes);
        }
        const char *nom = strrchr(dir, '/');
        albumes[n_albumes].ruta = strdup(dir);
        albumes[n_albumes].nombre = strdup(nom ? nom + 1 : dir);
        albumes[n_albumes].n = propias;
        albumes[n_albumes].raiz = !strcmp(dir, carpeta());
        n_albumes++;
    }
}

static int por_ruta(const void *a, const void *b) {
    return strcasecmp(((const Cancion *)a)->ruta, ((const Cancion *)b)->ruta);
}

static int por_album(const void *a, const void *b) {
    const Album *x = a, *y = b;
    if (x->raiz != y->raiz) return y->raiz - x->raiz; /* las sueltas primero */
    return strcasecmp(x->ruta, y->ruta);
}

static int por_nombre(const void *a, const void *b) {
    return strcasecmp(((const Lista *)a)->nombre, ((const Lista *)b)->nombre);
}

/* Las rutas de una lista .m3u (relativas a la carpeta de música o absolutas), solo las que existen */
static void leer_lista(const char *archivo, Cancion **l, int *n, int *cap, int *total) {
    FILE *f = fopen(archivo, "r");
    if (total) *total = 0;
    if (!f) return;
    char linea[1100];
    int primera = 1;
    while (fgets(linea, sizeof linea, f)) {
        char *p = linea;
        if (primera && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
        primera = 0;
        p[strcspn(p, "\r\n")] = 0;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '#') continue;
        if (total) (*total)++;
        if (!l) continue;
        char r[1100];
        if (*p == '/') snprintf(r, sizeof r, "%s", p);
        else snprintf(r, sizeof r, "%s/%s", carpeta(), p);
        struct stat s;
        if (!stat(r, &s) && S_ISREG(s.st_mode)) anadir_cancion(l, n, cap, r);
    }
    fclose(f);
}

static void leer_listas(void);

static void leer_biblioteca(void) {
    liberar_canciones(todas, n_todas);
    todas = NULL;
    n_todas = cap_todas = 0;
    for (int i = 0; i < n_albumes; i++) { free(albumes[i].ruta); free(albumes[i].nombre); }
    n_albumes = 0;
    leer_carpeta(carpeta(), PROFUNDIDAD, &todas, &n_todas, &cap_todas, 1);
    qsort(todas, (size_t)n_todas, sizeof *todas, por_ruta);
    qsort(albumes, (size_t)n_albumes, sizeof *albumes, por_album);

    leer_listas();
}

/* Solo las listas (al editarlas no hace falta releer toda la música) */
static void leer_listas(void) {
    for (int i = 0; i < n_listas; i++) { free(listas[i].nombre); free(listas[i].archivo); }
    free(listas);
    listas = NULL;
    n_listas = 0;
    int cap = 0;
    DIR *d = opendir(DIR_LISTAS);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            size_t k = strlen(e->d_name);
            size_t ext = k > 4 && !strcasecmp(e->d_name + k - 4, ".m3u") ? 4
                       : k > 5 && !strcasecmp(e->d_name + k - 5, ".m3u8") ? 5 : 0;
            if (!ext) continue;
            if (n_listas == cap) {
                cap = cap ? cap * 2 : 8;
                listas = realloc(listas, sizeof *listas * (size_t)cap);
            }
            char a[700];
            snprintf(a, sizeof a, "%s/%s", DIR_LISTAS, e->d_name);
            listas[n_listas].archivo = strdup(a);
            listas[n_listas].nombre = strndup(e->d_name, k - ext);
            leer_lista(a, NULL, NULL, NULL, &listas[n_listas].n);
            n_listas++;
        }
        closedir(d);
    }
    qsort(listas, (size_t)n_listas, sizeof *listas, por_nombre);
}

static const Lista *lista_por_nombre(const char *nombre) {
    for (int i = 0; i < n_listas; i++) if (!strcmp(listas[i].nombre, nombre)) return &listas[i];
    return NULL;
}

static const Lista *lista_abierta(void) { return lista_por_nombre(sel_lista); }

/* ------------------------------------------------------------------ */
/* Listas: crear, renombrar, eliminar, añadir, quitar, mover (como la app) */
/* ------------------------------------------------------------------ */

/* Las rutas de una lista tal cual (también las que ya no existen), absolutas */
static int rutas_de(const char *archivo, char ***out) {
    *out = NULL;
    int n = 0, cap = 0;
    FILE *f = fopen(archivo, "r");
    if (!f) return 0;
    char linea[1100];
    int primera = 1;
    while (fgets(linea, sizeof linea, f)) {
        char *p = linea;
        if (primera && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
        primera = 0;
        p[strcspn(p, "\r\n")] = 0;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '#') continue;
        if (n == cap) { cap = cap ? cap * 2 : 32; *out = realloc(*out, sizeof **out * (size_t)cap); }
        char r[1100];
        if (*p == '/') snprintf(r, sizeof r, "%s", p);
        else snprintf(r, sizeof r, "%s/%s", carpeta(), p);
        (*out)[n++] = strdup(r);
    }
    fclose(f);
    return n;
}

static void liberar_rutas(char **r, int n) {
    for (int i = 0; i < n; i++) free(r[i]);
    free(r);
}

static int hay_ruta(char **r, int n, const char *ruta) {
    for (int i = 0; i < n; i++) if (!strcmp(r[i], ruta)) return i;
    return -1;
}

static int existe(const char *ruta) { struct stat s; return !stat(ruta, &s); }

static int es_la_que_suena(const char *archivo) {
    return !strcmp(st.source, "list") && !strcmp(st.source_arg, archivo);
}

/* Guarda (rutas relativas a la carpeta de música cuando están dentro). Si suena, kapd la relee. */
static int guardar_lista(const char *archivo, char **r, int n) {
    mkdir(DIR_LISTAS, 0755);
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", archivo);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fputs("#EXTM3U\n", f);
    size_t k = strlen(carpeta());
    for (int i = 0; i < n; i++) {
        const char *p = r[i];
        if (!strncmp(p, carpeta(), k) && p[k] == '/') p += k + 1;
        fprintf(f, "%s\n", p);
    }
    if (fclose(f) != 0 || rename(tmp, archivo) != 0) { remove(tmp); return 0; }
    if (es_la_que_suena(archivo)) mandar("refresh");
    return 1;
}

/* Un nombre de lista válido (sin / ni caracteres raros); 0 si no sirve */
static int limpiar_nombre(const char *in, char *out, size_t n) {
    size_t k = 0;
    int esp = 1;
    for (; *in && k < n - 1; in++) {
        unsigned char c = (unsigned char)*in;
        if (c < 32 || strchr("/\\:*?\"<>|", c)) c = ' ';
        if (c == ' ') { if (esp) continue; esp = 1; } else esp = 0;
        out[k++] = (char)c;
    }
    while (k && out[k - 1] == ' ') k--;
    out[k] = 0;
    return k && out[0] != '.';
}

/* Añade al final las que no están. Devuelve cuántas se añadieron, o -1 */
static int anadir_a(const char *archivo, char *const *nuevas, int n_nuevas) {
    char **r;
    int n = rutas_de(archivo, &r), k = 0;
    for (int i = 0; i < n_nuevas; i++) {
        if (hay_ruta(r, n, nuevas[i]) >= 0) continue;
        r = realloc(r, sizeof *r * (size_t)(n + 1));
        r[n++] = strdup(nuevas[i]);
        k++;
    }
    if (k && !guardar_lista(archivo, r, n)) k = -1;
    liberar_rutas(r, n);
    return k;
}

static int quitar_de(const char *archivo, const char *ruta) {
    char **r;
    int n = rutas_de(archivo, &r), m = 0;
    for (int i = 0; i < n; i++) {
        if (!strcmp(r[i], ruta)) free(r[i]);
        else r[m++] = r[i];
    }
    int ok = guardar_lista(archivo, r, m);
    liberar_rutas(r, m);
    return ok;
}

/* Sube (−1) o baja (+1); las que ya no existen no cuentan como vecinas (no se ven) */
static int mover_en(const char *archivo, const char *ruta, int paso) {
    char **r;
    int n = rutas_de(archivo, &r), ok = 0;
    int i = hay_ruta(r, n, ruta), j = i + paso;
    while (i >= 0 && j >= 0 && j < n && !existe(r[j])) j += paso;
    if (i >= 0 && j >= 0 && j < n) {
        char *t = r[i]; r[i] = r[j]; r[j] = t;
        ok = guardar_lista(archivo, r, n);
    }
    liberar_rutas(r, n);
    return ok;
}

/* Prepara las canciones de la vista (para las vistas de canciones) */
static void preparar_vista(void) {
    if (vista_propia) liberar_canciones(vista, n_vista);
    vista = NULL;
    n_vista = 0;
    vista_propia = 0;
    if (v == V_TODAS) { vista = todas; n_vista = n_todas; return; }
    int cap = 0;
    vista_propia = 1;
    if (v == V_ALBUM) {
        leer_carpeta(sel_album, 0, &vista, &n_vista, &cap, 0);
        qsort(vista, (size_t)n_vista, sizeof *vista, por_ruta);
    } else if (v == V_LISTA) {
        const Lista *l = lista_abierta();
        if (l) leer_lista(l->archivo, &vista, &n_vista, &cap, NULL);
    }
}

/* De dónde sale la cola de esta vista, para kapd */
static void fuente(const char **tipo, const char **arg) {
    *tipo = "all";
    *arg = "";
    if (v == V_ALBUM) { *tipo = "folder"; *arg = sel_album; }
    else if (v == V_LISTA) {
        const Lista *l = lista_abierta();
        if (l) { *tipo = "list"; *arg = l->archivo; }
    }
}

/* ¿Suena esta fuente? (para marcar el álbum o la lista) */
static int suena_fuente(const char *tipo, const char *arg) {
    if (st.radio || !*st.path) return 0;
    if (strcmp(st.state, "playing") && strcmp(st.state, "paused")) return 0;
    return !strcmp(st.source, tipo) && !strcmp(st.source_arg, arg);
}

/* ------------------------------------------------------------------ */
/* Reproducir desde la biblioteca                                      */
/* ------------------------------------------------------------------ */

/* a_sonando: ir a Playing (Play, Shuffle, Play del álbum). Una canción tocada en la lista deja
   la lista a la vista, para poder elegir otra mientras suena. */
static void tocar_en(const char *tipo, const char *arg, const char *ruta, int a_sonando) {
    char o[1200], r[256];
    if (con_kapd && (strcmp(st.source, tipo) || strcmp(st.source_arg, arg))) {
        if (!strcmp(tipo, "all")) snprintf(o, sizeof o, "source all");
        else snprintf(o, sizeof o, "source %s %s", tipo, arg);
        kapd_orden(o, r, sizeof r);
    }
    snprintf(o, sizeof o, "play 0 %s", ruta);
    mandar(o);
    if (a_sonando) ir_pestana(0);
}

/* ¿Lo que tiene kapd cargado (sonando, en pausa o parado) es lo de esta vista? */
static int es_esta_fuente(void) {
    const char *tipo, *arg;
    fuente(&tipo, &arg);
    return !st.radio && !strcmp(st.source, tipo) && (!strcmp(tipo, "all") || !strcmp(st.source_arg, arg));
}

/* Una canción de esta vista, sin cambiar de pestaña: la primera, o una al azar con Shuffle */
static void empezar_vista(void) {
    if (!n_vista) return;
    const char *tipo, *arg;
    fuente(&tipo, &arg);
    tocar_en(tipo, arg, vista[st.aleatorio ? rand() % n_vista : 0].ruta, 0);
}

static void can_cabecera(void);

/* ------------------------------------------------------------------ */
/* Pintar                                                              */
/* ------------------------------------------------------------------ */

static void construir(void);

static void ir_vista(Vista nv) {
    v = nv;
    pagina = 0;
    pagina_puesta = 0;
    construir();
}

static void al_segmento(lv_event_t *e) {
    Vista nv = (Vista)(intptr_t)lv_event_get_user_data(e);
    if (nv != v) ir_vista(nv);
}

static void al_atras(lv_event_t *e) {
    (void)e;
    if (v == V_ELEGIR) { ir_vista(V_LISTA); return; }   /* de elegir canciones: a la lista, aún editando */
    editando = 0;
    ir_vista(v == V_ALBUM ? V_ALBUMES : V_LISTAS);
}
/* Play / Pause / Resume: se queda en la lista. Con esta vista ya cargada en kapd, «toggle»
   pausa, sigue, o (parado) vuelve a poner la última canción; si no, empieza esta vista. */
static void al_play(lv_event_t *e) {
    (void)e;
    if (es_esta_fuente()) mandar("toggle");
    else empezar_vista();
    can_cabecera();
}

/* Shuffle: enciende o apaga el orden al azar (vale desde la próxima canción). Si al
   encenderlo no suena nada, empieza una canción al azar de esta vista. */
static void al_aleatorio(lv_event_t *e) {
    (void)e;
    int nuevo = !st.aleatorio;
    mandar(nuevo ? "shuffle 1" : "shuffle 0");
    if (nuevo && !sonando_ahora() && strcmp(st.state, "paused")) empezar_vista();
    can_cabecera();
}

static void al_cancion(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_vista) return;
    const char *tipo, *arg;
    fuente(&tipo, &arg);
    tocar_en(tipo, arg, vista[i].ruta, 0);
}

static void al_album(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_albumes) return;
    snprintf(sel_album, sizeof sel_album, "%s", albumes[i].ruta);
    ir_vista(V_ALBUM);
}

static void al_lista(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_listas) return;
    snprintf(sel_lista, sizeof sel_lista, "%s", listas[i].nombre);
    ir_vista(V_LISTA);
}

/* ---- diálogos de listas (kap_dialogo.c) ---- */

static void abrir_editando(const char *nombre) {
    snprintf(sel_lista, sizeof sel_lista, "%s", nombre);
    editando = 1;
    ir_vista(V_LISTA);
}

/* Nueva lista: pide el nombre; luego(nombre) al crearla */
static void (*nueva_luego)(const char *);

static const char *nueva_hecha(const char *const *val) {
    static char m[700];
    char n[256], a[700];
    if (!limpiar_nombre(val[0], n, sizeof n)) return "Type a name for the playlist.";
    snprintf(a, sizeof a, "%s/%s.m3u", DIR_LISTAS, n);
    if (existe(a) || lista_por_nombre(n)) {
        snprintf(m, sizeof m, tr("There is already a playlist called “%s”."), n);
        return m;
    }
    if (!guardar_lista(a, NULL, 0)) return "Could not save the playlist.";
    leer_listas();
    if (nueva_luego) nueva_luego(n);
    return NULL;
}

static void nueva_lista(void (*luego)(const char *)) {
    static const char *pistas[] = {"Name"};
    nueva_luego = luego;
    dlg_pedir("New playlist", NULL, 1, pistas, NULL, "Create", nueva_hecha);
}

static void al_nueva(lv_event_t *e) { (void)e; nueva_lista(abrir_editando); }

/* Renombrar */
static char ren_viejo[256];

static const char *ren_hecha(const char *const *val) {
    static char m[700];
    char n[256], a[700];
    if (!limpiar_nombre(val[0], n, sizeof n)) return "Type a name for the playlist.";
    const Lista *l = lista_por_nombre(ren_viejo);
    if (!l || !strcmp(n, ren_viejo)) return NULL;
    const char *ext = strrchr(l->archivo, '.');
    snprintf(a, sizeof a, "%s/%s%s", DIR_LISTAS, n, ext ? ext : ".m3u");
    if ((existe(a) || lista_por_nombre(n)) && strcasecmp(n, ren_viejo)) {
        snprintf(m, sizeof m, tr("There is already a playlist called “%s”."), n);
        return m;
    }
    if (rename(l->archivo, a) != 0) return "Could not save the playlist.";
    if (es_la_que_suena(l->archivo)) {   /* si sonaba, kapd sigue con el archivo nuevo */
        char o[800];
        snprintf(o, sizeof o, "source list %s", a);
        mandar(o);
    }
    if (!strcmp(sel_lista, ren_viejo)) snprintf(sel_lista, sizeof sel_lista, "%s", n);
    leer_listas();
    construir();
    return NULL;
}

static void renombrar(const char *nombre) {
    static const char *pistas[] = {"Name"};
    const char *ini[] = {nombre};
    snprintf(ren_viejo, sizeof ren_viejo, "%s", nombre);
    dlg_pedir("Rename playlist", NULL, 1, pistas, ini, "Rename", ren_hecha);
}

/* Eliminar (las canciones se quedan) */
static char elim_nombre[256];

static void elim_si(void) {
    const Lista *l = lista_por_nombre(elim_nombre);
    if (!l) return;
    int sonaba = es_la_que_suena(l->archivo);
    if (remove(l->archivo) != 0) { avisar("Could not delete the playlist."); return; }
    if (sonaba) mandar("source all");   /* la música sigue con toda la música */
    if (v == V_LISTA || v == V_ELEGIR) { v = V_LISTAS; editando = 0; pagina = 0; }
    leer_listas();
    construir();
}

static void eliminar(const char *nombre) {
    char b[800];
    snprintf(elim_nombre, sizeof elim_nombre, "%s", nombre);
    snprintf(b, sizeof b, tr("Delete the playlist “%s”?\n\nThe songs stay in your music folder."), nombre);
    dlg_confirmar(b, "Delete", elim_si);
}

/* Añadir canciones a una lista que se elige (o a una nueva) */
static char **pend;
static int n_pend;

static void pendientes(char *const *r, int n) {
    liberar_rutas(pend, n_pend);
    pend = malloc(sizeof *pend * (size_t)(n ? n : 1));
    for (int i = 0; i < n; i++) pend[i] = strdup(r[i]);
    n_pend = n;
}

static void anadir_pendientes(const char *nombre) {
    const Lista *l = lista_por_nombre(nombre);
    char b[700];
    int k = l ? anadir_a(l->archivo, pend, n_pend) : -1;
    if (k < 0) { avisar("Could not save the playlist."); return; }
    if (k == 0) snprintf(b, sizeof b, tr("Already in “%s”."), nombre);
    else if (k == 1) snprintf(b, sizeof b, tr("Added to “%s”."), nombre);
    else snprintf(b, sizeof b, tr("%d songs added to “%s”."), k, nombre);
    avisar(b);
    leer_listas();
    construir();
}

static int n_opc_listas;

static void al_lista_elegida(int i) {
    if (i < n_opc_listas) anadir_pendientes(listas[i].nombre);
    else nueva_lista(anadir_pendientes);
}

static void elegir_lista(void) {
    const char *o[DLG_OPC_MAX];
    n_opc_listas = n_listas < DLG_OPC_MAX - 1 ? n_listas : DLG_OPC_MAX - 1;
    for (int i = 0; i < n_opc_listas; i++) o[i] = listas[i].nombre;
    o[n_opc_listas] = "+  New playlist…";
    dlg_elegir("Add to playlist", o, n_opc_listas + 1, al_lista_elegida);
}

/* ---- mantener pulsado: los menús ---- */

static char menu_ruta[1024], menu_nombre[256];

static void al_menu_cancion(int i) {
    if (i == 0) {
        char *r[] = {menu_ruta};
        pendientes(r, 1);
        elegir_lista();
    } else {
        const Lista *l = lista_abierta();
        if (l && !quitar_de(l->archivo, menu_ruta)) avisar("Could not save the playlist.");
        leer_listas();
        construir();
    }
}

static void al_mantener_cancion(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_vista || editando) return;
    snprintf(menu_ruta, sizeof menu_ruta, "%s", vista[i].ruta);
    const char *o[] = {"Add to playlist…", "Remove from this playlist"};
    dlg_elegir(vista[i].titulo, o, v == V_LISTA ? 2 : 1, al_menu_cancion);
}

static void al_menu_album(int i) {
    Cancion *l = NULL;
    int n = 0, cap = 0;
    leer_carpeta(menu_ruta, 0, &l, &n, &cap, 0);
    qsort(l, (size_t)n, sizeof *l, por_ruta);
    if (n && i == 0) tocar_en("folder", menu_ruta, l[0].ruta, 1);
    else if (n) {
        char **r = malloc(sizeof *r * (size_t)n);
        for (int k = 0; k < n; k++) r[k] = l[k].ruta;
        pendientes(r, n);
        free(r);
        elegir_lista();
    }
    liberar_canciones(l, n);
}

static void al_mantener_album(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_albumes) return;
    snprintf(menu_ruta, sizeof menu_ruta, "%s", albumes[i].ruta);
    const char *o[] = {"Play", "Add album to playlist…"};
    dlg_elegir(albumes[i].raiz ? "Songs not in a folder" : albumes[i].nombre, o, 2, al_menu_album);
}

static void al_menu_lista(int i) {
    if (i == 0) renombrar(menu_nombre);
    else eliminar(menu_nombre);
}

static void al_mantener_lista(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= n_listas) return;
    snprintf(menu_nombre, sizeof menu_nombre, "%s", listas[i].nombre);
    const char *o[] = {"Rename", "Delete playlist"};
    dlg_elegir(listas[i].nombre, o, 2, al_menu_lista);
}

/* Tocar hace lo de siempre; mantener abre el menú (tocar va en SHORT_CLICKED: CLICKED llega
   también al soltar tras mantener) */
static void con_mantener(lv_obj_t *b, lv_event_cb_t tocar, lv_event_cb_t mantener, int i) {
    lv_obj_remove_event_cb(b, tocar);
    lv_obj_add_event_cb(b, tocar, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)i);
    lv_obj_add_event_cb(b, mantener, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
}

/* ---- editar la lista abierta ---- */

static void al_editar(lv_event_t *e) { (void)e; editando = 1; construir(); }
static void al_listo(lv_event_t *e) { (void)e; editando = 0; construir(); }
static void al_anadir_canciones(lv_event_t *e) { (void)e; ir_vista(V_ELEGIR); }
static void al_renombrar(lv_event_t *e) { (void)e; renombrar(sel_lista); }
static void al_eliminar(lv_event_t *e) { (void)e; eliminar(sel_lista); }

/* ↑ ↓ ✕ de una canción: dato = índice * 4 + (0 sube, 1 baja, 2 quita) */
static void al_editar_cancion(lv_event_t *e) {
    int d = (int)(intptr_t)lv_event_get_user_data(e), i = d / 4, que = d % 4;
    const Lista *l = lista_abierta();
    if (!l || i < 0 || i >= n_vista) return;
    int ok = que == 2 ? quitar_de(l->archivo, vista[i].ruta) : mover_en(l->archivo, vista[i].ruta, que ? 1 : -1);
    if (!ok && que == 2) avisar("Could not save the playlist.");
    leer_listas();
    construir();
}

static void pasar(int paso) {
    int p = pagina + paso;
    if (p < 0 || p >= paginas) return;
    pagina = p;
    construir();
}

static void al_pagina(lv_event_t *e) { pasar((int)(intptr_t)lv_event_get_user_data(e)); }

static void al_gesto(lv_event_t *e) {
    (void)e;
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
    if (d == LV_DIR_LEFT) pasar(1);
    else if (d == LV_DIR_RIGHT) pasar(-1);
}

static void al_mini(lv_event_t *e) { (void)e; ir_pestana(0); }
static void al_mini_play(lv_event_t *e) { (void)e; mandar("toggle"); can_tick(); }
static void al_mini_sig(lv_event_t *e) { (void)e; mandar("next"); can_tick(); }

static int32_t ancho_texto(const char *t, const lv_font_t *f) {
    lv_point_t p;
    lv_text_get_size(&p, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

/* Una píldora: negra (llena) o con borde gris; ancho según el texto */
static lv_obj_t *pildora(lv_obj_t *padre, const char *t, int llena, lv_event_cb_t cb, void *dato) {
    lv_obj_t *b = boton(padre, 0, 0, 10, 88, -1, llena ? NEGRO : BLANCO, cb, dato);
    lv_obj_set_width(b, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(b, U(32), 0);
    if (llena) lv_obj_set_style_bg_color(b, GRIS_TEXTO, LV_STATE_PRESSED);
    else {
        lv_obj_set_style_border_width(b, U(3), 0);
        lv_obj_set_style_border_color(b, GRIS_BORDE, 0);
    }
    lv_obj_t *l = texto(b, f_chip, llena ? BLANCO : NEGRO, t);
    lv_obj_center(l);
    return b;
}

/* Los botones de la cabecera, para cambiarlos sin rehacer la pantalla (NULL si no están) */
static lv_obj_t *h_play_ic, *h_play_t, *h_shuf, *h_shuf_t;
static int h_pintado = -1;

/* Lo que dicen: 0 Play, 1 Pause (suena esta vista), 2 Resume (en pausa); +4 con Shuffle */
static int h_estado(void) {
    int m = 0;
    if (es_esta_fuente() && *st.path) {
        if (!strcmp(st.state, "playing")) m = 1;
        else if (!strcmp(st.state, "paused")) m = 2;
    }
    return m + (st.aleatorio ? 4 : 0);
}

static void can_cabecera(void) {
    if (!h_play_t) return;
    int m = h_estado();
    if (m == h_pintado) return;
    h_pintado = m;
    static const char *const TXT[] = {"Play", "Pause", "Resume"};
    lv_label_set_text(h_play_t, tr(TXT[m & 3]));
    icono_cambiar(h_play_ic, (m & 3) == 1 ? IC_PAUSA_P : IC_PLAY_P);
    int on = (m & 4) != 0;   /* Shuffle encendido: píldora negra */
    lv_obj_set_style_bg_color(h_shuf, on ? NEGRO : BLANCO, 0);
    lv_obj_set_style_bg_color(h_shuf, on ? GRIS_TEXTO : GRIS_CLARO, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(h_shuf, on ? NEGRO : GRIS_BORDE, 0);   /* (mismo ancho: no se mueve) */
    lv_obj_set_style_text_color(h_shuf_t, on ? BLANCO : NEGRO, 0);
}

/* «Play» con su triángulo; del ancho de la palabra más larga, para no moverse al cambiar */
static lv_obj_t *pildora_play(lv_obj_t *padre) {
    lv_obj_t *b = pildora(padre, "Play", 1, al_play, NULL);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    lv_obj_t *ic = icono(b, IC_PLAY_P, 28, 28, BLANCO);
    lv_obj_set_style_pad_left(b, U(28), 0);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, U(40), 0);
    int32_t w = 0;
    const char *pal[] = {"Play", "Pause", "Resume"};
    for (int i = 0; i < 3; i++) {
        int32_t a = ancho_texto(tr(pal[i]), f_chip);
        if (a > w) w = a;
    }
    lv_obj_set_width(b, U(28 + 40 + 32) + w);
    h_play_ic = ic;
    h_play_t = l;
    return b;
}

/* Una fila: a la izquierda un número o un icono, el nombre, y un dato a la derecha */
static lv_obj_t *fila(lv_obj_t *padre, int y, const char *num, Icono ic, int con_icono, const char *nombre,
                      const char *dato, int activa, lv_event_cb_t cb, int idx) {
    lv_obj_t *b = boton(padre, 32, y, 1008, FILA, 28, activa ? GRIS_CLARO : BLANCO, cb, (void *)(intptr_t)idx);
    int x = 24;
    if (activa) {
        lv_obj_t *n = icono(b, IC_NOTITA, 36, 36, NEGRO);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, U(x + 6), 0);
    } else if (con_icono) {
        lv_obj_t *n = icono(b, ic, 36, 36, GRIS_TEXTO);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, U(x + 6), 0);
    } else {
        lv_obj_t *n = texto(b, f_dato, GRIS_TEXTO, num);
        lv_obj_set_width(n, U(48));
        lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, U(x), 0);
    }
    int ancho_dato = 0;
    if (dato && *dato) {
        lv_obj_t *d = texto(b, f_dato, GRIS_TEXTO, dato);
        lv_obj_align(d, LV_ALIGN_RIGHT_MID, -U(24), 0);
        ancho_dato = ancho_texto(dato, f_dato) + U(24);
    }
    lv_obj_t *t = texto(b, activa ? f_fila_s : f_fila, NEGRO, nombre);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(t, U(1008 - 24 - 48 - 28 - 24) - ancho_dato);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, U(x + 48 + 28), 0);
    if (!activa) {
        lv_obj_t *raya = caja(padre, 56, y + FILA - 2, 960, 2);
        lv_obj_set_style_bg_opa(raya, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(raya, GRIS_CLARO, 0);
    }
    return b;
}

static void cuantas(char *b, size_t n, int k);

/* Una celda de la cuadrícula de álbumes: la portada (o un cuadro gris con la carpeta), el nombre
   y cuántas canciones tiene */
static void celda(int x, int y, int h, int lado, int i) {
    Album *a = &albumes[i];
    int activa = suena_fuente("folder", a->ruta);
    lv_obj_t *b = boton(pan, x, y, 336, h, 24, activa ? GRIS_CLARO : BLANCO, al_album, (void *)(intptr_t)i);
    con_mantener(b, al_album, al_mantener_album, i);
    const lv_image_dsc_t *img = portada_carpeta(a->ruta, U(lado), 1);
    lv_obj_t *p;
    if (img) {
        p = lv_image_create(b);
        lv_image_set_src(p, img);
        lv_obj_set_size(p, U(lado), U(lado));
    } else {
        p = caja(b, 0, 0, lado, lado);
        lv_obj_set_style_radius(p, U(20), 0);
        lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(p, GRIS_CLARO, 0);
        lv_obj_center(icono(p, IC_CARPETA, 36, 36, GRIS_TEXTO));
    }
    lv_obj_align(p, LV_ALIGN_TOP_MID, 0, U(12));
    lv_obj_t *n = texto(b, f_pag, NEGRO, a->raiz ? "Songs not in a folder" : a->nombre);
    lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(n, U(336 - 24));
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(n, LV_ALIGN_TOP_MID, 0, U(12 + lado + 10));
    char c[32];
    cuantas(c, sizeof c, a->n);
    lv_obj_t *m = texto(b, f_mini_s, GRIS_TEXTO, c);
    lv_obj_align(m, LV_ALIGN_TOP_MID, 0, U(12 + lado + 46));
}

static void texto_vacio(lv_obj_t *padre, int y, const char *t) {
    lv_obj_t *l = texto(padre, f_dato, GRIS_TEXTO, t);
    lv_obj_set_width(l, U(960));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_pos(l, U(56), U(y + 28));
}

static void cuantas(char *b, size_t n, int k) {
    if (k == 1) snprintf(b, n, "%s", tr("1 song"));
    else snprintf(b, n, tr("%d songs"), k);
}

/* El reproductor pequeño (si hay algo cargado). Devuelve su y, o 1302 si no hay. */
static int mini(void) {
    m_tiempo = m_total = m_barra = m_play = NULL;
    if (!*st.path && !st.radio) return 1302;
    int y = 1302 - 20 - 112;
    lv_obj_t *c = boton(pan, 32, y, MINI_W, 112, 36, GRIS_CLARO, al_mini, NULL);
    /* el progreso: una barra que ocupa toda la franja, detrás de lo demás (es el primer hijo).
       Rango en pasos de 4 píxeles: cambia como mucho una vez por segundo */
    m_barra = lv_bar_create(c);
    lv_obj_remove_style_all(m_barra);
    lv_obj_set_pos(m_barra, 0, 0);
    lv_obj_set_size(m_barra, U(MINI_W), U(112));
    lv_obj_set_clickable(m_barra, false);
    lv_obj_set_style_radius(m_barra, U(36), LV_PART_MAIN);
    lv_obj_set_style_clip_corner(m_barra, true, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(m_barra, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(m_barra, lv_color_hex(0xbbbbbb), LV_PART_INDICATOR); /* 2 niveles de tinta bajo el fondo */
    lv_obj_set_style_radius(m_barra, 0, LV_PART_INDICATOR);
    lv_bar_set_range(m_barra, 0, U(MINI_W) / 4);
    lv_obj_set_hidden(m_barra, st.radio);
    char t[600];
    if (st.radio) snprintf(t, sizeof t, "%s", *st.station ? st.station : "Internet radio");
    else titulo_de(st.path, t, sizeof t);
    lv_obj_t *l = texto(c, f_mini_t, NEGRO, t);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(l, U(1008 - 32 - 88 * 2 - 16 * 3 - 24));
    lv_obj_set_pos(l, U(32), U(18));
    m_tiempo = texto(c, f_mini_s, GRIS_TEXTO, "");
    lv_obj_set_pos(m_tiempo, U(32), U(62));
    m_total = texto(c, f_mini_s, GRIS_TEXTO, "");
    lv_obj_set_width(m_total, U(200));
    lv_obj_set_style_text_align(m_total, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(m_total, U(MINI_TOTAL_X), U(62));
    lv_obj_t *p = boton(c, 1008 - 16 - 88 - 16 - 88, 12, 88, 88, -1, NEGRO, al_mini_play, NULL);
    lv_obj_set_style_bg_color(p, GRIS_TEXTO, LV_STATE_PRESSED);
    m_play = icono(p, sonando_ahora() ? IC_PAUSA_P : IC_PLAY_P, 28, 28, BLANCO);
    lv_obj_center(m_play);
    lv_obj_t *sg = boton(c, 1008 - 16 - 88, 12, 88, 88, -1, BLANCO, al_mini_sig, NULL);
    lv_obj_center(icono(sg, IC_SIG_P, 28, 28, NEGRO));
    return y;
}

static void mini_tiempo(void) {
    if (!m_tiempo) return;
    char a[32], c[16];
    if (st.radio) {
        poner_texto(m_tiempo, sonando_ahora() ? "LIVE" : "Radio · paused");
        poner_texto(m_total, "");
        return;
    }
    tiempo_txt(a, sizeof a, st.pos);
    poner_texto(m_tiempo, a);
    if (st.dur > 0) tiempo_txt(c, sizeof c, st.dur);
    else c[0] = 0;
    poner_texto(m_total, c);
    int w = U(MINI_W) / 4;
    int x = st.dur > 0 ? (int)(st.pos * w / st.dur) : 0;
    if (x > w) x = w;
    if (x < 0) x = 0;
    if (lv_bar_get_value(m_barra) != x) lv_bar_set_value(m_barra, x, LV_ANIM_OFF);
}

/* Editando: «+ Add songs», «Rename», «Delete playlist» */
static void fila_acciones(int y) {
    int x = U(32);
    lv_obj_t *p = pildora(pan, "+  Add songs", 1, al_anadir_canciones, NULL);
    lv_obj_set_pos(p, x, U(y + 4));
    lv_obj_update_layout(p);
    x += lv_obj_get_width(p) + U(16);
    p = pildora(pan, "Rename", 0, al_renombrar, NULL);
    lv_obj_set_pos(p, x, U(y + 4));
    lv_obj_update_layout(p);
    x += lv_obj_get_width(p) + U(16);
    p = pildora(pan, "Delete playlist", 0, al_eliminar, NULL);
    lv_obj_set_pos(p, x, U(y + 4));
}

/* Editando: una canción con ↑ ↓ ✕ a la derecha (la fila no se toca: solo sus botones) */
static void fila_editar(int y, const char *num, int k, int activa) {
    lv_obj_t *b = caja(pan, 32, y, 1008, FILA);
    lv_obj_set_style_radius(b, U(28), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, activa ? GRIS_CLARO : BLANCO, 0);
    lv_obj_t *n = texto(b, f_dato, GRIS_TEXTO, num);
    lv_obj_set_width(n, U(48));
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(n, LV_ALIGN_LEFT_MID, U(24), 0);
    static const char *sim[] = {"", "", ""};
    for (int j = 0; j < 3; j++) {
        lv_obj_t *r = boton(b, 1008 - 24 - 3 * 72 - 2 * 12 + j * (72 + 12), (FILA - 72) / 2, 72, 72, -1, GRIS_CLARO,
                            al_editar_cancion, (void *)(intptr_t)(k * 4 + j));
        if (activa) lv_obj_set_style_bg_color(r, BLANCO, 0);
        lv_obj_center(texto(r, letra_simbolos(), NEGRO, sim[j]));
    }
    lv_obj_t *t = texto(b, activa ? f_fila_s : f_fila, NEGRO, vista[k].titulo);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(t, U(1008 - 24 - 48 - 28 - 24 - 3 * 72 - 2 * 12 - 24), lv_font_get_line_height(activa ? f_fila_s : f_fila));
    lv_obj_align(t, LV_ALIGN_LEFT_MID, U(24 + 48 + 28), 0);
    if (!activa) {
        lv_obj_t *raya = caja(pan, 56, y + FILA - 2, 960, 2);
        lv_obj_set_style_bg_opa(raya, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(raya, GRIS_CLARO, 0);
    }
}

static void construir_elegir(void);
static void paginador(int y_pag);

static void construir(void) {
    lv_obj_clean(pan);
    h_play_ic = h_play_t = h_shuf = h_shuf_t = NULL;
    if (v == V_ELEGIR) { construir_elegir(); return; }
    int de_canciones = v == V_TODAS || v == V_ALBUM || v == V_LISTA;
    if (de_canciones) preparar_vista();

    /* encabezado: «‹ Albums» (en el detalle), el título y qué hay; a la derecha Play y Shuffle */
    int y = 96;
    char tit[600], sub[700], b[64];
    if (v == V_ALBUM || v == V_LISTA) {
        lv_obj_t *at = boton(pan, 32, 84, 10, 56, 20, BLANCO, al_atras, NULL);
        lv_obj_set_width(at, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_hor(at, U(16), 0);
        lv_obj_center(texto(at, f_atras, NEGRO, v == V_ALBUM ? "‹  Albums" : "‹  Playlists"));
        y = 144;
    }
    const char *nom = strrchr(carpeta(), '/');
    nom = nom ? nom + 1 : carpeta();
    if (v == V_ALBUMES) {
        snprintf(tit, sizeof tit, "%s", tr("Music"));
        snprintf(sub, sizeof sub, n_albumes == 1 ? tr("%s/ · %d album") : tr("%s/ · %d albums"), nom, n_albumes);
    } else if (v == V_LISTAS) {
        snprintf(tit, sizeof tit, "%s", tr("Music"));
        snprintf(sub, sizeof sub, n_listas == 1 ? tr("%d playlist") : tr("%d playlists"), n_listas);
    } else {
        cuantas(b, sizeof b, n_vista);
        if (v == V_ALBUM) {
            int raiz = !strcmp(sel_album, carpeta());
            const char *a = strrchr(sel_album, '/');
            snprintf(tit, sizeof tit, "%s", raiz ? tr("Songs not in a folder") : a ? a + 1 : sel_album);
            snprintf(sub, sizeof sub, "%s", b);
        } else if (v == V_LISTA) {
            snprintf(tit, sizeof tit, "%s", sel_lista);
            snprintf(sub, sizeof sub, "%s", b);
        } else {
            snprintf(tit, sizeof tit, "%s", tr("Music"));
            snprintf(sub, sizeof sub, "%s/ · %s", nom, b);
        }
    }
    int der = U(1024); /* borde derecho de las píldoras */
    if (v == V_LISTA) {   /* la lista: «Edit», o «Done» al editar */
        lv_obj_t *ed = editando ? pildora(pan, "Done", 1, al_listo, NULL) : pildora(pan, "Edit", 0, al_editar, NULL);
        lv_obj_update_layout(ed);
        der -= lv_obj_get_width(ed);
        lv_obj_set_pos(ed, der, U(y + 4));
        der -= U(16);
    }
    if (de_canciones && n_vista && !editando) {
        lv_obj_t *sh = pildora(pan, "Shuffle", 0, al_aleatorio, NULL);
        h_shuf = sh;
        h_shuf_t = lv_obj_get_child(sh, 0);
        lv_obj_update_layout(sh);
        der -= lv_obj_get_width(sh);
        lv_obj_set_pos(sh, der, U(y + 4));
        der -= U(16);
        lv_obj_t *pl = pildora_play(pan);
        lv_obj_update_layout(pl);
        der -= lv_obj_get_width(pl);
        lv_obj_set_pos(pl, der, U(y + 4));
        der -= U(16);
        h_pintado = -1;
        can_cabecera();
    }
    lv_obj_t *t = texto(pan, f_can_titulo, NEGRO, tit);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(t, der - U(48));
    lv_obj_set_pos(t, U(48), U(y - 8));
    lv_obj_t *s = texto(pan, f_can_sub, GRIS_TEXTO, sub);
    lv_label_set_long_mode(s, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(s, der - U(48));
    lv_obj_set_pos(s, U(48), U(y + 66));
    y += 66 + 36;

    /* los tres chips de las vistas de arriba */
    if (v == V_TODAS || v == V_ALBUMES || v == V_LISTAS) {
        static const char *nombres[] = {"All songs", "Albums", "Playlists"};
        int x = U(48);
        for (int i = 0; i < 3; i++) {
            lv_obj_t *c = pildora(pan, nombres[i], (int)v == i, al_segmento, (void *)(intptr_t)i);
            lv_obj_set_pos(c, x, U(y + 24));
            lv_obj_update_layout(c);
            x += lv_obj_get_width(c) + U(16);
        }
        y += 24 + 88;
    }
    y += 28;

    /* abajo: el reproductor pequeño y las páginas */
    int y_mini = mini();
    int y_pag = y_mini - 12 - 88;
    por_pagina = (y_pag - 12 - y) / FILA;
    if (por_pagina < 1) por_pagina = 1;
    /* álbumes en cuadrícula (con las portadas): 3 columnas y las filas que quepan */
    int rejilla = v == V_ALBUMES && portadas_activas() && n_albumes;
    int lado = 0, celda_h = 0, y0 = y;
    if (rejilla) {
        int libre = y_pag - 12 - y, filas = libre / (240 + 120);
        if (filas < 1) filas = 1;
        celda_h = libre / filas;
        lado = celda_h - 120 < 304 ? celda_h - 120 : 304;
        por_pagina = 3 * filas;
    }

    /* lo que va en la lista */
    int extra = v == V_LISTA && editando;   /* la fila de Add songs / Rename / Delete */
    int total = v == V_ALBUMES ? n_albumes : v == V_LISTAS ? n_listas + 1 : n_vista + extra;
    paginas = total ? (total + por_pagina - 1) / por_pagina : 1;
    if (!pagina_puesta && de_canciones && *st.path) {
        /* la primera vez, la página de la canción que suena */
        for (int i = 0; i < n_vista; i++)
            if (!strcmp(vista[i].ruta, st.path)) { pagina = i / por_pagina; break; }
    }
    pagina_puesta = 1;
    if (pagina >= paginas) pagina = paginas - 1;
    if (pagina < 0) pagina = 0;

    int ini = pagina * por_pagina, fin = ini + por_pagina;
    if (fin > total) fin = total;
    char dato[64], num[16];
    for (int i = ini; i < fin; i++, y += FILA) {
        if (rejilla) {
            int k = i - ini;
            celda(32 + (k % 3) * 336, y0 + (k / 3) * celda_h, celda_h, lado, i);
            continue;
        }
        if (v == V_ALBUMES) {
            Album *a = &albumes[i];
            cuantas(dato, sizeof dato, a->n);
            con_mantener(fila(pan, y, NULL, IC_CARPETA, 1, a->raiz ? "Songs not in a folder" : a->nombre, dato,
                              suena_fuente("folder", a->ruta), al_album, i), al_album, al_mantener_album, i);
        } else if (v == V_LISTAS) {
            if (i == 0) {
                lv_obj_t *nb = boton(pan, 32, y + 8, 1008, 80, 40, GRIS_CLARO, al_nueva, NULL);
                lv_obj_center(texto(nb, f_chip, NEGRO, "+  New playlist…"));
                continue;
            }
            Lista *l = &listas[i - 1];
            cuantas(dato, sizeof dato, l->n);
            con_mantener(fila(pan, y, NULL, IC_LISTA, 1, l->nombre, dato, suena_fuente("list", l->archivo), al_lista, i - 1),
                         al_lista, al_mantener_lista, i - 1);
        } else if (extra && i == 0) {
            fila_acciones(y);
        } else {
            int k = i - extra;
            snprintf(num, sizeof num, "%d", k + 1);
            int activa = *st.path && !strcmp(vista[k].ruta, st.path) &&
                         (!strcmp(st.state, "playing") || !strcmp(st.state, "paused"));
            if (editando) fila_editar(y, num, k, activa);
            else con_mantener(fila(pan, y, num, IC_NOTITA, 0, vista[k].titulo, NULL, activa, al_cancion, k),
                              al_cancion, al_mantener_cancion, k);
        }
    }
    if (!total || (v == V_LISTAS && !n_listas) || (extra && !n_vista)) {
        char m[1200];
        if (v == V_LISTAS) texto_vacio(pan, y, "No playlists yet: create one to choose your songs.");
        else if (v == V_LISTA) texto_vacio(pan, y, editando ? "Tap “Add songs” to choose them."
                                                            : "This playlist is empty: tap Edit to add songs.");
        else {
            snprintf(m, sizeof m, tr("No MP3 files in %s. Copy them over USB or with Songs over Wi-Fi in More."),
                     v == V_ALBUM ? sel_album : carpeta());
            texto_vacio(pan, y, m);
        }
    }

    paginador(y_pag);

    snprintf(ruta_pintada, sizeof ruta_pintada, "%s", st.path);
    estado_pintado = sonando_ahora();
    mini_tiempo();
}

/* páginas: «‹ Previous», «Page 1 of 5», «Next ›» */
static void paginador(int y_pag) {
    char b[64];
    if (pagina > 0) {
        lv_obj_t *pa = boton(pan, 32, y_pag, 260, 88, 28, BLANCO, al_pagina, (void *)(intptr_t)-1);
        lv_obj_t *l = texto(pa, f_pag, NEGRO, "‹  Previous");
        lv_obj_center(l);
    }
    lv_obj_t *pp = caja(pan, 0, y_pag + 14, 10, 60);
    lv_obj_set_width(pp, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(pp, U(24), 0);
    lv_obj_set_style_radius(pp, U(28), 0);
    lv_obj_set_style_bg_opa(pp, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(pp, GRIS_CLARO, 0);
    snprintf(b, sizeof b, tr("Page %d of %d"), pagina + 1, paginas);
    lv_obj_center(texto(pp, f_pag, NEGRO, b));
    lv_obj_align(pp, LV_ALIGN_TOP_MID, 0, U(y_pag + 14));
    if (pagina < paginas - 1) {
        lv_obj_t *ns = boton(pan, 1040 - 260, y_pag, 260, 88, 28, BLANCO, al_pagina, (void *)(intptr_t)1);
        lv_obj_t *l = texto(ns, f_pag, NEGRO, "Next  ›");
        lv_obj_center(l);
    }

}

/* ------------------------------------------------------------------ */
/* Elegir canciones para la lista (como SongPicker de la app)          */
/* ------------------------------------------------------------------ */

/* Toda la música, por páginas, con «+ Add» o «✓ Added»: tocar la cambia en el acto (se guarda).
   Solo se repinta la píldora de esa fila y el número de arriba. */
#define FILA_EL 112
#define EL_Y 282
static char *el_en;            /* el_en[i]: todas[i] está en la lista */
static int el_n, el_ini;
static lv_obj_t *el_pild[16], *el_sub;

static void el_numero(void) {
    char b[200];
    snprintf(b, sizeof b, tr("%d in the playlist · tap a song to add or remove it"), el_n);
    poner_texto(el_sub, b);
}

/* La píldora, de «+ Add» a «✓ Added» o al revés, sin rehacerla */
static void el_pintar_pild(lv_obj_t *p, int dentro) {
    lv_color_t c = dentro ? GRIS_TEXTO : BLANCO;
    lv_obj_set_style_bg_color(p, dentro ? GRIS_CLARO : NEGRO, 0);
    lv_obj_set_style_bg_color(p, dentro ? GRIS_PISTA : GRIS_TEXTO, LV_STATE_PRESSED);
    lv_obj_t *s = lv_obj_get_child(p, 0), *t = lv_obj_get_child(p, 1);
    lv_label_set_text(s, dentro ? "" : "");
    lv_obj_set_style_text_color(s, c, 0);
    poner_texto(t, dentro ? "Added" : "Add");
    lv_obj_set_style_text_color(t, c, 0);
}

static void al_elegir(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    const Lista *l = lista_abierta();
    if (!l || i < 0 || i >= n_todas) return;
    int ok;
    if (el_en[i]) ok = quitar_de(l->archivo, todas[i].ruta);
    else { char *r[] = {todas[i].ruta}; ok = anadir_a(l->archivo, r, 1) >= 0; }
    if (!ok) { avisar("Could not save the playlist."); return; }
    el_en[i] = !el_en[i];
    el_n += el_en[i] ? 1 : -1;
    int k = i - el_ini;
    if (k >= 0 && k < 16 && el_pild[k]) el_pintar_pild(el_pild[k], el_en[i]);
    el_numero();
}

static void construir_elegir(void) {
    m_tiempo = m_total = m_barra = m_play = NULL;   /* aquí no hay reproductor pequeño */
    const Lista *l = lista_abierta();
    char **r = NULL;
    int nr = l ? rutas_de(l->archivo, &r) : 0;
    free(el_en);
    el_en = calloc((size_t)(n_todas ? n_todas : 1), 1);
    el_n = 0;
    for (int i = 0; i < n_todas; i++) if (hay_ruta(r, nr, todas[i].ruta) >= 0) { el_en[i] = 1; el_n++; }
    liberar_rutas(r, nr);

    char b[600];
    lv_obj_t *at = boton(pan, 32, 84, 10, 56, 20, BLANCO, al_atras, NULL);
    lv_obj_set_width(at, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(at, U(1008), 0);
    lv_obj_set_style_pad_hor(at, U(16), 0);
    snprintf(b, sizeof b, "‹  %s", sel_lista);
    lv_obj_t *al = texto(at, f_atras, NEGRO, b);
    lv_label_set_long_mode(al, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_max_width(al, U(960), 0);
    lv_obj_center(al);
    lv_obj_t *t = texto(pan, f_can_titulo, NEGRO, "Add songs");
    lv_obj_set_pos(t, U(48), U(136));
    el_sub = texto(pan, f_can_sub, GRIS_TEXTO, "");
    lv_label_set_long_mode(el_sub, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(el_sub, U(976), lv_font_get_line_height(f_can_sub));
    lv_obj_set_pos(el_sub, U(48), U(210));
    el_numero();

    int y_pag = 1202;
    por_pagina = (y_pag - 12 - EL_Y) / FILA_EL;
    if (por_pagina > 16) por_pagina = 16;
    paginas = n_todas ? (n_todas + por_pagina - 1) / por_pagina : 1;
    if (pagina >= paginas) pagina = paginas - 1;
    if (pagina < 0) pagina = 0;
    el_ini = pagina * por_pagina;
    memset(el_pild, 0, sizeof el_pild);
    size_t kr = strlen(carpeta());
    const char *nom = strrchr(carpeta(), '/');
    nom = nom ? nom + 1 : carpeta();
    int y = EL_Y;
    for (int i = el_ini; i < n_todas && i < el_ini + por_pagina; i++, y += FILA_EL) {
        lv_obj_t *f = boton(pan, 32, y, 1008, FILA_EL, 28, BLANCO, al_elegir, (void *)(intptr_t)i);
        pildora_accion(f, PILD_ANADIR, al_elegir, (void *)(intptr_t)i);
        el_pild[i - el_ini] = lv_obj_get_child(f, 0);
        el_pintar_pild(el_pild[i - el_ini], el_en[i]);
        int32_t w = U(1008 - 24 - 24 - 24 - 230);   /* sitio para la píldora más ancha («✓ Added») */
        lv_obj_t *n = texto(f, f_fila, NEGRO, todas[i].titulo);
        lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(n, w, lv_font_get_line_height(f_fila));
        lv_obj_set_pos(n, U(24), U(14));
        /* la carpeta: «music/» si está suelta, o su ruta dentro de la carpeta de música */
        const char *barra = strrchr(todas[i].ruta, '/');
        int ld = barra ? (int)(barra - todas[i].ruta) : 0;
        if ((size_t)ld <= kr) snprintf(b, sizeof b, "%s/", nom);
        else snprintf(b, sizeof b, "%.*s/", ld - (int)kr - 1, todas[i].ruta + kr + 1);
        lv_obj_t *d = texto(f, f_mini_s, GRIS_TEXTO, b);
        lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(d, w, lv_font_get_line_height(f_mini_s));
        lv_obj_set_pos(d, U(24), U(66));
        lv_obj_t *raya = caja(pan, 56, y + FILA_EL - 2, 960, 2);
        lv_obj_set_style_bg_opa(raya, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(raya, GRIS_CLARO, 0);
    }
    if (!n_todas) {
        snprintf(b, sizeof b, tr("No MP3 files in %s. Copy them over USB or with Songs over Wi-Fi in More."), carpeta());
        texto_vacio(pan, EL_Y, b);
    }
    paginador(y_pag);
    snprintf(ruta_pintada, sizeof ruta_pintada, "%s", st.path);
    estado_pintado = sonando_ahora();
}

/* ------------------------------------------------------------------ */
/* Lo de fuera                                                         */
/* ------------------------------------------------------------------ */

lv_obj_t *can_crear(lv_obj_t *padre) {
    srand((unsigned)time(NULL));
    pan = caja(padre, 0, 0, 1072, 1302);
    lv_obj_set_clickable(pan, true); /* para deslizar de lado (pasar página) */
    lv_obj_set_gesture_bubble(pan, false); /* el deslizamiento se queda aquí (no sube a la pantalla) */
    lv_obj_add_event_cb(pan, al_gesto, LV_EVENT_GESTURE, NULL);
    lv_obj_set_hidden(pan, true);
    return pan;
}

void can_ver_listas(void) {
    v = V_LISTAS;
    pagina = 0;
}

void can_mostrar(void) {
    leer_biblioteca();
    pagina_puesta = 0;
    if ((v == V_LISTA || v == V_ELEGIR) && !lista_abierta()) { v = V_LISTAS; editando = 0; }
    construir();
}

void can_tick(void) {
    /* otra canción, o empezó/paró: se rehace (cambia la fila marcada y el reproductor pequeño) */
    if (strcmp(ruta_pintada, st.path)) { construir(); return; }
    int son = sonando_ahora();
    if (son != estado_pintado && m_play) {
        estado_pintado = son;
        icono_cambiar(m_play, son ? IC_PAUSA_P : IC_PLAY_P);
    }
    can_cabecera();
    mini_tiempo();
}
