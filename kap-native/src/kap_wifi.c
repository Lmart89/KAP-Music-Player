/* KAP nativo: «Songs over Wi-Fi», copiado de la app de KOReader (kap_wifi.lua).

   Mientras la pantalla está abierta, un servidor web pequeño (hilos aparte, así la pantalla y la
   música no se paran) deja ver desde el navegador de un celular o un PC de la misma red las
   canciones de la carpeta de música, subir MP3 (varios a la vez) y eliminarlos. La página es
   kap_wifi.html (junto al programa). Para entrar hay que escribir el código de 4 cifras que muestra
   el Kindle; luego una cookie lo recuerda. El puerto se abre en el cortafuegos del Kindle solo
   mientras está encendido, y la app no se cierra sola mientras tanto.

       GET  /                      la página
       GET  /entrar?pin=1234       comprueba el código
       GET  /lista                 JSON: { carpeta, libre, archivos: [ { n, t, f, sonando } ] }
       PUT  /subir?n=nombre.mp3    sube un MP3 (409 «exists» si ya existe, salvo con &reemplazar=1)
       POST /eliminar?n=nombre.mp3 lo borra (409 si es la canción del reproductor)

   ‹ Back apaga el servidor. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>

#include "kap_comun.h"

void kp_limpiar(void);   /* kindle_pantalla.c: el próximo cuadro, refresco completo */

static const int PUERTOS[] = {8080, 8081, 8082, 8090};
#define ESPERA 20                     /* segundos sin datos antes de dar por perdida una subida */
#define MAX_ARCHIVO (1024LL * 1024 * 1024)
#define MAX_ACTIVIDAD 5

/* ------------------------------------------------------------------ */
/* Lo compartido entre la pantalla y los hilos del servidor             */
/* ------------------------------------------------------------------ */

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static char carpeta[1024], en_uso[1024];   /* los pone la pantalla cada segundo */
static char actividad[MAX_ACTIVIDAD][320];
static int n_actividad, cambios, cambio_lista;
static volatile int apagado = 1;
static int srv = -1, puerto;
static pthread_t hilo;
static char pin[5], clave[17];   /* clave: la de la sesión abierta ("" si no hay ninguna) */
static time_t visto;              /* la última vez que el navegador de la sesión dio señales */
#define SESION_VIVA 15            /* segundos: la página pregunta cada 3 */
static void al_azar(unsigned char *b, size_t n);
static void nuevo_codigo(void);
static char *pagina;
static size_t n_pagina;

static void evento(const char *tipo, const char *nombre) {
    time_t s = time(NULL);
    struct tm t;
    localtime_r(&s, &t);
    pthread_mutex_lock(&m);
    memmove(actividad[1], actividad[0], sizeof actividad[0] * (MAX_ACTIVIDAD - 1));
    snprintf(actividad[0], sizeof actividad[0], "%d:%02d   %s%s", t.tm_hour, t.tm_min, tr(tipo), nombre ? nombre : "");
    if (n_actividad < MAX_ACTIVIDAD) n_actividad++;
    cambios++;
    if (nombre) cambio_lista = 1;
    pthread_mutex_unlock(&m);
}

static void la_carpeta(char *b, size_t n) {
    pthread_mutex_lock(&m);
    snprintf(b, n, "%s", carpeta);
    pthread_mutex_unlock(&m);
}

static int esta_en_uso(const char *ruta) {
    pthread_mutex_lock(&m);
    int si = *en_uso && !strcmp(en_uso, ruta);
    pthread_mutex_unlock(&m);
    return si;
}

/* ------------------------------------------------------------------ */
/* Texto                                                               */
/* ------------------------------------------------------------------ */

typedef struct { char *d; size_t n, cap; } Buf;

static void b_add(Buf *b, const char *s, size_t k) {
    if (b->n + k + 1 > b->cap) {
        b->cap = (b->n + k + 1) * 2;
        b->d = realloc(b->d, b->cap);
    }
    memcpy(b->d + b->n, s, k);
    b->n += k;
    b->d[b->n] = 0;
}

static void b_fmt(Buf *b, const char *fmt, ...) {
    char t[1400];
    va_list a;
    va_start(a, fmt);
    int k = vsnprintf(t, sizeof t, fmt, a);
    va_end(a);
    if (k > 0) b_add(b, t, (size_t)k < sizeof t ? (size_t)k : sizeof t - 1);
}

static void b_json(Buf *b, const char *s) {
    b_add(b, "\"", 1);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { char e[2] = {'\\', (char)c}; b_add(b, e, 2); }
        else if (c < 0x20) b_fmt(b, "\\u%04x", c);
        else b_add(b, (const char *)s, 1);
    }
    b_add(b, "\"", 1);
}

static int hex(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* El valor de «clave» en una consulta (a=1&b=2), decodificado. 0 si no está. */
static int parametro(const char *q, const char *nombre, char *out, size_t n) {
    size_t k = strlen(nombre);
    while (q && *q) {
        const char *fin = strchr(q, '&');
        size_t largo = fin ? (size_t)(fin - q) : strlen(q);
        if (largo > k && !strncmp(q, nombre, k) && q[k] == '=') {
            size_t o = 0;
            for (size_t i = k + 1; i < largo && o + 1 < n; i++) {
                if (q[i] == '+') out[o++] = ' ';
                else if (q[i] == '%' && i + 2 < largo && hex(q[i + 1]) >= 0 && hex(q[i + 2]) >= 0) {
                    out[o++] = (char)(hex(q[i + 1]) * 16 + hex(q[i + 2]));
                    i += 2;
                } else out[o++] = q[i];
            }
            out[o] = 0;
            return 1;
        }
        q = fin ? fin + 1 : NULL;
    }
    return 0;
}

/* Un nombre de archivo que acepta FAT32, sin carpetas. 0 si queda vacío. */
static int limpiar_nombre(char *n) {
    char *b = strrchr(n, '/'), *c = strrchr(n, '\\');
    if (c > b) b = c;
    if (b) memmove(n, b + 1, strlen(b + 1) + 1);
    size_t o = 0;
    for (size_t i = 0; n[i]; i++) {
        unsigned char ch = (unsigned char)n[i];
        if (ch < 0x20 || ch == 0x7f) continue;
        n[o++] = strchr(":*?\"<>|", ch) ? '_' : (char)ch;
    }
    n[o] = 0;
    size_t i = 0;
    while (n[i] == ' ' || n[i] == '.') i++;
    memmove(n, n + i, strlen(n + i) + 1);
    size_t k = strlen(n);
    while (k && (n[k - 1] == ' ' || n[k - 1] == '.')) n[--k] = 0;
    return k > 0;
}

static int es_mp3(const char *n) {
    size_t k = strlen(n);
    return k > 4 && !strcasecmp(n + k - 4, ".mp3");
}

/* Una cabecera de la petición (sin distinguir mayúsculas), o 0 */
static int cabecera(const char *h, const char *nombre, char *out, size_t n) {
    size_t k = strlen(nombre);
    for (const char *l = strstr(h, "\r\n"); l; l = strstr(l + 2, "\r\n")) {
        const char *p = l + 2;
        if (!strncasecmp(p, nombre, k) && p[k] == ':') {
            p += k + 1;
            while (*p == ' ') p++;
            const char *fin = strstr(p, "\r\n");
            size_t largo = fin ? (size_t)(fin - p) : strlen(p);
            if (largo >= n) largo = n - 1;
            memcpy(out, p, largo);
            out[largo] = 0;
            return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Respuestas                                                          */
/* ------------------------------------------------------------------ */

static int enviar(int fd, const char *d, size_t n) {
    while (n) {
        ssize_t k = send(fd, d, n, MSG_NOSIGNAL);
        if (k <= 0) { if (k < 0 && errno == EINTR) continue; return -1; }
        d += k;
        n -= (size_t)k;
    }
    return 0;
}

static const char *estado_txt(int c) {
    switch (c) {
    case 200: return "OK"; case 302: return "Found"; case 400: return "Bad Request"; case 403: return "Forbidden";
    case 404: return "Not Found"; case 409: return "Conflict"; case 411: return "Length Required";
    case 415: return "Unsupported Media Type"; case 507: return "Insufficient Storage";
    default: return "Internal Server Error";
    }
}

static void responder(int fd, int codigo, const char *tipo, const char *cuerpo, size_t n, const char *extra) {
    char h[700];
    int k = snprintf(h, sizeof h, "HTTP/1.0 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                     "Cache-Control: no-store\r\n%sConnection: close\r\n\r\n",
                     codigo, estado_txt(codigo), tipo, n, extra ? extra : "");
    if (enviar(fd, h, (size_t)k) == 0 && n) enviar(fd, cuerpo, n);
}

#define TEXTO "text/plain; charset=utf-8"
#define HTML "text/html; charset=utf-8"

static void texto_plano(int fd, int codigo, const char *t) { responder(fd, codigo, TEXTO, t, strlen(t), NULL); }

enum { E_NADA, E_MAL, E_OCUPADO, E_FUERA };

static void pagina_entrar(int fd, int motivo) {
    const char *nota = motivo == E_MAL ? "<div class=\"error\">Wrong code</div>"
        : motivo == E_OCUPADO ? "<div class=\"error\">Another device is connected to this Kindle. Only one at a "
                                "time: sign out there, or tap “Sign out all browsers” in KAP on the Kindle.</div>"
        : motivo == E_FUERA ? "<div class=\"nota\">You were signed out. Type the new code shown in KAP on the "
                              "Kindle (More → Songs over Wi-Fi).</div>"
        : "";
    char b[2200];
    int k = snprintf(b, sizeof b,
        "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>Sign in · KAP</title><style>"
        "body{font-family:system-ui,-apple-system,\"Segoe UI\",Roboto,sans-serif;margin:0;color:#1d1d1f;background:#f5f5f7}"
        "form{max-width:320px;margin:60px auto;background:#fff;padding:24px;border-radius:12px;text-align:center}"
        "input{font-size:28px;letter-spacing:8px;width:160px;text-align:center;padding:8px;margin:12px 0;border:1px solid #bbb;border-radius:8px}"
        "button{font-size:16px;padding:10px 24px;border:0;border-radius:8px;background:#111;color:#fff;font-weight:600}"
        ".error{color:#b3261e;margin-top:4px}.nota{background:#fff4e5;border:1px solid #f0c27b;color:#5c3b00;border-radius:8px;padding:10px;margin-top:12px;font-size:14px}</style></head><body><form action=\"/entrar\" method=\"get\">"
        "<div><b>KAP</b> · Type the code shown on the Kindle</div>"
        "<input name=\"pin\" inputmode=\"numeric\" maxlength=\"4\" autofocus autocomplete=\"off\">%s"
        "<div><button>Sign in</button></div></form></body></html>",
        nota);
    responder(fd, 403, HTML, b, (size_t)k, NULL);
}

/* ------------------------------------------------------------------ */
/* Lo que se pide                                                      */
/* ------------------------------------------------------------------ */

typedef struct { char n[512]; long long t; long long f; } Archivo;

static int por_nombre(const void *a, const void *b) { return strcasecmp(((const Archivo *)a)->n, ((const Archivo *)b)->n); }

static void lista(int fd) {
    char dir[1024];
    la_carpeta(dir, sizeof dir);
    Archivo *l = NULL;
    int n = 0, cap = 0;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.' || !es_mp3(e->d_name)) continue;
            char r[1600];
            snprintf(r, sizeof r, "%s/%s", dir, e->d_name);
            struct stat s;
            if (stat(r, &s) || !S_ISREG(s.st_mode)) continue;
            if (n == cap) { cap = cap ? cap * 2 : 64; l = realloc(l, sizeof *l * (size_t)cap); }
            snprintf(l[n].n, sizeof l[n].n, "%s", e->d_name);
            l[n].t = (long long)s.st_size;
            l[n].f = (long long)s.st_mtime;
            n++;
        }
        closedir(d);
    }
    if (n) qsort(l, (size_t)n, sizeof *l, por_nombre);
    Buf b = {0};
    b_add(&b, "{\"carpeta\":", 11);
    b_json(&b, dir);
    struct statvfs v;
    if (!statvfs(dir, &v)) b_fmt(&b, ",\"libre\":%llu", (unsigned long long)v.f_bavail * v.f_frsize);
    b_add(&b, ",\"archivos\":[", 13);
    for (int i = 0; i < n; i++) {
        char r[1600];
        snprintf(r, sizeof r, "%s/%s", dir, l[i].n);
        b_add(&b, i ? ",{\"n\":" : "{\"n\":", i ? 6 : 5);
        b_json(&b, l[i].n);
        b_fmt(&b, ",\"t\":%lld,\"f\":%lld%s}", l[i].t, l[i].f, esta_en_uso(r) ? ",\"sonando\":true" : "");
    }
    b_add(&b, "]}", 2);
    responder(fd, 200, "application/json; charset=utf-8", b.d, b.n, NULL);
    free(b.d);
    free(l);
}

static void eliminar(int fd, const char *q) {
    char nombre[512], dir[1024], r[1600];
    if (!parametro(q, "n", nombre, sizeof nombre) || !limpiar_nombre(nombre) || !es_mp3(nombre))
        return texto_plano(fd, 400, "Invalid name");
    la_carpeta(dir, sizeof dir);
    snprintf(r, sizeof r, "%s/%s", dir, nombre);
    struct stat s;
    if (stat(r, &s) || !S_ISREG(s.st_mode)) return texto_plano(fd, 404, "Not found");
    if (esta_en_uso(r)) return texto_plano(fd, 409, "It is in the player");
    if (unlink(r)) return texto_plano(fd, 500, "Could not delete");
    evento("Deleted: ", nombre);
    texto_plano(fd, 200, "OK");
}

/* Un MP3 nuevo: se escribe en «nombre.mp3.subiendo» y al final se le cambia el nombre */
static void subir(int fd, const char *q, const char *h, const char *ya, size_t n_ya) {
    char nombre[512], dir[1024], r[1600], tmp[1700], v[64];
    if (!parametro(q, "n", nombre, sizeof nombre) || !limpiar_nombre(nombre)) return texto_plano(fd, 400, "Invalid name");
    if (!es_mp3(nombre)) return texto_plano(fd, 415, "MP3 files only");
    long long largo = cabecera(h, "content-length", v, sizeof v) ? atoll(v) : 0;
    if (largo <= 0 || largo > MAX_ARCHIVO) return texto_plano(fd, 411, "Missing size");
    la_carpeta(dir, sizeof dir);
    struct stat s;
    if (stat(dir, &s) || !S_ISDIR(s.st_mode)) return texto_plano(fd, 404, "The music folder does not exist");
    snprintf(r, sizeof r, "%s/%s", dir, nombre);
    int existe = !stat(r, &s);
    char reemplazar[8] = "";
    parametro(q, "reemplazar", reemplazar, sizeof reemplazar);
    if (existe && (S_ISDIR(s.st_mode) || strcmp(reemplazar, "1"))) return texto_plano(fd, 409, "exists");
    if (existe && esta_en_uso(r)) return texto_plano(fd, 409, "It is in the player");
    struct statvfs fs;
    if (!statvfs(dir, &fs) && largo > (long long)fs.f_bavail * (long long)fs.f_frsize - 2 * 1024 * 1024)
        return texto_plano(fd, 507, "Not enough space on the Kindle");
    if (cabecera(h, "expect", v, sizeof v) && !strcasecmp(v, "100-continue")) {
        const char *c = "HTTP/1.1 100 Continue\r\n\r\n";
        enviar(fd, c, strlen(c));
    }
    snprintf(tmp, sizeof tmp, "%s.subiendo", r);
    FILE *f = fopen(tmp, "wb");
    if (!f) return texto_plano(fd, 500, "Could not write");

    struct timeval to = {1, 0};   /* de a un segundo: así se nota enseguida si se apaga el servidor */
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    long long resto = largo;
    int bien = 1, sin_datos = 0;
    if (n_ya) {
        size_t k = (long long)n_ya > resto ? (size_t)resto : n_ya;
        if (fwrite(ya, 1, k, f) != k) bien = 0;
        resto -= (long long)k;
    }
    char *trozo = malloc(65536);
    while (bien && resto > 0) {
        if (apagado) { bien = 0; break; }
        ssize_t k = recv(fd, trozo, resto < 65536 ? (size_t)resto : 65536, 0);
        if (k > 0) {
            if (fwrite(trozo, 1, (size_t)k, f) != (size_t)k) bien = 0;
            resto -= k;
            sin_datos = 0;
            pthread_mutex_lock(&m);
            visto = time(NULL);
            pthread_mutex_unlock(&m);
        } else if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            if (++sin_datos > ESPERA) bien = 0;
        } else bien = 0;   /* se cortó */
    }
    free(trozo);
    if (fclose(f)) bien = 0;
    if (!bien) {
        unlink(tmp);
        fprintf(stderr, "wifi: subida cortada: %s\n", nombre);
        return;
    }
    if (existe) unlink(r);
    if (rename(tmp, r)) {
        unlink(tmp);
        return texto_plano(fd, 500, "Could not save");
    }
    sync();
    texto_plano(fd, 200, "OK");
    evento("Received: ", nombre);
}

static void *atender(void *a) {
    int fd = (int)(intptr_t)a;
    struct timeval to = {5, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    to.tv_sec = 15;
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
    size_t cap = 16384, n = 0;
    char *h = malloc(cap), *fin = NULL;
    while (n + 1 < cap) {
        ssize_t k = recv(fd, h + n, cap - 1 - n, 0);
        if (k <= 0) break;
        n += (size_t)k;
        h[n] = 0;
        if ((fin = strstr(h, "\r\n\r\n"))) break;
    }
    if (fin) {
        const char *cuerpo = fin + 4;
        size_t n_cuerpo = n - (size_t)(cuerpo - h);
        fin[2] = 0;   /* las cabeceras terminan en «\r\n» */
        char met[8], dest[2048];
        if (sscanf(h, "%7s %2047s", met, dest) != 2) texto_plano(fd, 400, "Invalid request");
        else {
            char *q = strchr(dest, '?');
            if (q) *q++ = 0;
            char galleta[600] = "", busca[40], mi_pin[5], mi_clave[17];
            pthread_mutex_lock(&m);
            memcpy(mi_pin, pin, sizeof mi_pin);
            memcpy(mi_clave, clave, sizeof mi_clave);
            pthread_mutex_unlock(&m);
            cabecera(h, "cookie", galleta, sizeof galleta);
            snprintf(busca, sizeof busca, "kap=%s", mi_clave);
            int dentro = *mi_clave && strstr(galleta, busca);
            if (dentro) {
                pthread_mutex_lock(&m);
                visto = time(NULL);
                pthread_mutex_unlock(&m);
            }
            /* traía una cookie que ya no vale: la sesión se cerró (desde el Kindle u otro inicio) */
            const char *c = strstr(galleta, "kap=");
            int vieja = !dentro && c && c[4] && c[4] != ';';
            if (!strcmp(dest, "/entrar")) {
                char p[16] = "";
                int dado = parametro(q, "pin", p, sizeof p);
                if (dado && !strcmp(p, mi_pin)) {
                    int ocupado = 0;
                    char nueva[17];
                    unsigned char r[8];
                    al_azar(r, sizeof r);
                    for (int i = 0; i < 8; i++) snprintf(nueva + 2 * i, 3, "%02x", r[i]);
                    pthread_mutex_lock(&m);
                    if (*clave && strcmp(clave, mi_clave) == 0 && !dentro && time(NULL) - visto < SESION_VIVA) ocupado = 1;
                    else { memcpy(clave, nueva, sizeof clave); visto = time(NULL); }
                    pthread_mutex_unlock(&m);
                    if (ocupado) {
                        pagina_entrar(fd, E_OCUPADO);
                        evento("Refused a second device", NULL);
                    } else {
                        char extra[120];
                        snprintf(extra, sizeof extra, "Set-Cookie: kap=%s; Path=/; SameSite=Strict\r\nLocation: /\r\n", nueva);
                        responder(fd, 302, TEXTO, "", 0, extra);
                        evento("A browser connected", NULL);
                    }
                } else pagina_entrar(fd, dado ? E_MAL : vieja ? E_FUERA : E_NADA);
            } else if (!dentro) {
                if (!strcmp(dest, "/") || !strcmp(dest, "/lista") || !strcmp(dest, "/ping"))
                    pagina_entrar(fd, vieja ? E_FUERA : E_NADA);
                else texto_plano(fd, 403, "Signed out");
            }
            else if (!strcmp(dest, "/ping")) texto_plano(fd, 200, "OK");
            else if (!strcmp(dest, "/") && !strcmp(met, "GET")) {
                if (pagina) responder(fd, 200, HTML, pagina, n_pagina, NULL);
                else texto_plano(fd, 500, "kap_wifi.html is missing");
            } else if (!strcmp(dest, "/lista") && !strcmp(met, "GET")) lista(fd);
            else if (!strcmp(dest, "/subir") && !strcmp(met, "PUT")) subir(fd, q, h, cuerpo, n_cuerpo);
            else if (!strcmp(dest, "/eliminar") && !strcmp(met, "POST")) eliminar(fd, q);
            else if (!strcmp(dest, "/salir") && !strcmp(met, "POST")) {
                /* cerrar sesión: el navegador olvida la cookie y vuelve a pedir el código */
                responder(fd, 200, TEXTO, "OK", 2, "Set-Cookie: kap=; Path=/; Max-Age=0; SameSite=Strict\r\n");
                nuevo_codigo();   /* libre para otro dispositivo, con un código nuevo */
                evento("A browser signed out · new code", NULL);
            }
            else texto_plano(fd, 404, "Not found");
        }
    }
    free(h);
    close(fd);
    return NULL;
}

static void *escuchar(void *a) {
    (void)a;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 256 * 1024);
    while (!apagado) {
        struct pollfd p = {srv, POLLIN, 0};
        if (poll(&p, 1, 500) <= 0) continue;
        int c = accept(srv, NULL, NULL);
        if (c < 0) continue;
        pthread_t t;
        if (pthread_create(&t, &at, atender, (void *)(intptr_t)c)) close(c);
    }
    pthread_attr_destroy(&at);
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Encendido                                                           */
/* ------------------------------------------------------------------ */

/* La dirección del Kindle en la red Wi-Fi, o 0 */
static int la_ip(char *b, size_t n) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return 0;
    struct ifreq r;
    memset(&r, 0, sizeof r);
    snprintf(r.ifr_name, sizeof r.ifr_name, "wlan0");
    int ok = !ioctl(s, SIOCGIFADDR, &r);
    close(s);
    if (!ok) return 0;
    struct in_addr a = ((struct sockaddr_in *)&r.ifr_addr)->sin_addr;
    if (!a.s_addr) return 0;
    inet_ntop(AF_INET, &a, b, (socklen_t)n);
    return 1;
}

static void cortafuegos(char accion) {
    char c[300];
    snprintf(c, sizeof c, "iptables -%c INPUT -p tcp --dport %d -m conntrack --ctstate NEW,ESTABLISHED -j ACCEPT 2>/dev/null;"
             "iptables -%c OUTPUT -p tcp --sport %d -m conntrack --ctstate ESTABLISHED -j ACCEPT 2>/dev/null",
             accion, puerto, accion, puerto);
    if (system(c)) {}
}

static void al_azar(unsigned char *b, size_t n) {
    int f = open("/dev/urandom", O_RDONLY);
    if (f < 0 || read(f, b, n) != (ssize_t)n) {
        for (size_t i = 0; i < n; i++) b[i] = (unsigned char)(rand() ^ time(NULL));
    }
    if (f >= 0) close(f);
}

/* Borra lo que quedó de subidas cortadas (*.subiendo) */
static void limpiar(void) {
    DIR *d = opendir(carpeta);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t k = strlen(e->d_name);
        if (k > 9 && !strcmp(e->d_name + k - 9, ".subiendo")) {
            char r[1600];
            snprintf(r, sizeof r, "%s/%s", carpeta, e->d_name);
            unlink(r);
        }
    }
    closedir(d);
}

static void apagar(void) {
    if (apagado) return;
    apagado = 1;
    pthread_join(hilo, NULL);
    close(srv);
    srv = -1;
    cortafuegos('D');
}

static void nuevo_codigo(void) {
    unsigned char r[2];
    al_azar(r, sizeof r);
    pthread_mutex_lock(&m);
    snprintf(pin, sizeof pin, "%04u", (unsigned)((r[0] << 8 | r[1]) % 10000));
    clave[0] = 0;   /* la sesión que hubiera queda cerrada */
    pthread_mutex_unlock(&m);
}

static const char *encender(void) {
    static int una_vez;
    if (!una_vez) { una_vez = 1; signal(SIGPIPE, SIG_IGN); atexit(apagar); }
    nuevo_codigo();
    if (!pagina) pagina = leer_archivo("kap_wifi.html", &n_pagina);
    limpiar();
    srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) return "no socket";
    int si = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &si, sizeof si);
    puerto = 0;
    for (size_t i = 0; i < sizeof PUERTOS / sizeof *PUERTOS; i++) {
        struct sockaddr_in a = {0};
        a.sin_family = AF_INET;
        a.sin_port = htons((uint16_t)PUERTOS[i]);
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (!bind(srv, (struct sockaddr *)&a, sizeof a)) { puerto = PUERTOS[i]; break; }
    }
    if (!puerto || listen(srv, 8)) { close(srv); srv = -1; return "all ports are busy"; }
    apagado = 0;
    if (pthread_create(&hilo, NULL, escuchar, NULL)) { apagado = 1; close(srv); srv = -1; return "no thread"; }
    cortafuegos('A');
    /* (el Kindle no se duerme: el lanzador ya pone preventScreenSaver mientras la app está abierta) */
    return NULL;
}

/* ------------------------------------------------------------------ */
/* La pantalla                                                         */
/* ------------------------------------------------------------------ */

static lv_obj_t *pantalla, *e_act[MAX_ACTIVIDAD], *e_nada, *e_pin, *e_qr;
static char url_base[100], pin_pintado[5];

static void pintar_pin(void) {
    char p[16], q[160];
    pthread_mutex_lock(&m);
    memcpy(pin_pintado, pin, sizeof pin_pintado);
    pthread_mutex_unlock(&m);
    snprintf(p, sizeof p, "%c %c %c %c", pin_pintado[0], pin_pintado[1], pin_pintado[2], pin_pintado[3]);
    poner_texto(e_pin, p);
    snprintf(q, sizeof q, "%s/entrar?pin=%s", url_base, pin_pintado);
    lv_qrcode_update(e_qr, q, (uint32_t)strlen(q));
}

/* Cierra la sesión de todos los navegadores: clave y código nuevos */
static lv_obj_t *e_fuera;
static lv_timer_t *t_fuera;

static void fuera_volver(lv_timer_t *t) {
    (void)t;
    t_fuera = NULL;
    if (e_fuera) poner_texto(e_fuera, "Sign out all browsers");
}

static void al_cerrar_sesion(lv_event_t *e) {
    (void)e;
    if (!t_fuera) {   /* primer toque: pedir otro (un toque fantasma no cambia el código) */
        poner_texto(e_fuera, "Tap again to sign out");
        t_fuera = lv_timer_create(fuera_volver, 3000, NULL);
        lv_timer_set_repeat_count(t_fuera, 1);
        return;
    }
    lv_timer_delete(t_fuera);
    t_fuera = NULL;
    poner_texto(e_fuera, "Sign out all browsers");
    nuevo_codigo();
    pintar_pin();
    evento("Browsers signed out · new code", NULL);
}
static int cambios_pintados;

static void al_atras(lv_event_t *e) {
    (void)e;
    apagar();
    if (t_fuera) { lv_timer_delete(t_fuera); t_fuera = NULL; }
    e_fuera = NULL;
    if (pantalla) { lv_obj_delete_async(pantalla); pantalla = NULL; }
    refrescar_pestana();
    kp_limpiar();
}

static lv_obj_t *centrado(lv_obj_t *p, const lv_font_t *f, lv_color_t c, const char *t, int y, int w) {
    /* (no llamar «ancho» a w: es la variable que usa U()) */
    lv_obj_t *l = texto(p, f, c, t);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(l, U(w));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, U((1072 - w) / 2), U(y));
    return l;
}

static void copiar_estado(void) {
    pthread_mutex_lock(&m);
    snprintf(carpeta, sizeof carpeta, "%s", *st.folder ? st.folder : "/mnt/us/music");
    snprintf(en_uso, sizeof en_uso, "%s", st.radio ? "" : st.path);
    pthread_mutex_unlock(&m);
}

void wifi_abrir(void) {
    if (pantalla) return;
    copiar_estado();
    pthread_mutex_lock(&m);
    n_actividad = cambios = cambio_lista = 0;
    pthread_mutex_unlock(&m);
    cambios_pintados = 0;
    char ip[64];
    int hay_ip = la_ip(ip, sizeof ip);
    const char *error = hay_ip ? encender() : NULL;

    kp_limpiar();
    e_qr = e_pin = NULL;
    pantalla = caja(lv_layer_top(), 0, 84, 1072, 1448 - 84);
    lv_obj_set_clickable(pantalla, true);
    lv_obj_set_style_bg_opa(pantalla, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(pantalla, BLANCO, 0);
    lv_obj_t *atras = boton(pantalla, 16, 12, 200, 88, -1, BLANCO, al_atras, NULL);
    lv_obj_t *a = texto(atras, letra_inter(1, 32), NEGRO, "‹  Back");
    lv_obj_align(a, LV_ALIGN_LEFT_MID, U(24), 0);
    lv_obj_t *tt = texto(pantalla, letra_inter(2, 36), NEGRO, "Songs over Wi-Fi");
    lv_obj_align(tt, LV_ALIGN_TOP_MID, 0, U(34));
    lv_obj_t *raya = caja(pantalla, 0, 112, 1072, 2);
    lv_obj_set_style_bg_opa(raya, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(raya, GRIS_CLARO, 0);

    const lv_font_t *f_txt = letra_inter(0, 30), *f_cab = letra_inter(2, 22);
    if (!hay_ip || error) {
        char b[300];
        if (error) snprintf(b, sizeof b, tr("Could not start the server: %s"), error);
        else snprintf(b, sizeof b, "%s", tr("No Wi-Fi connection. Connect to a network in the Kindle settings and open this screen again."));
        centrado(pantalla, f_txt, NEGRO, b, 420, 900);
    } else {
        centrado(pantalla, f_txt, GRIS_TEXTO, "In the browser of a phone or computer on the same Wi-Fi network, open:",
                 158, 900);
        char *url = url_base;
        snprintf(url_base, sizeof url_base, "http://%s:%d", ip, puerto);
        lv_obj_t *pild = lv_obj_create(pantalla);
        lv_obj_remove_style_all(pild);
        lv_obj_set_size(pild, LV_SIZE_CONTENT, U(116));
        lv_obj_set_style_pad_hor(pild, U(48), 0);
        lv_obj_set_style_radius(pild, U(58), 0);
        lv_obj_set_style_bg_opa(pild, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(pild, NEGRO, 0);
        lv_obj_t *u = texto(pild, letra_inter(1, 46), BLANCO, url);
        lv_obj_align(u, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_align(pild, LV_ALIGN_TOP_MID, 0, U(258));
        lv_obj_t *l = centrado(pantalla, f_cab, GRIS_TEXTO, "ACCESS CODE", 446, 480);
        lv_obj_set_x(l, U(96));
        e_pin = centrado(pantalla, letra_inter(2, 80), NEGRO, "", 478, 480);
        lv_obj_set_x(e_pin, U(96));
        l = centrado(pantalla, letra_inter(0, 26), GRIS_TEXTO, "or scan the QR code to sign in", 600, 480);
        lv_obj_set_x(l, U(96));
        e_qr = lv_qrcode_create(pantalla);
        lv_qrcode_set_size(e_qr, U(240));
        lv_qrcode_set_dark_color(e_qr, NEGRO);
        lv_qrcode_set_light_color(e_qr, BLANCO);
        lv_obj_set_pos(e_qr, U(616), U(418));
        pintar_pin();
        centrado(pantalla, letra_inter(0, 26), GRIS_TEXTO,
                 "There you can upload MP3 songs and delete the ones you don't need (possible duplicates are marked).",
                 702, 900);
        lv_obj_t *tar = caja(pantalla, 48, 810, 976, 300);
        lv_obj_set_style_radius(tar, U(32), 0);
        lv_obj_set_style_bg_opa(tar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(tar, GRIS_CLARO, 0);
        lv_obj_t *c = texto(tar, f_cab, GRIS_TEXTO, "ACTIVITY");
        lv_obj_set_pos(c, U(36), U(26));
        e_nada = texto(tar, letra_inter(0, 28), GRIS_TEXTO, "Nothing yet");
        lv_obj_set_pos(e_nada, U(36), U(72));
        for (int i = 0; i < MAX_ACTIVIDAD; i++) {
            e_act[i] = texto(tar, letra_inter(0, 28), NEGRO, "");
            lv_label_set_long_mode(e_act[i], LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_size(e_act[i], U(976 - 72), U(40));
            lv_obj_set_pos(e_act[i], U(36), U(72 + i * 44));
        }
        lv_obj_t *fuera = boton(pantalla, 336, 1154, 400, 88, -1, BLANCO, al_cerrar_sesion, NULL);
        lv_obj_set_style_border_width(fuera, U(3), 0);
        lv_obj_set_style_border_color(fuera, GRIS_BORDE, 0);
        e_fuera = texto(fuera, letra_inter(1, 28), NEGRO, "Sign out all browsers");
        lv_obj_center(e_fuera);
    }
    centrado(pantalla, letra_inter(0, 24), GRIS_TEXTO, "The music keeps playing · ‹ Back turns the server off",
             1286, 1000);
}

/* Cada segundo: lo que la página necesita saber, que no se apague, y lo que va pasando */
void wifi_tick(void) {
    if (!pantalla || apagado) return;
    copiar_estado();
    pthread_mutex_lock(&m);
    int se_fue = *clave && time(NULL) - visto > SESION_VIVA;
    pthread_mutex_unlock(&m);
    if (se_fue) {
        nuevo_codigo();
        evento("The browser went away · new code", NULL);
    }
    pthread_mutex_lock(&m);
    int otro = strcmp(pin, pin_pintado) != 0;
    pthread_mutex_unlock(&m);
    if (otro && e_pin) pintar_pin();
    lv_display_trigger_activity(lv_display_get_default());   /* (la app se cierra sola tras 15 min sin tocar) */
    pthread_mutex_lock(&m);
    int c = cambios, lst = cambio_lista, n = n_actividad;
    char t[MAX_ACTIVIDAD][320];
    memcpy(t, actividad, sizeof t);
    cambio_lista = 0;
    pthread_mutex_unlock(&m);
    if (c == cambios_pintados) return;
    cambios_pintados = c;
    lv_obj_set_hidden(e_nada, n > 0);
    for (int i = 0; i < MAX_ACTIVIDAD; i++) poner_texto(e_act[i], i < n ? t[i] : "");
    if (lst) {
        char r[64];
        kapd_orden("refresh", r, sizeof r);   /* que kapd relea la carpeta */
    }
}
