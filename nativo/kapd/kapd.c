/*
 * kapd — el servicio de audio de KAP (Kindle Audio Player), nativo, en segundo plano.
 *
 * Lleva la música aunque la interfaz esté cerrada: la cola de canciones de la carpeta, el orden
 * (aleatorio o no), repetir (todas, una, no), el temporizador, el volumen, la última canción y su
 * posición, y la radio por internet. El sonido lo hacen los programas de KAP que ya funcionan:
 *
 *     bin/kap-play.sh   kap-mp3dec | gst-launch … mixersink        (un MP3 desde un milisegundo)
 *     bin/kap-radio.sh  curl | kap-aacdec | gst-launch … mixersink (una emisora; reconecta sola)
 *
 * Control: un socket Unix (/var/tmp/kapd.sock; la carpeta cambia con KAPD_TMP). Cada conexión manda una orden de una línea y
 * recibe la respuesta hasta que se cierra. «status» devuelve líneas «clave valor». Órdenes:
 *
 *   status | toggle | pause | next | prev | stop | refresh | quit
 *   play <seg> <ruta> | seek <seg> | move <±seg> | vol <0-100> | repeat all|one|off
 *   shuffle 0|1 | folder <ruta> | station <n> | sleep <min> | last <seg> <ruta>
 *   stations (vuelve a leer emisoras.txt; la emisora puesta sigue, o se detiene si ya no está)
 *   source all | source folder <carpeta> | source list <archivo.m3u>   (de dónde sale la cola)
 *
 * Con la pantalla apagada sigue sonando (aplaza la suspensión de powerd mientras suena), y
 * obedece los botones de los auriculares o el parlante Bluetooth (eventos BTavrcpCommand de btfd).
 *
 * Uso:  kapd -d [carpeta_kap]   arranca en segundo plano (si ya corre, no hace nada)
 *       kapd -f [carpeta_kap]   en primer plano (pruebas)
 *       kapd -c orden…          manda una orden y escribe la respuesta
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* archivos de trabajo en KAPD_TMP (por defecto /var/tmp; las pruebas usan otra carpeta) */
static char SOCK_PATH[300], VOL_FILE[300], PID_FILE[300], RADIO_FILE[300];
static int sin_lipc; /* KAPD_SIN_LIPC=1: no avisar a powerd ni a btfd (pruebas) */
#define MAXN 4000
#define MAXE 64
#define NEXT_N 8
#define RETRASO_INICIO 300 /* ms hasta que el sonido sale por el parlante */

static char DIRAPP[512], BIN[600], ESTADO_F[600], EMISORAS_F[600], LOG_F[600];

typedef struct { char *ruta, *nombre; } Cancion;
static Cancion canc[MAXN];
static int ncanc;
static int orden[MAXN], norden, paso; /* índices de canc en orden de reproducción */
static int actual = -1;               /* índice en canc de la canción actual, o -1 */

typedef struct { char *nombre, *info, *url; } Emisora;
static Emisora emis[MAXE];
static int nemis;
static int emisora = -1; /* la emisora puesta (índice en emis), o -1 con la música local */

/* ajustes (se guardan en ESTADO_F) */
static int vol = 70, repetir = 0 /* 0 todas, 1 una, 2 no */, aleatorio = 0;
static char carpeta[512] = "/mnt/us/music"; /* la carpeta de música (la raíz) */
/* De dónde sale la cola: toda la música (la raíz y sus subcarpetas), una carpeta (un álbum: solo
 * los MP3 de esa carpeta) o una lista de reproducción (un .m3u: rutas, en su orden). */
enum { F_TODA, F_CARPETA, F_LISTA };
static const char *FUENTES[] = { "all", "folder", "list" };
static int fuente = F_TODA;
static char fuente_arg[1024]; /* la carpeta o el .m3u */
#define PROFUNDIDAD 8
static char ult_ruta[1024], ult_emisora[512];
static long ult_pos;
static int nuevo = 1; /* no había estado guardado (la interfaz puede pasar sus ajustes viejos) */

/* el motor */
enum { DETENIDO, SONANDO, PAUSADO };
static int estado = DETENIDO, radio = 0;
static pid_t hijo = 0;
static long pos_base, t_inicio = -1; /* ms */
static int hz, canales;
static long dur_ms;
static char estado_txt[16] = "stopped"; /* stopped playing paused connecting error */
static char error_txt[200];
static time_t dormir_hasta;
static unsigned long cambios = 1; /* sube con cada cambio de canción, estado o ajustes */
static time_t ult_guardado;
static int salir;

/* eventos de powerd (lipc-wait-event, por una tubería) */
static int escucha_fd = -1;
static pid_t escucha_pid;
static long escucha_reintento; /* ms: cuándo volver a lanzarlo si se cerró */
static char ebuf[512];
static size_t elen;

/* El Bluetooth (btfd BTstate: 0 apagado, 1 encendido sin aparato, 2 conectado). El PW4 no tiene
 * parlante: sin un aparato Bluetooth conectado no se lanza nada y se avisa (bt 0 en el estado). */
static int bt = 2;      /* el último BTstate conocido */
static int aviso_bt;    /* error_txt es el aviso de conectar el Bluetooth */
/* los avisos van en inglés: la app y kap-menu los traducen si KAP está en español */
#define AVISO_BT "Connect Bluetooth headphones to play music."

/* el decodificador, para saber si el sonido avanza (sin salida Bluetooth se queda bloqueado) */
static pid_t dec_pid;
static long dec_ticks = -1, ult_avance, pos_avance; /* ms */
#define ATASCO_MS 12000

static const char *REPETIR[] = { "all", "one", "off" };

/* ------------------------------------------------------------ utilidades */

static long ahora_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static long desfase; /* segundos respecto de UTC: musl estático no lee la zona del Kindle */

static void registro(const char *fmt, ...) {
    FILE *f = fopen(LOG_F, "a");
    if (!f) return;
    time_t t = time(NULL) + desfase;
    struct tm tm;
    gmtime_r(&t, &tm);
    fprintf(f, "%02d:%02d:%02d ", tm.tm_hour, tm.tm_min, tm.tm_sec);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void copiar(char *dst, size_t n, const char *src) {
    snprintf(dst, n, "%s", src ? src : "");
}

/* 'texto' para el shell */
static void citar(char *dst, size_t n, const char *s) {
    size_t j = 0;
    if (n < 3) return;
    dst[j++] = '\'';
    for (; *s && j + 5 < n; s++) {
        if (*s == '\'') { memcpy(dst + j, "'\\''", 4); j += 4; }
        else dst[j++] = *s;
    }
    dst[j++] = '\'';
    dst[j] = 0;
}

static void minusculas(char *dst, size_t n, const char *s) {
    size_t i;
    for (i = 0; s[i] && i + 1 < n; i++) dst[i] = (char)tolower((unsigned char)s[i]);
    dst[i] = 0;
}

static int termina_mp3(const char *n) {
    size_t l = strlen(n);
    return l > 4 && strcasecmp(n + l - 4, ".mp3") == 0;
}

/* ------------------------------------------------------------ ajustes guardados */

static void guardar_estado(void) {
    char tmp[620];
    snprintf(tmp, sizeof tmp, "%s.tmp", ESTADO_F);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "vol=%d\nrepeat=%s\nshuffle=%d\nfolder=%s\nlast_path=%s\nlast_pos=%ld\nlast_station=%s\n"
               "source=%s\nsource_arg=%s\n",
            vol, REPETIR[repetir], aleatorio, carpeta, ult_ruta, ult_pos, ult_emisora,
            FUENTES[fuente], fuente_arg);
    fclose(f);
    rename(tmp, ESTADO_F);
    ult_guardado = time(NULL);
}

static void cargar_estado(void) {
    FILE *f = fopen(ESTADO_F, "r");
    if (!f) return;
    nuevo = 0;
    char l[1200];
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        char *v = strchr(l, '=');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(l, "vol")) vol = atoi(v);
        else if (!strcmp(l, "repeat")) { for (int i = 0; i < 3; i++) if (!strcmp(v, REPETIR[i])) repetir = i; }
        else if (!strcmp(l, "shuffle")) aleatorio = atoi(v) ? 1 : 0;
        else if (!strcmp(l, "folder") && *v) copiar(carpeta, sizeof carpeta, v);
        else if (!strcmp(l, "last_path")) copiar(ult_ruta, sizeof ult_ruta, v);
        else if (!strcmp(l, "last_pos")) ult_pos = atol(v);
        else if (!strcmp(l, "last_station")) copiar(ult_emisora, sizeof ult_emisora, v);
        else if (!strcmp(l, "source")) { for (int i = 0; i < 3; i++) if (!strcmp(v, FUENTES[i])) fuente = i; }
        else if (!strcmp(l, "source_arg")) copiar(fuente_arg, sizeof fuente_arg, v);
    }
    if (fuente != F_TODA && !*fuente_arg) fuente = F_TODA;
    fclose(f);
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
}

/* emisoras.txt: «nombre|info|url» por línea; # comenta */
static void cargar_emisoras(void) {
    for (int i = 0; i < nemis; i++) { free(emis[i].nombre); free(emis[i].info); free(emis[i].url); }
    nemis = 0;
    FILE *f = fopen(EMISORAS_F, "r");
    if (!f) return;
    char l[1200];
    while (nemis < MAXE && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (!*l || *l == '#') continue;
        char *a = strchr(l, '|');
        if (!a) continue;
        char *b = strchr(a + 1, '|');
        if (!b) continue;
        *a = *b = 0;
        emis[nemis].nombre = strdup(l);
        emis[nemis].info = strdup(a + 1);
        emis[nemis].url = strdup(b + 1);
        nemis++;
    }
    fclose(f);
}

/* ------------------------------------------------------------ canciones */

/* Por la ruta completa, sin mayúsculas (ASCII): las canciones de un álbum quedan juntas. La
 * interfaz (kap_musica.lua) ordena igual. */
static int comparar(const void *a, const void *b) {
    char x[1100], y[1100];
    minusculas(x, sizeof x, ((const Cancion *)a)->ruta);
    minusculas(y, sizeof y, ((const Cancion *)b)->ruta);
    return strcmp(x, y);
}

static void agregar(const char *ruta) {
    if (ncanc >= MAXN) return;
    const char *n = strrchr(ruta, '/');
    canc[ncanc].ruta = strdup(ruta);
    canc[ncanc].nombre = strdup(n ? n + 1 : ruta);
    ncanc++;
}

/* Los MP3 de una carpeta; con profundidad > 0, también los de sus subcarpetas. */
static void leer_carpeta(const char *dir, int profundidad) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while (ncanc < MAXN && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char r[1100];
        snprintf(r, sizeof r, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(r, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (profundidad > 0) leer_carpeta(r, profundidad - 1); }
        else if (S_ISREG(st.st_mode) && termina_mp3(e->d_name)) agregar(r);
    }
    closedir(d);
}

/* Una lista .m3u: una ruta por línea (relativa a la carpeta de música o absoluta); # comenta.
 * Las que ya no existen se saltan. */
static void leer_lista(const char *archivo) {
    FILE *f = fopen(archivo, "r");
    if (!f) return;
    char l[1100];
    int primera = 1;
    while (ncanc < MAXN && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        char *s = l;
        if (primera && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s += 3;
        primera = 0;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s || *s == '#') continue;
        char r[1100];
        if (*s == '/') copiar(r, sizeof r, s);
        else snprintf(r, sizeof r, "%s/%s", carpeta, s);
        struct stat st;
        if (stat(r, &st) || !S_ISREG(st.st_mode)) continue;
        agregar(r);
    }
    fclose(f);
}

static void hacer_orden(int empezar);

/* Vuelve a leer la fuente; la canción actual conserva su lugar aunque se haya movido. */
static void escanear(void) {
    char ruta_actual[1024] = "";
    if (actual >= 0) copiar(ruta_actual, sizeof ruta_actual, canc[actual].ruta);
    for (int i = 0; i < ncanc; i++) { free(canc[i].ruta); free(canc[i].nombre); }
    ncanc = 0;
    if (fuente == F_LISTA) leer_lista(fuente_arg);
    else if (fuente == F_CARPETA) leer_carpeta(fuente_arg, 0);
    else leer_carpeta(carpeta, PROFUNDIDAD);
    if (fuente != F_LISTA) qsort(canc, ncanc, sizeof(Cancion), comparar);
    int antes = actual;
    actual = -1;
    for (int i = 0; i < ncanc; i++) if (!strcmp(canc[i].ruta, ruta_actual)) actual = i;
    norden = 0;
    if (actual >= 0) hacer_orden(actual); /* (en aleatorio, otro orden que empieza por la actual) */
    if (antes != actual) cambios++;
}

static int buscar(const char *ruta) {
    for (int i = 0; i < ncanc; i++) if (!strcmp(canc[i].ruta, ruta)) return i;
    return -1;
}

static void hacer_orden(int empezar) {
    norden = ncanc;
    for (int i = 0; i < ncanc; i++) orden[i] = i;
    if (aleatorio) {
        for (int i = ncanc - 1; i > 0; i--) {
            int j = rand() % (i + 1), t = orden[i];
            orden[i] = orden[j];
            orden[j] = t;
        }
        for (int i = 0; i < norden; i++)
            if (orden[i] == empezar) { orden[i] = orden[0]; orden[0] = empezar; break; }
        paso = 0;
    } else {
        paso = empezar >= 0 ? empezar : 0;
    }
}

/* ------------------------------------------------------------ el motor */

static void escribir_volumen(void) {
    FILE *f = fopen(VOL_FILE, "w");
    if (f) { fprintf(f, "%d\n", vol); fclose(f); }
}

/* Mientras suena, btfd no corta el Bluetooth: cree que suena el reproductor de Amazon (playermgr).
 * No se usa preventScreenSaver: con él powerd no hace caso del botón de encendido, y la pantalla
 * debe poder apagarse con la música sonando (de la suspensión se ocupa evento_powerd). */
static void despierto(int si) {
    if (sin_lipc) return;
    char o[300];
    snprintf(o, sizeof o,
             "dbus-send --system --type=signal /default com.lab126.playermgr.playermgrPlayback%s >/dev/null 2>&1",
             si ? "Started" : "Stopped");
    if (system(o)) {}
}

/* frecuencia, canales y duración del MP3 (kap-mp3dec -i) */
static int leer_info(const char *ruta) {
    char q[2200], o[2600];
    citar(q, sizeof q, ruta);
    snprintf(o, sizeof o, "'%s/kap-mp3dec' -i %s 2>/dev/null", BIN, q);
    FILE *p = popen(o, "r");
    if (!p) return 0;
    long h = 0, c = 0, ms = 0;
    int n = fscanf(p, "%ld %ld %ld", &h, &c, &ms);
    pclose(p);
    if (n != 3 || h <= 0 || c <= 0) return 0;
    hz = (int)h;
    canales = (int)c;
    dur_ms = ms;
    return 1;
}

static long posicion(void) {
    if (estado == SONANDO && t_inicio >= 0) {
        long p = pos_base + (ahora_ms() > t_inicio ? ahora_ms() - t_inicio : 0);
        if (!radio && p > dur_ms) p = dur_ms;
        return p;
    }
    return pos_base;
}

/* Detiene la cadena que suene: primero el script (si no, la radio volvería a conectar) y luego
 * gst-launch con SIGINT, que cierra limpio su flujo en el mezclador. */
static void cortar(void) {
    if (hijo > 0) {
        kill(hijo, SIGTERM);
        FILE *f = fopen(PID_FILE, "r");
        if (f) {
            long g = 0;
            if (fscanf(f, "%ld", &g) == 1 && g > 1) kill((pid_t)g, SIGINT);
            fclose(f);
        }
        usleep(300000);
        unlink(PID_FILE);
        hijo = 0; /* se recoge en el bucle (waitpid) */
    }
    t_inicio = -1;
}

static pid_t lanzar_script(const char *script, char *const args[]) {
    pid_t p = fork();
    if (p == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        signal(SIGPIPE, SIG_DFL);
        signal(SIGCHLD, SIG_DFL);
        char *v[12];
        int n = 0;
        v[n++] = "sh";
        v[n++] = (char *)script;
        for (int i = 0; args[i] && n < 11; i++) v[n++] = args[i];
        v[n] = NULL;
        execv("/bin/sh", v);
        _exit(127);
    }
    return p < 0 ? 0 : p;
}

/* ¿Hay un aparato Bluetooth conectado? Se pregunta a btfd cada vez que algo va a sonar (los
 * eventos pueden perderse); si btfd no contesta, vale lo último conocido. En las pruebas
 * (KAPD_SIN_LIPC) manda KAPD_BT al empezar y luego los eventos BTstateChanged falsos. */
static int bt_conectado(void) {
    if (!sin_lipc) {
        FILE *f = popen("lipc-get-prop com.lab126.btfd BTstate 2>/dev/null", "r");
        if (f) {
            int v;
            if (fscanf(f, "%d", &v) == 1) bt = v;
            pclose(f);
        }
    }
    return bt >= 2;
}

/* Sin Bluetooth: queda en pausa (donde iba) con el aviso, sin lanzar nada. */
static void quedar_sin_bt(void) {
    if (estado == SONANDO) despierto(0);
    estado = PAUSADO;
    t_inicio = -1;
    copiar(estado_txt, sizeof estado_txt, "paused");
    copiar(error_txt, sizeof error_txt, AVISO_BT);
    aviso_bt = 1;
    cambios++;
}

/* 1 si suena, 0 si no se pudo lanzar, -1 si no hay Bluetooth (queda en pausa con el aviso). */
static int lanzar(void) {
    char script[700], pos[32], shz[16], sch[8];
    if (!bt_conectado()) {
        quedar_sin_bt();
        registro("sin Bluetooth conectado (BTstate %d): no suena", bt);
        return -1;
    }
    if (aviso_bt) { error_txt[0] = 0; aviso_bt = 0; }
    if (radio) {
        snprintf(script, sizeof script, "%s/kap-radio.sh", BIN);
        unlink(RADIO_FILE);
        char *a[] = { emis[emisora].url, VOL_FILE, PID_FILE, RADIO_FILE, NULL };
        hijo = lanzar_script(script, a);
        t_inicio = ahora_ms();
    } else {
        snprintf(script, sizeof script, "%s/kap-play.sh", BIN);
        snprintf(pos, sizeof pos, "%ld", pos_base);
        snprintf(shz, sizeof shz, "%d", hz);
        snprintf(sch, sizeof sch, "%d", canales);
        char *a[] = { canc[actual].ruta, pos, shz, sch, VOL_FILE, PID_FILE, NULL };
        hijo = lanzar_script(script, a);
        t_inicio = ahora_ms() + RETRASO_INICIO;
    }
    dec_pid = 0;
    dec_ticks = -1;
    ult_avance = t_inicio;
    pos_avance = pos_base;
    estado = SONANDO;
    despierto(1);
    return hijo > 0;
}

static void recordar_posicion(int guardar) {
    if (actual < 0 || radio) return;
    copiar(ult_ruta, sizeof ult_ruta, canc[actual].ruta);
    ult_pos = posicion() / 1000;
    if (guardar) guardar_estado();
}

/* ------------------------------------------------------------ la música */

/* Devuelve 0 si el archivo no se pudo leer (no es MP3): queda detenida con el error. */
static int reproducir(int i, long desde_s) {
    if (i < 0 || i >= ncanc) return 0;
    cortar();
    radio = 0;
    emisora = -1;
    if (norden != ncanc) hacer_orden(i);
    else {
        int p = -1;
        for (int k = 0; k < norden; k++) if (orden[k] == i) p = k;
        if (p < 0) hacer_orden(i); else paso = p;
    }
    actual = i;
    copiar(ult_ruta, sizeof ult_ruta, canc[i].ruta);
    ult_pos = desde_s;
    guardar_estado();
    escribir_volumen();
    error_txt[0] = 0;
    if (!leer_info(canc[i].ruta)) {
        estado = DETENIDO;
        copiar(estado_txt, sizeof estado_txt, "error");
        copiar(error_txt, sizeof error_txt, "Could not read the MP3.");
        registro("no se pudo leer %s", canc[i].ruta);
        despierto(0); /* que el Kindle no crea que algo sigue sonando */
        cambios++;
        return 0;
    }
    pos_base = desde_s * 1000;
    if (pos_base < 0) pos_base = 0;
    if (pos_base > dur_ms) pos_base = dur_ms;
    if (pos_base >= dur_ms - 1000) pos_base = 0;
    int r = lanzar();
    if (r < 0) {
        recordar_posicion(1); /* queda elegida, en pausa: suena al conectar y tocar ▶ */
        return 1;
    } else if (!r) {
        estado = DETENIDO;
        copiar(estado_txt, sizeof estado_txt, "error");
        copiar(error_txt, sizeof error_txt, "Could not start the player.");
    } else {
        copiar(estado_txt, sizeof estado_txt, "playing");
    }
    registro("suena %s desde %ld s", canc[i].nombre, desde_s);
    cambios++;
    return 1;
}

static void poner_emisora(int i) {
    if (i < 0 || i >= nemis) return;
    if (actual >= 0 && !radio) recordar_posicion(1);
    cortar();
    actual = -1;
    radio = 1;
    emisora = i;
    copiar(ult_emisora, sizeof ult_emisora, emis[i].url);
    guardar_estado();
    escribir_volumen();
    pos_base = 0;
    dur_ms = 0;
    error_txt[0] = 0;
    aviso_bt = 0;
    int r = lanzar();
    if (r > 0) copiar(estado_txt, sizeof estado_txt, "connecting");
    else if (r == 0) {
        estado = DETENIDO;
        copiar(estado_txt, sizeof estado_txt, "error");
        copiar(error_txt, sizeof error_txt, "Could not start the radio.");
    }
    registro("emisora %s", emis[i].nombre);
    cambios++;
}

static void pausar(void) {
    if (estado != SONANDO) return;
    pos_base = radio ? 0 : posicion();
    cortar();
    estado = PAUSADO;
    copiar(estado_txt, sizeof estado_txt, "paused");
    despierto(0);
    recordar_posicion(1);
    cambios++;
}

static void continuar(void) {
    if (estado != PAUSADO) return;
    escribir_volumen();
    if (radio) {
        if (emisora >= 0 && lanzar() > 0) copiar(estado_txt, sizeof estado_txt, "connecting");
    } else if (actual >= 0 && lanzar() > 0) {
        copiar(estado_txt, sizeof estado_txt, "playing");
    }
    cambios++;
}

static void detener(void) {
    recordar_posicion(1);
    dormir_hasta = 0;
    cortar();
    if (estado != DETENIDO) despierto(0);
    estado = DETENIDO;
    actual = -1;
    radio = 0;
    emisora = -1;
    pos_base = 0;
    dur_ms = 0;
    copiar(estado_txt, sizeof estado_txt, "stopped");
    cambios++;
}

static int ultima(long *pos) {
    if (!*ult_ruta) return -1;
    int i = buscar(ult_ruta);
    if (i >= 0 && pos) *pos = ult_pos;
    return i;
}

/* La última canción, cargada en pausa (sin sonar), para mostrar dónde quedó. */
static void cargar_ultima(void) {
    long p = 0;
    int i = ultima(&p);
    if (i < 0 || actual >= 0 || radio || !leer_info(canc[i].ruta)) return;
    hacer_orden(i);
    actual = i;
    pos_base = p * 1000;
    estado = PAUSADO;
    copiar(estado_txt, sizeof estado_txt, "paused");
    cambios++;
}

static void alternar(void) {
    if (radio) {
        if (estado == SONANDO) pausar();
        else if (estado == PAUSADO) continuar();
        else poner_emisora(emisora);
        return;
    }
    if (actual < 0) {
        long p = 0;
        int i = ultima(&p);
        if (i >= 0) reproducir(i, p);
        else if (ncanc > 0) reproducir(0, 0);
        return;
    }
    if (estado == SONANDO) pausar();
    else if (estado == PAUSADO) continuar();
    else reproducir(actual, 0);
}

/* Siguiente en el orden; «manual» no hace caso de «repetir una». */
static void siguiente(int manual) {
    if (radio) {
        if (nemis) poner_emisora(((emisora < 0 ? -1 : emisora) + 1) % nemis);
        return;
    }
    if (ncanc == 0) return;
    if (norden != ncanc) hacer_orden(actual >= 0 ? actual : 0);
    if (!manual && repetir == 1 && actual >= 0) { reproducir(actual, 0); return; }
    int p = paso + 1;
    if (p >= norden) {
        if (!manual && repetir == 2) {
            cortar();
            if (estado != DETENIDO) despierto(0);
            estado = DETENIDO;
            pos_base = 0;
            copiar(estado_txt, sizeof estado_txt, "stopped");
            recordar_posicion(1);
            cambios++;
            return;
        }
        p = 0;
    }
    /* un archivo que no se puede leer (otro formato con nombre .mp3) se salta: como mucho una vuelta */
    for (int k = 0; k < norden; k++) {
        if (reproducir(orden[p], 0)) return;
        registro("se salta: no se puede leer");
        p = (p + 1) % norden;
    }
}

static void ir(long seg) {
    if (radio || actual < 0 || estado == DETENIDO) return;
    long ms = seg * 1000;
    if (ms > dur_ms - 500) ms = dur_ms - 500;
    if (ms < 0) ms = 0;
    int sonaba = estado == SONANDO;
    cortar();
    pos_base = ms;
    if (sonaba) lanzar();
    cambios++;
}

/* Anterior; con más de 3 s sonados, vuelve al principio de la misma. */
static void anterior(void) {
    if (radio) {
        if (nemis) poner_emisora(((emisora < 0 ? 0 : emisora) - 1 + nemis) % nemis);
        return;
    }
    if (actual < 0) return;
    if (posicion() > 3000) { ir(0); return; }
    if (norden != ncanc) hacer_orden(actual);
    int p = paso - 1;
    if (p < 0) p = norden - 1;
    reproducir(orden[p], 0);
}

/* ------------------------------------------------------------ eventos: powerd y los botones */

/* Escucha con lipc-wait-event los eventos de powerd (la pantalla apagada) y de btfd (los botones
 * de los auriculares o el parlante: BTavrcpCommand), los dos por la misma tubería. Van en su
 * propio grupo de procesos para cerrarlos juntos. KAPD_EVENTOS cambia la orden (las pruebas le
 * pasan eventos falsos); con KAPD_SIN_LIPC=1 y sin KAPD_EVENTOS no escucha. */
static void escuchar_powerd(void) {
    const char *cmd = getenv("KAPD_EVENTOS");
    if (!cmd || !*cmd) {
        if (sin_lipc) return;
        cmd = "lipc-wait-event -m com.lab126.volumd "
              "userstoreIsLikelyToUnMount,userstoreUnAvailable,userstoreAvailable & "
              "lipc-wait-event -m com.lab126.powerd "
              "goingToScreenSaver,outOfScreenSaver,readyToSuspend,suspending,resuming & "
              "exec lipc-wait-event -m com.lab126.btfd BTavrcpCommand,BTstateChanged,btavDisconnected";
    }
    int t[2];
    if (pipe2(t, O_CLOEXEC) < 0) return;
    pid_t p = fork();
    if (p == 0) {
        setpgid(0, 0);
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 2); }
        dup2(t[1], 1);
        signal(SIGPIPE, SIG_DFL);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    if (p > 0) setpgid(p, p);
    close(t[1]);
    if (p < 0) { close(t[0]); return; }
    fcntl(t[0], F_SETFL, O_NONBLOCK);
    escucha_fd = t[0];
    escucha_pid = p;
    elen = 0;
}

/* Como hace playermgr (el reproductor de Amazon): powerd avisa readyToSuspend cada 60 s mientras
 * la pantalla está apagada; si suena, se le pide que espere otros 60 s. Así el Bluetooth no se
 * corta. En pausa no se le pide nada y el Kindle se suspende como siempre. */
/* Un botón del dispositivo Bluetooth (AVRCP), según btfd: 0 pausa, 1 reproducir, 3 siguiente,
 * 4 anterior (medido con un parlante). El parlante lleva su propio estado y manda «pausa» o
 * «reproducir» según lo que cree: se obedece sin alternar, así nunca se desacompasan. */
static void boton_bluetooth(int n) {
    switch (n) {
    case 0: /* pausa */
    case 2: /* detener: como pausa, para poder seguir */
        if (estado == SONANDO) pausar();
        registro("botón Bluetooth %d: pausa", n);
        break;
    case 1: /* reproducir */
        if (estado == PAUSADO) continuar();
        else if (estado == DETENIDO) alternar();
        registro("botón Bluetooth 1: reproducir");
        break;
    case 3:
        siguiente(1);
        registro("botón Bluetooth 3: siguiente");
        break;
    case 4:
        anterior();
        registro("botón Bluetooth 4: anterior");
        break;
    default:
        registro("botón Bluetooth %d: sin uso", n);
        return;
    }
    cambios++;
}

static void evento_powerd(const char *l) {
    if (!strncmp(l, "BTavrcpCommand", 14)) {
        boton_bluetooth(atoi(l + 14));
        return;
    }
    /* El Bluetooth cambió (0 apagado, 1 sin aparato, 2 conectado) o se cortó el audio: sin él no
     * suena nada, así que se pausa ya (sin esperar a que el sonido se atasque) y se avisa. */
    if (!strncmp(l, "BTstateChanged", 14) || !strncmp(l, "btavDisconnected", 16)) {
        int antes = bt;
        bt = l[0] == 'b' ? 1 : atoi(l + 14);
        if (bt < 2) {
            if (estado == SONANDO) {
                pausar();
                quedar_sin_bt();
                registro("se desconectó el Bluetooth (%s): en pausa", l);
            }
        } else if (aviso_bt) {
            error_txt[0] = 0;
            aviso_bt = 0;
            cambios++;
            registro("Bluetooth conectado: listo para sonar");
        } else if (antes != bt) cambios++;
        return;
    }
    /* Modo USB (volumd): hay que soltar /mnt/us. Se pausa (recuerda dónde iba) y así se cierran el
     * reproductor y el MP3. Al volver, se relee la carpeta: aparecen las canciones copiadas. */
    if (!strncmp(l, "userstoreIsLikelyToUnMount", 26)) {
        if (estado == SONANDO) pausar();
        registro("USB: se suelta /mnt/us (en pausa)");
        return;
    }
    if (!strncmp(l, "userstoreUnAvailable", 20)) {
        registro("USB: /mnt/us no está");
        return;
    }
    if (!strncmp(l, "userstoreAvailable", 18)) {
        if (estado != SONANDO) {
            escanear();
            cargar_ultima();
        }
        registro("USB: /mnt/us de vuelta, %d canciones", ncanc);
        cambios++;
        return;
    }
    if (!strncmp(l, "readyToSuspend", 14)) {
        if (estado == SONANDO) {
            const char *a = getenv("KAPD_APLAZAR");
            if (!a || !*a) a = "lipc-set-prop com.lab126.powerd deferSuspend 60 >/dev/null 2>&1 &";
            if (system(a)) {}
            registro("powerd va a suspender: suena, que espere 60 s");
        } else {
            registro("powerd va a suspender: no suena, que suspenda");
        }
    } else if (*l) {
        registro("powerd: %s", l);
    }
}

static void leer_powerd(void) {
    for (;;) {
        ssize_t n = read(escucha_fd, ebuf + elen, sizeof ebuf - 1 - elen);
        if (n > 0) {
            elen += (size_t)n;
            ebuf[elen] = 0;
            char *ini = ebuf, *fin;
            while ((fin = strchr(ini, '\n'))) {
                *fin = 0;
                evento_powerd(ini);
                ini = fin + 1;
            }
            elen = strlen(ini);
            memmove(ebuf, ini, elen + 1);
            if (elen >= sizeof ebuf - 1) elen = 0; /* una línea absurda: fuera */
            continue;
        }
        if (n == 0 || (errno != EAGAIN && errno != EINTR)) {
            /* se cerró (lo recoge waitpid en latido): se vuelve a lanzar en 10 s */
            close(escucha_fd);
            escucha_fd = -1;
            escucha_reintento = ahora_ms() + 10000;
        }
        return;
    }
}

/* ------------------------------------------------------------ ¿el sonido avanza? */

static long tics(pid_t p) {
    char r[64], b[512];
    snprintf(r, sizeof r, "/proc/%d/stat", (int)p);
    FILE *f = fopen(r, "r");
    if (!f) return -1;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    char *c = strrchr(b, ')'); /* el nombre puede tener espacios */
    if (!c) return -1;
    long ut = 0, stt = 0;
    /* tras ")": estado ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime */
    if (sscanf(c + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %ld %ld", &ut, &stt) != 2) return -1;
    return ut + stt;
}

/* el decodificador: el hijo del script de esta canción que no es gst-launch (kap-mp3dec) */
static pid_t buscar_decodificador(void) {
    DIR *d = opendir("/proc");
    if (!d) return 0;
    struct dirent *e;
    pid_t hallado = 0;
    while (!hallado && (e = readdir(d))) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        char r[300], b[300];
        snprintf(r, sizeof r, "/proc/%s/stat", e->d_name);
        FILE *f = fopen(r, "r");
        if (!f) continue;
        size_t n = fread(b, 1, sizeof b - 1, f);
        fclose(f);
        b[n] = 0;
        char *a = strchr(b, '('), *c = strrchr(b, ')');
        int padre = 0;
        if (!a || !c || !strncmp(a + 1, "gst-launch", 10)) continue; /* gst espera en poll */
        if (sscanf(c + 1, " %*c %d", &padre) == 1 && padre == hijo) hallado = (pid_t)atoi(e->d_name);
    }
    closedir(d);
    return hallado;
}

/* Si el decodificador no gasta nada de CPU en ATASCO_MS, el sonido no sale (el Bluetooth se
 * desconectó y el mezclador no toma nada): queda en pausa donde se paró, en vez de «sonar»
 * para siempre sin terminar. */
static void vigilar_sonido(void) {
    if (estado != SONANDO || radio || hijo <= 0) return;
    long ah = ahora_ms();
    if (ah < t_inicio) return;
    if (dec_pid <= 0 || kill(dec_pid, 0) < 0) {
        dec_pid = buscar_decodificador();
        dec_ticks = dec_pid > 0 ? tics(dec_pid) : -1;
        ult_avance = ah;
        pos_avance = posicion();
        return;
    }
    long t = tics(dec_pid);
    if (t < 0) { dec_pid = 0; return; }
    if (t != dec_ticks) {
        dec_ticks = t;
        ult_avance = ah;
        pos_avance = posicion();
        return;
    }
    if (ah - ult_avance < ATASCO_MS) return;
    long p = pos_avance;
    cortar();
    pos_base = p;
    estado = PAUSADO;
    copiar(estado_txt, sizeof estado_txt, "paused");
    despierto(0);
    recordar_posicion(1);
    registro("el sonido no avanza desde hace %d s (¿se desconectó el Bluetooth?): en pausa en %ld s",
             ATASCO_MS / 1000, p / 1000);
    cambios++;
}

/* ------------------------------------------------------------ cada segundo */

static void latido(void) {
    int st;
    pid_t p;
    int termino = 0;
    while ((p = waitpid(-1, &st, WNOHANG)) > 0) {
        if (p == hijo) { hijo = 0; termino = 1; }
        if (p == escucha_pid) {
            /* se cerró la escucha: fuera el resto del grupo, y se vuelve a lanzar en 10 s */
            kill(-escucha_pid, SIGTERM);
            escucha_pid = 0;
            if (escucha_fd >= 0) { close(escucha_fd); escucha_fd = -1; }
            escucha_reintento = ahora_ms() + 10000;
        }
    }
    if (termino && estado == SONANDO) {
        long p = posicion(); /* antes de olvidar cuándo empezó */
        t_inicio = -1;
        if (radio) {
            estado = DETENIDO;
            copiar(estado_txt, sizeof estado_txt, "error");
            copiar(error_txt, sizeof error_txt, "Could not connect to the station.");
            despierto(0);
            registro("la radio se rindió");
            cambios++;
        } else {
            if (p < dur_ms - 3000) {
                /* terminó mucho antes del final: lo cortaron desde fuera (no es el fin de la
                 * canción). Queda en pausa ahí, en vez de saltar a otra. */
                pos_base = p;
                estado = PAUSADO;
                copiar(estado_txt, sizeof estado_txt, "paused");
                despierto(0);
                recordar_posicion(1);
                registro("el reproductor se cortó en %ld s de %ld: en pausa", p / 1000, dur_ms / 1000);
                cambios++;
            } else {
                estado = DETENIDO;
                pos_base = dur_ms;
                despierto(0);
                siguiente(0);
            }
        }
    }
    if (radio && estado == SONANDO) {
        char t[16] = "";
        FILE *f = fopen(RADIO_FILE, "r");
        if (f) { if (fscanf(f, "%15s", t) != 1) t[0] = 0; fclose(f); }
        const char *n = !strcmp(t, "sonando") ? "playing" : !strcmp(t, "error") ? "error" : "connecting";
        if (strcmp(n, estado_txt)) { copiar(estado_txt, sizeof estado_txt, n); cambios++; }
    }
    if (dormir_hasta && time(NULL) >= dormir_hasta) {
        dormir_hasta = 0;
        if (estado == SONANDO) pausar();
        registro("temporizador: pausa");
        cambios++;
    }
    if (estado == SONANDO && !radio && time(NULL) - ult_guardado >= 30) recordar_posicion(1);
    vigilar_sonido();
    if (escucha_fd < 0 && ahora_ms() >= escucha_reintento) {
        escucha_reintento = ahora_ms() + 10000;
        escuchar_powerd();
    }
}

/* ------------------------------------------------------------ órdenes */

typedef struct { char *b; size_t n, cap; } Buf;

static void put(Buf *o, const char *fmt, ...) {
    va_list ap;
    for (;;) {
        va_start(ap, fmt);
        int k = vsnprintf(o->b + o->n, o->cap - o->n, fmt, ap);
        va_end(ap);
        if (k < 0) return;
        if (o->n + (size_t)k < o->cap) { o->n += (size_t)k; return; }
        o->cap = (o->cap + (size_t)k) * 2;
        o->b = realloc(o->b, o->cap);
    }
}

static void estado_completo(Buf *o) {
    long dur = radio ? 0 : dur_ms;
    long falta = dormir_hasta ? (long)(dormir_hasta - time(NULL) + 59) / 60 : 0;
    if (dormir_hasta && falta < 1) falta = 1;
    put(o, "changes %lu\nstate %s\nmode %s\npos %.1f\ndur %.1f\nvol %d\nrepeat %s\nshuffle %d\nsleep %ld\n",
        cambios, estado_txt, radio ? "radio" : "file", posicion() / 1000.0, dur / 1000.0, vol,
        REPETIR[repetir], aleatorio, falta);
    put(o, "folder %s\nfresh %d\nlast_station %s\nbt %d\n", carpeta, nuevo, ult_emisora, bt >= 2);
    put(o, "source %s\nsource_arg %s\n", FUENTES[fuente], fuente_arg);
    if (actual >= 0) put(o, "path %s\nindex %d\ncount %d\n", canc[actual].ruta, actual + 1, ncanc);
    else put(o, "count %d\n", ncanc);
    if (emisora >= 0)
        put(o, "station %d\nstation_url %s\nstation_name %s\n", emisora + 1, emis[emisora].url,
            emis[emisora].nombre);
    if (*error_txt) put(o, "error %s\n", error_txt);
    /* las que siguen a la actual */
    if (!radio && actual >= 0 && norden == ncanc) {
        int p = paso;
        for (int k = 0; k < NEXT_N; k++) {
            p++;
            if (p >= norden) { if (repetir != 0) break; p = 0; }
            if (orden[p] == actual) break;
            put(o, "next %s\n", canc[orden[p]].ruta);
        }
    }
    put(o, "end\n");
}

static void ejecutar(char *l, Buf *o) {
    l[strcspn(l, "\r\n")] = 0;
    char *arg = strchr(l, ' ');
    if (arg) *arg++ = 0; else arg = "";
    registro("orden: %s %s", l, arg);
    if (!strcmp(l, "status")) { estado_completo(o); return; }
    else if (!strcmp(l, "toggle")) alternar();
    else if (!strcmp(l, "pause")) { if (estado == SONANDO) pausar(); }
    else if (!strcmp(l, "next")) siguiente(1);
    else if (!strcmp(l, "prev")) anterior();
    else if (!strcmp(l, "stop")) detener();
    else if (!strcmp(l, "refresh")) escanear();
    else if (!strcmp(l, "seek")) ir(atol(arg));
    else if (!strcmp(l, "move")) {
        long s = posicion() / 1000 + atol(arg);
        if (dur_ms > 0 && s * 1000 > dur_ms - 1000) s = dur_ms / 1000 - 1;
        ir(s);
    } else if (!strcmp(l, "vol")) {
        vol = atoi(arg);
        if (vol < 0) vol = 0;
        if (vol > 100) vol = 100;
        escribir_volumen();
        guardar_estado();
        cambios++;
    } else if (!strcmp(l, "repeat")) {
        for (int i = 0; i < 3; i++) if (!strcmp(arg, REPETIR[i])) repetir = i;
        guardar_estado();
        cambios++;
    } else if (!strcmp(l, "shuffle")) {
        aleatorio = atoi(arg) ? 1 : 0;
        if (actual >= 0) hacer_orden(actual); else norden = 0;
        guardar_estado();
        cambios++;
    } else if (!strcmp(l, "folder")) {
        /* otra carpeta de música: vuelve a «toda la música» de esa carpeta */
        if (*arg) {
            detener();
            copiar(carpeta, sizeof carpeta, arg);
            fuente = F_TODA;
            fuente_arg[0] = 0;
            escanear();
            norden = 0;
            guardar_estado();
        }
    } else if (!strcmp(l, "source")) {
        /* source all | source folder <carpeta> | source list <archivo.m3u>. Si la canción que
         * suena está en la nueva cola, sigue sonando; si no, se detiene. */
        char *a2 = strchr(arg, ' ');
        if (a2) *a2++ = 0; else a2 = "";
        int nf = -1;
        for (int i = 0; i < 3; i++) if (!strcmp(arg, FUENTES[i])) nf = i;
        if (nf < 0 || (nf != F_TODA && !*a2)) { put(o, "error bad source\n"); return; }
        int habia = actual >= 0 && !radio;
        if (habia) recordar_posicion(0);
        fuente = nf;
        copiar(fuente_arg, sizeof fuente_arg, nf == F_TODA ? "" : a2);
        escanear();
        if (habia && actual < 0) detener();
        guardar_estado();
        cambios++;
    } else if (!strcmp(l, "play")) {
        char *ruta = strchr(arg, ' ');
        long desde = atol(arg);
        if (ruta) {
            ruta++;
            int i = buscar(ruta);
            if (i < 0) { escanear(); i = buscar(ruta); }
            if (i >= 0) reproducir(i, desde);
            else put(o, "error not in the folder\n");
        }
    } else if (!strcmp(l, "last")) {
        /* la interfaz pasa sus ajustes viejos la primera vez: no suena */
        char *ruta = strchr(arg, ' ');
        if (ruta) { copiar(ult_ruta, sizeof ult_ruta, ruta + 1); ult_pos = atol(arg); }
        nuevo = 0;
        guardar_estado();
        if (actual < 0 && !radio) cargar_ultima();
    } else if (!strcmp(l, "stations")) {
        /* la app cambió emisoras.txt: la emisora puesta sigue sonando con su nuevo índice */
        char url[1024] = "";
        if (emisora >= 0) copiar(url, sizeof url, emis[emisora].url);
        int antes = emisora;
        cargar_emisoras();
        emisora = -1;
        for (int i = 0; *url && i < nemis; i++)
            if (!strcmp(emis[i].url, url)) { emisora = i; break; }
        if (antes >= 0 && emisora < 0) detener();
        cambios++;
    } else if (!strcmp(l, "station")) {
        cargar_emisoras();
        poner_emisora(atoi(arg) - 1);
    } else if (!strcmp(l, "sleep")) {
        long m = atol(arg);
        dormir_hasta = m > 0 ? time(NULL) + m * 60 : 0;
        cambios++;
    } else if (!strcmp(l, "quit")) {
        salir = 1;
    } else {
        put(o, "error unknown command\n");
        return;
    }
    put(o, "ok\n");
}

/* ------------------------------------------------------------ socket */

static int conectar(void) {
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    copiar(a.sun_path, sizeof a.sun_path, SOCK_PATH);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { close(s); return -1; }
    return s;
}

static int escuchar(void) {
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0) return -1;
    unlink(SOCK_PATH);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    copiar(a.sun_path, sizeof a.sun_path, SOCK_PATH);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 8)) { close(s); return -1; }
    chmod(SOCK_PATH, 0666);
    fcntl(s, F_SETFD, FD_CLOEXEC);
    return s;
}

static void atender(int c) {
    char l[2048];
    size_t n = 0;
    struct pollfd pf = { .fd = c, .events = POLLIN };
    while (n + 1 < sizeof l && poll(&pf, 1, 500) > 0) {
        ssize_t k = read(c, l + n, sizeof l - 1 - n);
        if (k <= 0) break;
        n += (size_t)k;
        if (memchr(l, '\n', n)) break;
    }
    l[n] = 0;
    Buf o = { malloc(4096), 0, 4096 };
    o.b[0] = 0;
    ejecutar(l, &o);
    size_t e = 0;
    while (e < o.n) {
        ssize_t k = write(c, o.b + e, o.n - e);
        if (k <= 0) break;
        e += (size_t)k;
    }
    free(o.b);
    close(c);
}

static int cliente(int argc, char **argv) {
    int s = conectar();
    if (s < 0) { fprintf(stderr, "kapd no está corriendo\n"); return 1; }
    char l[2048] = "";
    for (int i = 0; i < argc; i++) {
        if (i) strncat(l, " ", sizeof l - strlen(l) - 1);
        strncat(l, argv[i], sizeof l - strlen(l) - 1);
    }
    strncat(l, "\n", sizeof l - strlen(l) - 1);
    if (write(s, l, strlen(l)) < 0) { close(s); return 1; }
    char b[4096];
    ssize_t k;
    while ((k = read(s, b, sizeof b)) > 0) fwrite(b, 1, (size_t)k, stdout);
    close(s);
    return 0;
}

static void al_terminar(int s) { (void)s; salir = 1; }

static void rutas(void) {
    const char *t = getenv("KAPD_TMP");
    if (!t || !*t) t = "/var/tmp";
    snprintf(SOCK_PATH, sizeof SOCK_PATH, "%s/kapd.sock", t);
    snprintf(VOL_FILE, sizeof VOL_FILE, "%s/kap.vol", t);
    snprintf(PID_FILE, sizeof PID_FILE, "%s/kap.gst", t);
    snprintf(RADIO_FILE, sizeof RADIO_FILE, "%s/kap.radio", t);
    const char *l = getenv("KAPD_SIN_LIPC");
    sin_lipc = l && *l == '1';
    const char *b = getenv("KAPD_BT"); /* pruebas: el BTstate de partida */
    if (b && *b) bt = atoi(b);
}

/* KAP en el menú desplegable del Kindle: kapd (que arranca solo al encender) deja corriendo
 * kap-menu.sh. Él mismo no hace nada si ya corre. Doble fork: queda huérfano, sin zombis. */
static void lanzar_menu(void) {
    if (sin_lipc) return; /* en las pruebas no */
    char sh[700];
    snprintf(sh, sizeof sh, "%s/kap-menu.sh", DIRAPP);
    if (access(sh, R_OK)) return;
    pid_t p = fork();
    if (p == 0) {
        setsid();
        if (fork() > 0) _exit(0);
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        for (int fd = 3; fd < 1024; fd++) close(fd);
        signal(SIGPIPE, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        execl("/bin/sh", "sh", sh, (char *)NULL);
        _exit(127);
    }
    if (p > 0) waitpid(p, NULL, 0);
    registro("kap-menu lanzado (%s)", sh);
}

int main(int argc, char **argv) {
    rutas();
    if (argc >= 2 && !strcmp(argv[1], "-c")) return cliente(argc - 2, argv + 2);
    int fondo = argc >= 2 && !strcmp(argv[1], "-d");
    if (argc < 2 || (!fondo && strcmp(argv[1], "-f"))) {
        fprintf(stderr, "uso: kapd -d|-f [carpeta_kap] | kapd -c orden…\n");
        return 2;
    }
    copiar(DIRAPP, sizeof DIRAPP, argc >= 3 ? argv[2] : "/mnt/us/kap");
    snprintf(BIN, sizeof BIN, "%s/bin", DIRAPP);
    snprintf(ESTADO_F, sizeof ESTADO_F, "%s/kapd.estado", DIRAPP);
    snprintf(EMISORAS_F, sizeof EMISORAS_F, "%s/emisoras.txt", DIRAPP);
    snprintf(LOG_F, sizeof LOG_F, "%s/kapd.log", DIRAPP);

    int prueba = conectar();
    if (prueba >= 0) { close(prueba); return 0; } /* ya corre */

    if (fondo) {
        pid_t p = fork();
        if (p < 0) return 1;
        if (p > 0) return 0;
        setsid();
        if (fork() > 0) _exit(0);
        if (chdir("/")) {}
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); if (nul > 2) close(nul); }
        /* Lo arranca KOReader: sin esto heredaría sus descriptores, entre ellos la pantalla táctil
         * agarrada (EVIOCGRAB), y al cerrar KAP el Kindle se quedaría sin toques. */
        for (int fd = 3; fd < 1024; fd++) close(fd);
    }
    struct stat st;
    if (!stat(LOG_F, &st) && st.st_size > 200000) unlink(LOG_F);
    FILE *z = popen("date +%z", "r");
    if (z) {
        char b[16] = "";
        if (fgets(b, sizeof b, z) && (b[0] == '+' || b[0] == '-') && strlen(b) >= 5) {
            long v = atol(b + 1);
            desfase = (v / 100) * 3600 + (v % 100) * 60;
            if (b[0] == '-') desfase = -desfase;
        }
        pclose(z);
    }
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, al_terminar);
    signal(SIGINT, al_terminar);
    signal(SIGHUP, SIG_IGN);
    srand((unsigned)(time(NULL) ^ getpid()));

    int srv = escuchar();
    if (srv < 0) { registro("no se pudo abrir %s: %s", SOCK_PATH, strerror(errno)); return 1; }
    registro("kapd arranca (pid %d, carpeta %s)", (int)getpid(), DIRAPP);
    cargar_estado();
    cargar_emisoras();
    escanear();
    escribir_volumen();
    cargar_ultima();

    escuchar_powerd();
    bt_conectado(); /* el Bluetooth de partida (luego lo siguen los eventos de btfd) */
    lanzar_menu();
    long proximo = ahora_ms();
    while (!salir) {
        struct pollfd pf[2] = { { .fd = srv, .events = POLLIN }, { .fd = escucha_fd, .events = POLLIN } };
        long espera = proximo - ahora_ms();
        if (espera < 0) espera = 0;
        /* En reposo (sin sonar, sin temporizador, con la escucha abierta) no hace falta el latido:
         * se espera sin límite a una orden o a un evento. Así, en pausa no despierta nunca. */
        if (estado != SONANDO && !dormir_hasta && escucha_fd >= 0) espera = -1;
        if (poll(pf, escucha_fd >= 0 ? 2 : 1, (int)espera) > 0) {
            if (pf[0].revents & POLLIN) {
                /* CLOEXEC: si el reproductor heredara la conexión, el cliente esperaría a que termine */
                int c = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
                if (c >= 0) atender(c);
            }
            if (escucha_fd >= 0 && (pf[1].revents & (POLLIN | POLLHUP | POLLERR))) leer_powerd();
        }
        /* el latido, una vez por segundo aunque lleguen órdenes o eventos */
        if (ahora_ms() >= proximo) {
            latido();
            proximo = ahora_ms() + 1000;
        }
    }
    if (escucha_fd >= 0) close(escucha_fd);
    if (escucha_pid > 0) kill(-escucha_pid, SIGTERM); /* el grupo: powerd y btfd */
    recordar_posicion(1);
    cortar();
    if (estado == SONANDO) despierto(0);
    close(srv);
    unlink(SOCK_PATH);
    registro("kapd termina");
    return 0;
}
