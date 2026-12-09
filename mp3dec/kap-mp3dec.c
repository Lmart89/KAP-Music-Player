/*
 * kap-mp3dec: decodifica un MP3 a PCM crudo (s16le, intercalado) por stdout.
 * Lo usa el reproductor del PW4: kap-mp3dec archivo.mp3 | gst-launch ... ! mixersink
 *
 * Uso:
 *   kap-mp3dec -i archivo.mp3          imprime "frecuencia canales duracion_ms kbps"
 *   kap-mp3dec [-s ms] [-V archivo_volumen] archivo.mp3
 *                                      PCM por stdout, empezando en el milisegundo ms
 *
 * -V: archivo con un número de 0 a 100 (volumen). Se relee cada ~0,3 s, así la app cambia el
 * volumen sin cortar el sonido. Hace falta porque con Bluetooth el mezclador de Amazon ignora su
 * propiedad speakerVolume (se queda en 80).
 *
 * Decodificador: minimp3 (CC0), https://github.com/lieff/minimp3
 */
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#include "minimp3_ex.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int write_all(int fd, const void *buf, size_t len)
{
    const char *p = (const char *)buf;
    while (len > 0) {
        ssize_t n = write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;               /* EPIPE: el reproductor se cerró */
        }
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static void usage(void)
{
    fprintf(stderr, "uso: kap-mp3dec [-i] [-s ms] [-V archivo_volumen] archivo.mp3\n");
}

/* Ganancia en 1/65536 a partir del volumen 0..100 (curva cuadrática: más natural al oído). */
static int read_gain(const char *vol_path, int current)
{
    FILE *f = fopen(vol_path, "r");
    if (!f) return current;
    int v = -1;
    if (fscanf(f, "%d", &v) != 1) v = -1;
    fclose(f);
    if (v < 0) return current;
    if (v > 100) v = 100;
    return (v * v * 65536) / 10000;
}

static void apply_gain(mp3d_sample_t *buf, size_t n, int gain)
{
    if (gain >= 65536) return;
    for (size_t i = 0; i < n; i++)
        buf[i] = (mp3d_sample_t)(((int)buf[i] * gain) >> 16);
}

int main(int argc, char **argv)
{
    int info_only = 0;
    unsigned long long start_ms = 0;
    const char *path = NULL;
    const char *vol_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-i")) info_only = 1;
        else if (!strcmp(argv[i], "-V") && i + 1 < argc) vol_path = argv[++i];
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) start_ms = strtoull(argv[++i], NULL, 10);
        else if (argv[i][0] == '-' && argv[i][1]) { usage(); return 2; }
        else path = argv[i];
    }
    if (!path) { usage(); return 2; }

    signal(SIGPIPE, SIG_IGN);

    static mp3dec_ex_t dec;
    if (mp3dec_ex_open(&dec, path, MP3D_SEEK_TO_SAMPLE)) {
        fprintf(stderr, "kap-mp3dec: no pude abrir %s\n", path);
        return 1;
    }
    if (!dec.info.hz || !dec.info.channels) {
        fprintf(stderr, "kap-mp3dec: %s no parece un MP3\n", path);
        mp3dec_ex_close(&dec);
        return 1;
    }

    int hz = dec.info.hz, ch = dec.info.channels;
    unsigned long long frames = dec.samples / (unsigned long long)ch;

    if (info_only) {
        printf("%d %d %llu %d\n", hz, ch, frames * 1000ULL / (unsigned long long)hz, dec.info.bitrate_kbps);
        mp3dec_ex_close(&dec);
        return 0;
    }

    if (start_ms) {
        uint64_t pos = (uint64_t)(start_ms * (unsigned long long)hz / 1000ULL) * (uint64_t)ch;
        if (pos >= dec.samples) { mp3dec_ex_close(&dec); return 0; }
        if (mp3dec_ex_seek(&dec, pos)) {
            fprintf(stderr, "kap-mp3dec: no pude saltar a %llu ms\n", start_ms);
            mp3dec_ex_close(&dec);
            return 1;
        }
    }

    static mp3d_sample_t buf[MINIMP3_MAX_SAMPLES_PER_FRAME * 8];
    int rc = 0;
    int gain = 65536;
    unsigned long long since_check = (unsigned long long)-1; /* fuerza leer el volumen al empezar */
    for (;;) {
        size_t n = mp3dec_ex_read(&dec, buf, sizeof(buf) / sizeof(buf[0]));
        if (n == 0) {
            if (dec.last_error) { fprintf(stderr, "kap-mp3dec: error %d al decodificar\n", dec.last_error); rc = 1; }
            break;
        }
        if (vol_path) {
            /* cada ~0,3 s de audio */
            if (since_check >= (unsigned long long)hz * (unsigned long long)ch * 3 / 10) {
                gain = read_gain(vol_path, gain);
                since_check = 0;
            }
            since_check += n;
            apply_gain(buf, n, gain);
        }
        if (write_all(1, buf, n * sizeof(mp3d_sample_t))) break;
    }
    mp3dec_ex_close(&dec);
    return rc;
}
