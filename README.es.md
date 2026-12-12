# KAP Music Player

**KAP** (Kindle Audio Player) reproduce MP3 y radio por internet en un Kindle con jailbreak, por
auriculares o parlantes **Bluetooth**. Funciona como un servicio en segundo plano: la música sigue
con la pantalla apagada y se maneja desde el **menú desplegable** del propio Kindle, desde la app
KAP o con los botones del auricular o el parlante.

*English: [README.md](README.md).* La app está en inglés y en español (sigue el idioma del
Kindle, o se elige en *Más → Idioma*).

<p align="center">
  <img src="capturas/menu.png" width="24%" alt="KAP en el menú desplegable del Kindle">
  <img src="capturas/reproductor.png" width="24%" alt="Reproductor">
  <img src="capturas/radio.png" width="24%" alt="Radio por internet">
  <img src="capturas/emisoras.png" width="24%" alt="Elegir emisoras de radio">
</p>

## Qué hace

- **Reproductor en el menú desplegable:** al bajar el menú del Kindle, KAP aparece debajo de los
  iconos de siempre: la canción, el progreso, ⏮ ⏯ ⏭ y el volumen.
- **Suena con la pantalla apagada.** Como el reproductor de audio del Kindle, mientras suena le
  pide al Kindle que espere antes de dormirse. En pausa, el Kindle se duerme como siempre.
- **Arranca con el Kindle**, en pausa en la última canción. No suena nada hasta que lo pides.
- **Botones del auricular o el parlante:** reproducir, pausa, siguiente y anterior.
- **La app KAP:** pestañas *Sonando*, *Canciones*, *Radio* y *Más*: biblioteca de música,
  reproductor, aleatorio y repetir, temporizador, subir canciones por Wi-Fi desde el teléfono o el
  PC y cambiar de aparato Bluetooth.
- **Escucha a tu manera:** toda tu música, un **álbum** (cada carpeta con MP3 dentro de `music`) o
  una **lista de reproducción**. La pestaña *Canciones* muestra *Todas*, *Álbumes* y *Listas*; al
  tocar una canción, la música sigue dentro de esa vista.
- **Listas de reproducción:** créalas, renómbralas y elimínalas; *Editar* añade canciones, las sube
  o baja y las quita. Mantén el dedo sobre una canción o un álbum para añadirlo a una lista. Tus
  listas se conservan al actualizar KAP.
- **Portadas** (se activan en *Más → Portadas*): el reproductor muestra la portada de la canción y
  los álbumes se ven en una cuadrícula de miniaturas. KAP usa la imagen que trae el MP3 o un
  `cover.jpg` / `folder.jpg` en la carpeta del álbum.
- **Radio por internet:** elige emisoras de una lista de sugeridas (probadas en el Kindle) o añade
  la tuya (AAC / HE-AAC) en *Radio → Editar*. Tu lista se conserva al actualizar KAP.
- **Solo por Bluetooth:** el Kindle no tiene parlante. Sin un aparato conectado, KAP no suena y
  avisa «Conecta auriculares Bluetooth para reproducir música.». Si se corta mientras suena,
  pausa al momento.
- **Modo USB:** al conectar el cable, KAP pausa y suelta los archivos; al desconectarlo, vuelve a
  leer la carpeta de música.

> **Batería:** mientras suena la música el Kindle no se duerme, tampoco con la pantalla apagada, y
> el audio Bluetooth gasta energía todo el tiempo. La batería baja mucho más rápido que leyendo:
> notar una baja clara después de una hora de música es normal, no una falla. Para ahorrar batería,
> pausa al terminar (en pausa el Kindle se duerme como siempre) o usa el **temporizador** en *Más*.

## Cómo funciona

```
                  ┌────────── kapd (servicio en segundo plano) ───────────┐
  menú desplegable┤  cola, aleatorio, repetir, temporizador, radio,       │── decodificador MP3 / AAC
  (kap-menu)      │  última posición, botones Bluetooth, pantalla apagada │   → audio del Kindle
  app KAP       ──┤                                                       │   → Bluetooth
  botones BT    ──┘  lo arranca al encender /etc/upstart/kapd.conf        ┘
```

- **kapd** hace sonar la música. Es un programa nativo pequeño que arranca con el Kindle (una
  tarea de *upstart*) y queda corriendo en segundo plano.
- **kap-menu** dibuja KAP dentro del menú desplegable y habla con kapd. Lo lanza kapd.
- **La app KAP** es una app de pantalla completa que usa el KOReader ya instalado en el Kindle
  (no lo trae ni lo modifica). Es otro control de kapd: al cerrarla, la música sigue.

## Requisitos

- Un **Kindle con jailbreak**, firmware 5.x con procesador ARMv7 hard-float. Probado solo en un
  **Kindle Paperwhite 4 (10.ª gen.), firmware 5.18.1.1.1**. El reproductor del menú desplegable
  está hecho para la pantalla del PW4 (1072 × 1448); en otros modelos el resto de KAP funciona.
- Que la biblioteca abra los lanzadores `.sh` de la carpeta `documents` (*scriptlets*).
- **KOReader** en `/mnt/us/koreader`, solo para la app KAP. kapd y el menú desplegable no lo necesitan.
- Auriculares o un parlante Bluetooth **emparejados** en *Configuración → Bluetooth*.
- Los MP3 en la carpeta `music` de la unidad USB del Kindle.

## Instalar

1. **Descarga** `KAP-<fecha>.zip` de la última
   [versión publicada](https://github.com/Lmart89/KAP-Music-Player/releases/latest) y
   descomprímelo. Trae solo lo que va al Kindle (`kap/`, `documents/`), la guía y `MD5SUMS`.
2. **Conecta el Kindle por USB** y copia:
   - la carpeta **`kap`** a la raíz de la unidad del Kindle;
   - **`KAP.sh`** y **`KAP Installer.sh`** (de `documents/`) a la carpeta **`documents`** del Kindle;
   - tus MP3 a la carpeta **`music`** (créala si no está).
3. **Expulsa** la unidad y desconecta el cable.
4. En la biblioteca del Kindle, toca **KAP Installer**. Dice «Instalando KAP...», luego «KAP
   instalado.» y vuelve al inicio (en inglés si el Kindle está en inglés).
5. Baja el **menú desplegable**: ahí está KAP. Conecta los auriculares y toca ⏯.

Listo. Desde ahora KAP arranca cada vez que se enciende el Kindle.

### Qué hace el instalador

*KAP Installer* corre `kap/instalar.sh`. También se puede correr por SSH:
`sh /mnt/us/kap/instalar.sh`. Se puede repetir las veces que haga falta.

1. Revisa el Kindle: procesador, firmware, el camino del audio Bluetooth (`mixersink` de
   GStreamer), la pantalla y KOReader. Si falta algo esencial, no instala nada y dice por qué.
2. Revisa los archivos de KAP y deja ejecutables los programas.
3. Instala **`/etc/upstart/kapd.conf`** para que kapd arranque al encender. Es el **único archivo
   que KAP escribe fuera de `/mnt/us`** (pone el sistema en escritura un momento y lo devuelve a
   solo lectura).
4. Arranca kapd y kap-menu, o los reinicia si cambiaron.

El detalle completo queda en `kap/instalar.log`.

- **Revisar sin cambiar nada:** `sh /mnt/us/kap/instalar.sh --revisar` (o `--check`)
- **Actualizar por Wi-Fi (desde 2026.12.13):** con el Wi-Fi encendido, toca *KAP Installer*, o en
  KAP Native *Más → Acerca de KAP → Buscar actualizaciones*. Descarga la última versión de GitHub,
  la comprueba y la instala. Se conservan tus ajustes, la última canción, el idioma, las emisoras
  y las listas.
- **La primera vez, en un Kindle con un KAP anterior y sin PC a mano:** abre la *Terminal* de
  KOReader (menú Herramientas) y escribe, en una sola línea:
  `cd /mnt/us/kap && curl -fLO https://github.com/Lmart89/KAP-Music-Player/releases/latest/download/actualizar.sh && sh actualizar.sh`
- **Actualizar por USB:** copia la carpeta `kap` nueva encima de la vieja y vuelve a tocar
  *KAP Installer*.
- **Desinstalar:** `sh /mnt/us/kap/instalar.sh --quitar` detiene KAP y quita el arranque. Después
  borra por USB la carpeta `kap` y los dos lanzadores. Tu música no se toca.

## KAP Native (preliminar): la app en C con LVGL, sin KOReader

**[`kap-native/`](kap-native/README.es.md)** tiene una segunda versión de la app KAP, escrita en C
con [LVGL](https://lvgl.io) en lugar de correr sobre KOReader. Habla con el mismo kapd y usa las
mismas emisoras, listas y ajustes, así que puede instalarse junto a la app de siempre.

- **No necesita KOReader:** un programa nativo pequeño dibuja las pantallas directamente.
- **Responde al tacto con más fluidez** y refresca solo lo que cambia.
- **Mismas pantallas y diseño:** *Sonando*, *Canciones*, *Radio*, *Más*.
- **Algunos cambios de comportamiento:** al tocar una canción te quedas en la lista; *Tocar* y
  *Aleatorio* en las listas actúan ahí mismo (*Tocar* pasa a *Pausa* / *Seguir*); las emisoras
  pueden mostrar su logo.

Es una versión preliminar, probada solo en el Paperwhite 4. La tabla de diferencias, la
instalación y cómo compilarla están en **[kap-native/README.es.md](kap-native/README.es.md)**.

## Más

- **[INSTALAR.md](INSTALAR.md)** ([INSTALL.md](INSTALL.md) en inglés)**:** la guía detallada, con registros, qué hacer si algo falla, cómo
  compilar desde el código (Zig, Python con Pillow, LuaJIT para las pruebas) y cómo armar el
  paquete (`python -X utf8 empaquetar.py`).
- Carpetas: `kap/` (lo que va al Kindle), `documents/` (lanzadores de la biblioteca),
  `nativo/kapd` y `nativo/kapmenu` (los programas nativos, en C), `kap-native/` (KAP Native, la
  app con LVGL), `mp3dec/` y `aacdec/` (decodificadores), `logo/`, `pruebas/`.

## Licencia

KAP es software libre bajo la **GNU AGPL v3** ([LICENSE](LICENSE)). Incluye:

- **minimp3** (decodificador MP3): CC0 / dominio público (`mp3dec/LICENSE-minimp3`).
- **FAAD2 2.11.4** (decodificador AAC de la radio, dentro de `kap-aacdec`): GPL v2 o posterior. Su
  código fuente completo está en `aacdec/faad2/` (`aacdec/faad2/COPYING`). El código de FAAD2 es
  copyright (c) Nero AG, www.nero.com.
- **Inter** (letra de la app, `kap/app/fonts/`): SIL Open Font License 1.1.
- Glifos de **Noto Sans** (texto del menú desplegable): SIL Open Font License 1.1.
- **LVGL** (dentro del binario de KAP Native): MIT. **Symbols Nerd Font** (iconos de KAP Native): MIT.

KOReader (AGPL v3) se usa ya instalado en el Kindle; KAP no lo trae ni lo modifica.

### Gracias a Zig

Todos los programas nativos de KAP (kapd, kap-menu, los decodificadores de MP3 y AAC y KAP
Native) se compilan para el Kindle desde otro equipo con **[Zig](https://ziglang.org)**. Su
`zig cc` trae un compilador de C y la biblioteca de C para los Kindle ARM en una sola descarga, en
Windows, macOS o Linux, sin montar un entorno de compilación para Kindle. Nos facilitó mucho el
trabajo: gracias al proyecto Zig y a quienes lo hacen.

KAP no está afiliado a Amazon ni respaldado por Amazon. Kindle es una marca de Amazon.com, Inc.
Hacer jailbreak y modificar el Kindle es bajo tu propio riesgo.
