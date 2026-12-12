/* KAP nativo: el idioma, como en la app de KOReader (kap_idioma.lua).

   Los textos se escriben en inglés en el código; tr() da el de español si el idioma es «es»
   (kap_es.h: inglés → español). El ajuste es el mismo archivo de la app, /mnt/us/kap/lang
   («auto», «en» o «es»); con «auto» (o sin archivo) manda el idioma del Kindle
   (/var/local/system/locale, LANG=es…).

   texto(), poner_texto() y avisar() ya pasan su texto por tr(); los formatos de snprintf se
   escriben tr("Page %d of %d"). Cambiar el idioma vuelve a abrir la app (reiniciar_app). */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "kap_comun.h"
#include "kap_es.h"

static int es = -1;   /* -1: sin leer */

static const char *archivo(void) {
    return access("/mnt/us/kap", F_OK) == 0 ? "/mnt/us/kap/lang" : "lang";
}

/* El idioma del Kindle: 1 si está en español */
static int kindle_es(void) {
    FILE *f = fopen("/var/local/system/locale", "r");
    if (!f) return 0;
    char l[128];
    int si = 0;
    while (fgets(l, sizeof l, f))
        if (!strncmp(l, "LANG=", 5)) si = (l[5] == 'e' || l[5] == 'E') && (l[6] == 's' || l[6] == 'S');
    fclose(f);
    return si;
}

const char *idioma_ajuste(void) {
    static char v[8];
    FILE *f = fopen(archivo(), "r");
    v[0] = 0;
    if (f) {
        if (fscanf(f, "%7s", v) != 1) v[0] = 0;
        fclose(f);
    }
    if (!strcmp(v, "en") || !strcmp(v, "es")) return v;
    return "auto";
}

static void cargar(void) {
    const char *a = idioma_ajuste();
    es = !strcmp(a, "es") || (!strcmp(a, "auto") && kindle_es());
}

int idioma_es(void) {
    if (es < 0) cargar();
    return es;
}

void idioma_poner(const char *v) {
    FILE *f = fopen(archivo(), "w");
    if (f) {
        fprintf(f, "%s\n", v);
        fclose(f);
    }
    cargar();
}

const char *tr(const char *s) {
    if (!s || !idioma_es()) return s;
    for (size_t i = 0; i < sizeof ES / sizeof *ES; i++)
        if (!strcmp(ES[i][0], s)) return ES[i][1];
    return s;
}

/* Vuelve a abrir la app (el mismo proceso, desde cero) para que todo salga en el idioma nuevo.
   La música sigue: la lleva kapd. */
void reiniciar_app(void) {
    char r[512];
    ssize_t n = readlink("/proc/self/exe", r, sizeof r - 1);
    if (n <= 0) return;
    r[n] = 0;
    /* tras actualizar, el programa viejo quedó borrado: se abre el nuevo, en la misma ruta */
    char *b = strstr(r, " (deleted)");
    if (b && !b[10]) *b = 0;
    for (int fd = 3; fd < 1024; fd++) {
        int fl = fcntl(fd, F_GETFD);
        if (fl >= 0) fcntl(fd, F_SETFD, fl | FD_CLOEXEC);
    }
    execl(r, r, (char *)NULL);
}
