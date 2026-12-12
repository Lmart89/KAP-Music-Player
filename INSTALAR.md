# KAP (Kindle Audio Player): instalación

KAP reproduce MP3 y radio por internet en el Kindle, por **Bluetooth** (auriculares o parlante).
Funciona en segundo plano: la música sigue con la pantalla apagada y se maneja desde el menú
desplegable del Kindle, desde la app KAP o con los botones del auricular o el parlante.

Probado en un **Kindle Paperwhite 4 (10.ª gen.), firmware 5.18.1.1.1**, con jailbreak.

(English guide: `INSTALL.md`.)

## Qué trae

| Parte | Qué es | Dónde queda en el Kindle |
|---|---|---|
| **kapd** | El servicio de música (sin pantalla): cola, aleatorio, repetir, temporizador, radio, última canción, botones Bluetooth, música con la pantalla apagada. Arranca solo al encender. | `/mnt/us/kap/bin/kapd` (corre como `/var/tmp/kapd.bin`) |
| **KAP en el menú desplegable** | Al bajar el menú del Kindle: los 5 iconos en una fila y debajo la canción, el progreso, ⏮ ⏯ ⏭ y el volumen. | `/mnt/us/kap/bin/kap-menu` y `kap-menu.sh` |
| **KAP** (app completa) | Biblioteca de música, reproductor, radio, canciones por Wi-Fi, Bluetooth, temporizador. Usa el KOReader instalado (sin modificarlo). | `app/`, `kap.sh`, `documents/KAP.sh` |
| Decodificadores | MP3 (minimp3) y AAC para la radio (FAAD2). | `bin/kap-mp3dec`, `bin/kap-aacdec`, `bin/kap-play.sh`, `bin/kap-radio.sh` |
| Arranque | Tarea de upstart que lanza kapd al encender. | `/etc/upstart/kapd.conf` (copia de `sistema/kapd.conf`) |
| Instalador | Revisa, instala, actualiza o quita. | `instalar.sh`, `documents/KAP Installer.sh` |

## Requisitos

- **Kindle con jailbreak**, firmware 5.x de procesador ARMv7 hard-float. Probado solo en el PW4
  5.18.1.1.1. KAP en el menú desplegable está hecho para la pantalla del PW4 (1072×1448): en otro
  modelo no se pinta (el resto de KAP sí funciona).
- Que la biblioteca abra los lanzadores `.sh` de `/mnt/us/documents` (*scriptlets*). El PW4 de
  prueba ya los abre (KOReader.sh, jobman.sh…).
- **KOReader en `/mnt/us/koreader`**, solo para la app completa (`KAP.sh`). Probado con
  KOReader v2026.07.1. kapd y el menú desplegable no lo necesitan.
- Un auricular o parlante **Bluetooth emparejado** en *Configuración → Bluetooth* del Kindle (el
  PW4 no tiene parlante ni salida por cable). Sin un aparato conectado KAP no suena: queda en
  pausa y avisa «Conecta auriculares Bluetooth para reproducir música.» (en el menú desplegable
  y en la app). Si el Bluetooth se corta mientras suena, pausa al momento; al reconectar, ▶.
- MP3 en `/mnt/us/music` (la carpeta `music` de la unidad USB; se puede cambiar dentro de KAP).
- Opcional, para instalar o revisar por Wi-Fi: SSH (jobman en modo Wi-Fi).

## Idioma

KAP está en **inglés** y **español**. Por defecto sigue el idioma del Kindle; en la app,
**Más → Idioma** deja elegir *Automático*, *English* o *Español*. Se guarda en `/mnt/us/kap/lang`
(`auto`, `en` o `es`) y el menú desplegable lo toma la próxima vez que se abre. Los 5 iconos del
Kindle en el menú desplegable siguen siempre el idioma del Kindle.

## Instalar

### 1. Armar el paquete (en el PC)

```
python -X utf8 empaquetar.py
```

Crea `salida/KAP-<fecha>.zip` con la misma estructura que la unidad del Kindle:

```
kap/          → va a la raíz de la unidad  (= /mnt/us/kap)
documents/    → su contenido va a la carpeta documents
INSTALAR.md   esta guía (INSTALL.md en inglés)
MD5SUMS       sumas de control de todo
```

### 2. Copiar al Kindle (USB)

1. Conectar el Kindle por USB. Aparece la unidad «Kindle».
2. Copiar la carpeta **`kap`** a la raíz de la unidad. Si ya existía, reemplazar los archivos
   (los ajustes y el estado de KAP no van en el paquete, así que se conservan).
3. Copiar **`KAP.sh`** y **`KAP Installer.sh`** dentro de la carpeta
   **`documents`** de la unidad.
4. Poner los MP3 en la carpeta **`music`** (créala si no está).
5. Expulsar la unidad y desconectar el cable.

### 3. Instalar (en el Kindle)

En la biblioteca, tocar **«KAP Installer»**. La pantalla dice «Instalando KAP...» y, a los pocos
segundos, «KAP instalado.» o «KAP: hubo errores.», y vuelve al inicio (en inglés si el Kindle
está en inglés). El registro va en inglés. El detalle de todo lo que
se revisó y se hizo queda en `kap/instalar.log` (se puede abrir por USB).

**O por SSH:**

```
sh /mnt/us/kap/instalar.sh
```

Qué hace `instalar.sh`, en orden (se puede correr las veces que haga falta):

1. **Revisa el Kindle:** procesador ARMv7, firmware, que estén `lipc-*`, `gst-launch-0.10` con
   `mixersink` (el camino del audio Bluetooth) y `dbus-send`; la pantalla (para el menú) y
   KOReader (para la app completa). Lo que falte para el menú o la app completa es solo un aviso.
2. **Revisa los archivos de KAP** y deja ejecutables los programas y los `.sh`.
3. Crea `/mnt/us/music` si no existe.
4. **Instala `/etc/upstart/kapd.conf`** para que kapd arranque al encender (con `mntroot rw` y
   luego `ro`). Es el único archivo que se toca fuera de `/mnt/us`. Si ya está igual, no lo toca.
5. **Arranca kapd y kap-menu.** Si ya corrían con otra versión, los reinicia (la música queda en
   pausa en el mismo punto). Si no cambió nada, no los toca.

Si hay errores no se instala nada y se dice por qué.

### 4. Comprobar

- Bajar el **menú desplegable**: en ~0,3 s aparece KAP debajo de la fila de iconos.
- Tocar ⏯: suena por el Bluetooth (el botón se marca al tocarlo).
- `sh /mnt/us/kap/instalar.sh --revisar` (o `--check`) revisa todo sin cambiar nada.
- **Reiniciar el Kindle** y bajar el menú: KAP tiene que aparecer sin hacer nada más.
- Opcional, que los archivos llegaron bien: copiar `MD5SUMS` a la raíz de la unidad y, por SSH,
  `cd /mnt/us && md5sum -c MD5SUMS`.

## Actualizar

**Por Wi-Fi (desde la versión 2026.12.13):** con el Wi-Fi encendido, toca **«KAP Installer»**.
Pregunta a GitHub cuál es la última versión y, si es más nueva que la instalada (`kap/VERSION`), la
descarga con `curl`, comprueba cada archivo con su `MD5SUMS` y la instala. En KAP Native lo mismo
está en **Más → Acerca de KAP → Buscar actualizaciones**; la app se vuelve a abrir sola al terminar.

- Solo se actualiza lo que ya tienes: KAP Native solo si existe `kap/native`, la app de KOReader
  solo si existe `kap/app`. Tus emisoras, listas, idioma, logos y ajustes, y el lanzador `KAP.sh`,
  no se tocan nunca.
- Los archivos que reemplaza se guardan antes en `kap/anterior.tgz`.
- Sin internet, «KAP Installer» solo instala con los archivos que ya están en el Kindle, como antes.
- Registro: `kap/actualizar.log`. Por SSH: `sh /mnt/us/kap/actualizar.sh --check` (solo mirar) o
  `sh /mnt/us/kap/actualizar.sh` (actualizar).

**Por USB:** lo mismo que instalar: copiar el paquete nuevo encima (pasos 2 y 3) y tocar
«KAP Installer». Reinicia solo lo que cambió.

Por SSH, para cambiar un solo programa: copiarlo a `/mnt/us/kap/bin/` y correr
`sh /mnt/us/kap/instalar.sh`. (Con la app KAP abierta, KAP vuelve a lanzar kapd en cuanto se
cierra: por eso hay que poner el binario nuevo **antes** de reiniciarlo, que es lo que hace el
instalador.)

## Quitar

```
sh /mnt/us/kap/instalar.sh --quitar
```

(`--remove` hace lo mismo.)

Detiene kapd y kap-menu, devuelve los toques al Kindle y borra `/etc/upstart/kapd.conf`. Los
archivos quedan: borrar por USB la carpeta `kap` y, en `documents`, `KAP.sh` y
`KAP Installer.sh` (y sus carpetas `.sdr`). La música no se toca.

## Uso

- **Menú desplegable:** ⏮ ⏯ ⏭, tocar la barra de progreso para saltar, volumen con − / + o
  tocando la barra. Los 5 iconos hacen lo de siempre. Deslizar hacia arriba o tocar la flecha
  cierra el menú.
- **KAP** (biblioteca): la app completa, con las pestañas *Sonando*, *Canciones*, *Radio* y *Más*.
  «Salir de KAP» no corta la música.
- **Pestaña Canciones:** *Todas* (la carpeta `music` y sus subcarpetas), *Álbumes* (cada carpeta
  con MP3) y *Listas*. Tocar una canción la pone dentro de esa vista; *Reproducir* y *Aleatorio*
  ponen la vista entera. En una lista, *Editar* añade canciones (*Añadir canciones*), las mueve
  (↑ ↓), las quita (✕), renombra o elimina la lista. Mantener el dedo sobre una canción o un álbum
  lo añade a una lista.
- **Portadas:** *Más → Portadas* muestra la portada en el reproductor y los álbumes en miniaturas.
  KAP lee la imagen que trae el MP3 (ID3) o un `cover.jpg`, `folder.jpg` o `front.jpg` (o `.png`)
  en la carpeta del álbum, y guarda una copia pequeña en `kap/cache/portadas`.
- **Emisoras:** en la pestaña Radio, **Editar** muestra tus emisoras (tocar una la pone; *Quitar*
  la saca), las sugeridas por grupos (*+ Añadir*) y *Añadir tu propia emisora…* (un nombre y la
  dirección de una transmisión AAC o HE-AAC; KAP la pone enseguida para probarla).
- **Botones del auricular o el parlante:** reproducir, pausa, siguiente, anterior.
- **Pantalla apagada:** la música sigue (kapd le pide al Kindle que espere, como el reproductor de
  Amazon). En pausa, el Kindle se suspende como siempre. **Batería:** mientras suena, el Kindle
  no se duerme y el audio Bluetooth gasta energía todo el tiempo, así que la batería baja mucho
  más rápido que leyendo (una baja clara tras una hora de música es normal). Pausa al terminar
  o usa el temporizador.
- **Modo USB:** al conectar el cable, kapd pausa y suelta los MP3; al desconectar, vuelve a leer
  la carpeta.

## Archivos y registros en el Kindle

| Archivo | Qué es |
|---|---|
| `/mnt/us/kap/kapd.estado` | Ajustes y última canción de kapd (se conserva al actualizar). |
| `/mnt/us/kap/emisoras.txt` | Tus emisoras (`nombre|descripción|url`); se editan en Radio → Editar y se conservan al actualizar. |
| `/mnt/us/kap/emisoras-sugeridas.txt` | Las emisoras sugeridas (probadas en el PW4). |
| `/mnt/us/kap/lang` | Idioma de KAP: `auto`, `en` o `es` (se conserva al actualizar). |
| `/mnt/us/kap/listas/` | Tus listas de reproducción (`.m3u`, una canción por línea, relativa a la carpeta de música); se conservan al actualizar. |
| `/mnt/us/kap/cache/portadas/` | Portadas ya preparadas (se pueden borrar; KAP las vuelve a hacer). |
| `/mnt/us/kap/settings.reader.lua` | Ajustes de la app completa. |
| `/mnt/us/kap/kapd.log` | Registro de kapd (se vacía al pasar de 200 KB). |
| `/var/tmp/kap-menu.log` | Registro de kap-menu (en memoria: se pierde al reiniciar). |
| `/mnt/us/kap/arranque.log`, `crash.log` | Arranque y errores de la app completa. |
| `/mnt/us/kap/instalar.log` | Lo que hizo el último `instalar.sh`. |
| `/var/tmp/kapd.sock` | Socket de kapd: `/var/tmp/kapd.bin -c status` (o `toggle`, `next`, `prev`, `vol 50`, `seek 30`, `quit`…). |

## Si algo falla

- **El Kindle no responde a ningún toque.** Si kap-menu se cortó mal, winmgr puede seguir
  comiéndose los toques: por SSH, `lipc-set-prop com.lab126.winmgr eatTapMode 0`. Si en
  `/var/log/messages` cada toque dice `tapOffModal … media-player-bar`, es la barra invisible del
  reproductor de Amazon: `restart pillow` (no cambia archivos). Si nada sirve: reiniciar
  (mantener el botón de encendido ~40 s).
- **KAP no aparece en el menú.** ¿Corre? `pidof kap-menu.bin kapd.bin`. Mirar
  `/var/tmp/kap-menu.log`. Lanzarlo a mano: `/mnt/us/kap/kap-menu.sh &`. Tras 5 caídas seguidas
  el envoltorio deja de insistir (queda escrito en el registro).
- **No suena.** Si sale el aviso de conectar auriculares, no hay un aparato Bluetooth conectado
  (el icono de Bluetooth del menú muestra el nombre del dispositivo; `status` de kapd dice `bt 0`). `/var/tmp/kapd.bin -c status` y `kapd.log`. Un archivo que no es MP3 de verdad
  (p. ej. un M4A renombrado) se salta.
- **El menú se ve mezclado o tapado.** Cerrar y abrir el menú; si se repite, mandar una captura
  (`dd if=/dev/fb0 bs=1088 count=1448 > captura.raw`, 8 bits gris, 1088 de ancho, recortar a 1072)
  y `/var/tmp/kap-menu.log`.
- **Detener todo sin desinstalar:** `kill $(cat /var/tmp/kap-menu.pid); /var/tmp/kapd.bin -c quit`
  (vuelve a arrancar al reiniciar el Kindle).

## Compilar desde el código (en el PC con Windows)

Herramientas: **Zig 0.17** (en el PATH, en `~/tools/zig-*/` o su ruta en la variable `ZIG`), **Python 3 con
Pillow**, las fuentes Noto de `koreader_2510/fonts/noto`, **Git Bash** (para los `compilar.sh`)
y **LuaJIT** para las pruebas. Todo sale estático
(musl): no depende de las bibliotecas del Kindle.

| Parte | Código | Orden (desde la carpeta del proyecto) | Sale en |
|---|---|---|---|
| kapd | `nativo/kapd/kapd.c` | `python nativo/kapd/armar.py` | `kap/bin/kapd` |
| kap-menu | `nativo/kapmenu/kapmenu.c` | `python -X utf8 nativo/kapmenu/armar.py` | `kap/bin/kap-menu` |
| MP3 | `mp3dec/kap-mp3dec.c` (minimp3) | `sh mp3dec/compilar.sh` | `kap/bin/kap-mp3dec` |
| AAC (radio) | `aacdec/kap-aacdec.c` + `faad2/` | `sh aacdec/compilar.sh` | `kap/bin/kap-aacdec` |
| App completa | `kap/app/*.lua` | (Lua: no se compila) | — |
| Textos de la app | `kap/app/kap_es.lua` (inglés → español; en el código van en inglés) | (Lua) | — |
| Icono de KAP.sh | `logo/` | `python logo/icono_lanzador.py` | `documents/KAP.sh` |
| KAP Installer (icono y lanzador) | `logo/icono_instalador.py` | `python -X utf8 logo/icono_instalador.py` | `documents/KAP Installer.sh` |

`kap/` es exactamente el árbol que se instala en `/mnt/us/kap`.

**Pruebas:**

```
luajit pruebas/kap_prueba.lua        (en el PC)
luajit pruebas/kap_wifi_prueba.lua   (en el PC)
BSH_DIR=<carpeta temporal vacía> luajit pruebas/kap_listas_prueba.lua   (en el PC)
```

kapd se prueba **en el Kindle**, sin sonido y sin tocar la KAP que esté en marcha (decodificadores
falsos, su propio socket):

```
scp -O kap/bin/kapd nativo/kapd/pruebas/prueba.sh root@<ip>:/var/tmp/
ssh root@<ip> 'sh /var/tmp/prueba.sh /var/tmp/kapd'
```

kap-menu se revisa sin tocar la pantalla con `KAPMENU_VOLCAR=salida.raw kap-menu captura.raw`
(compone sobre una captura del menú abierto; `KAPMENU_IDIOMA=en` o `es` elige el idioma).

**Paquete:** `python -X utf8 empaquetar.py` (comprueba que no falte nada).

## Licencias

- Código de KAP: de este proyecto.
- **minimp3** (decodificador MP3): CC0 / dominio público (`mp3dec/LICENSE-minimp3`).
- **FAAD2 2.11.4** (decodificador AAC, dentro de `kap-aacdec`): GPL v2 o posterior
  (`aacdec/faad2/COPYING`). Al distribuir `kap-aacdec` hay que ofrecer su código fuente
  (`aacdec/`); el crédito está en «Acerca de KAP».
- **Inter** (letra de la app, `kap/app/fonts/`): SIL Open Font License 1.1.
- **Noto Sans** (letras del menú desplegable): SIL Open Font License 1.1.
- **KOReader** (AGPL v3): KAP lo usa ya instalado en el Kindle; no lo trae ni lo modifica.
