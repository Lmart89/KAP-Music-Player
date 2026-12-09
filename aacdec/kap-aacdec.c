/*
 * kap-aacdec: decodifica AAC en ADTS (la radio por internet) a PCM crudo s16le estéreo por stdout.
 * Lo usa la radio del PW4:  curl … | kap-aacdec -H -V vol | { read HZ CH; gst-launch … mixersink; }
 *
 * Uso:
 *   kap-aacdec [-H] [-V archivo_volumen] [archivo.aac]     (sin archivo: lee stdin)
 *
 * -H: antes del PCM escribe una línea de texto "frecuencia canales\n" (la del primer bloque
 *     decodificado: con HE-AAC es la frecuencia ya doblada por SBR). Así el script sabe con qué
 *     formato abrir el reproductor antes de que llegue el sonido.
 * -V: archivo con un número de 0 a 100 (volumen), releído cada ~0,3 s (como kap-mp3dec).
 *
 * La salida es siempre estéreo: el mono se duplica y lo de más canales lo mezcla FAAD2.
 * Si llega un bloque dañado (la red) se busca la siguiente cabecera ADTS y se sigue.
 *
 * Decodificador: FAAD2 2.11.4 (GPL v2 o posterior), https://github.com/knik0/faad2
 * Code from FAAD2 is copyright (c) Nero AG, www.nero.com
 */
#include "neaacdec.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUF_SIZE (64 * 1024)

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

/* Ganancia en 1/65536 a partir del volumen 0..100 (curva cuadrática, como kap-mp3dec). */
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

/* Búfer de entrada: los bytes válidos van de pos a len. */
static unsigned char in[BUF_SIZE];
static size_t pos = 0, len = 0;
static int eof = 0;

/* Rellena el búfer hasta tener al menos `need` bytes (o hasta el final de la entrada). */
static void fill(int fd, size_t need)
{
    if (pos > 0 && (len - pos) < need) {
        memmove(in, in + pos, len - pos);
        len -= pos;
        pos = 0;
    }
    while (!eof && (len - pos) < need && len < BUF_SIZE) {
        ssize_t n = read(fd, in + len, BUF_SIZE - len);
        if (n < 0) {
            if (errno == EINTR) continue;
            eof = 1;
        } else if (n == 0) {
            eof = 1;
        } else {
            len += (size_t)n;
        }
    }
}

/* Largo del bloque ADTS en p (0 si no es una cabecera válida). */
static size_t adts_frame_len(const unsigned char *p)
{
    if (p[0] != 0xFF || (p[1] & 0xF6) != 0xF0) return 0;     /* sincronía + capa 0 */
    if (((p[2] >> 2) & 0x0F) > 12) return 0;                 /* índice de frecuencia */
    size_t l = ((size_t)(p[3] & 0x03) << 11) | ((size_t)p[4] << 3) | ((size_t)p[5] >> 5);
    return l >= 7 ? l : 0;
}

/* Avanza hasta la próxima cabecera ADTS creíble: la de aquí y la siguiente tienen que encajar. */
static int resync(int fd)
{
    for (;;) {
        fill(fd, 8192);
        while (len - pos >= 7) {
            size_t l = adts_frame_len(in + pos);
            if (l) {
                fill(fd, l + 7);
                if (len - pos < l + 7) return eof ? (len - pos >= l) : 1;
                if (adts_frame_len(in + pos + l)) return 1;
            }
            pos++;
        }
        if (eof) return 0;
    }
}

int main(int argc, char **argv)
{
    int header = 0;
    const char *vol_path = NULL;
    const char *path = NULL;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-H")) header = 1;
        else if (!strcmp(argv[i], "-V") && i + 1 < argc) vol_path = argv[++i];
        else if (argv[i][0] == '-' && argv[i][1]) {
            fprintf(stderr, "uso: kap-aacdec [-H] [-V archivo_volumen] [archivo.aac]\n");
            return 2;
        } else path = argv[i];
    }
    int fd = 0;
    if (path && (fd = open(path, O_RDONLY)) < 0) {
        fprintf(stderr, "kap-aacdec: no pude abrir %s\n", path);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);

    if (!resync(fd)) { fprintf(stderr, "kap-aacdec: no hay AAC (ADTS) en la entrada\n"); return 1; }

    NeAACDecHandle h = NeAACDecOpen();
    NeAACDecConfigurationPtr cfg = NeAACDecGetCurrentConfiguration(h);
    cfg->outputFormat = FAAD_FMT_16BIT;
    cfg->downMatrix = 1;              /* 5.1 → estéreo */
    cfg->dontUpSampleImplicitSBR = 0; /* HE-AAC: salida a la frecuencia completa */
    NeAACDecSetConfiguration(h, cfg);

    unsigned long hz = 0;
    unsigned char ch = 0;
    if (NeAACDecInit(h, in + pos, (unsigned long)(len - pos), &hz, &ch) < 0) {
        fprintf(stderr, "kap-aacdec: FAAD2 no reconoce el formato\n");
        NeAACDecClose(h);
        return 1;
    }

    static short est[4096 * 2];       /* un bloque en estéreo (con SBR, 2048 muestras por canal) */
    int gain = 65536;
    unsigned long long since_check = (unsigned long long)-1;
    int header_written = !header;
    int errores = 0;
    int rc = 0;

    for (;;) {
        fill(fd, 8192);
        if (len - pos < 7) break;
        size_t l = adts_frame_len(in + pos);
        if (!l) { if (!resync(fd)) break; continue; }
        if (len - pos < l) { fill(fd, l); if (len - pos < l) break; }

        NeAACDecFrameInfo fi;
        short *pcm = (short *)NeAACDecDecode(h, &fi, in + pos, (unsigned long)(len - pos));
        if (fi.error) {
            /* bloque dañado: se salta y se busca la siguiente cabecera */
            if (++errores <= 5 || errores % 100 == 0)
                fprintf(stderr, "kap-aacdec: %s\n", NeAACDecGetErrorMessage(fi.error));
            pos++;
            if (!resync(fd)) break;
            continue;
        }
        pos += fi.bytesconsumed ? fi.bytesconsumed : l;
        if (!pcm || fi.samples == 0 || fi.channels == 0) continue;

        if (!header_written) {
            char linea[48];
            int n = snprintf(linea, sizeof(linea), "%lu 2\n", fi.samplerate);
            if (write_all(1, linea, (size_t)n)) { rc = 0; break; }
            header_written = 1;
        }
        size_t frames = fi.samples / fi.channels;
        if (frames > 4096) frames = 4096;
        for (size_t i = 0; i < frames; i++) {
            short l0 = pcm[i * fi.channels];
            short r0 = fi.channels > 1 ? pcm[i * fi.channels + 1] : l0;
            est[2 * i] = l0;
            est[2 * i + 1] = r0;
        }
        if (vol_path) {
            if (since_check >= (unsigned long long)fi.samplerate * 3 / 10) {
                gain = read_gain(vol_path, gain);
                since_check = 0;
            }
            since_check += frames;
            if (gain < 65536)
                for (size_t i = 0; i < frames * 2; i++) est[i] = (short)(((int)est[i] * gain) >> 16);
        }
        if (write_all(1, est, frames * 2 * sizeof(short))) break;
    }
    NeAACDecClose(h);
    if (fd > 0) close(fd);
    return rc;
}
