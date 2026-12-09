# KAP Music Player

**KAP** (Kindle Audio Player) reproduce MP3 y radio por internet en un Kindle con jailbreak, por
auriculares o parlantes **Bluetooth**. Funciona como un servicio en segundo plano: la música sigue
con la pantalla apagada y se maneja desde el **menú desplegable** del propio Kindle, desde la app
KAP o con los botones del auricular o el parlante.

*English: [README.md](README.md).*

<p align="center">
  <img src="capturas/menu.png" width="24%" alt="KAP en el menú desplegable del Kindle">
  <img src="capturas/canciones.png" width="24%" alt="Lista de canciones">
  <img src="capturas/reproductor.png" width="24%" alt="Reproductor">
  <img src="capturas/radio.png" width="24%" alt="Radio por internet">
</p>

## Qué hace

- **Reproductor en el menú desplegable:** al bajar el menú del Kindle, KAP aparece debajo de los
  iconos de siempre: la canción, el progreso, ⏮ ⏯ ⏭ y el volumen.
- **Suena con la pantalla apagada.** Como el reproductor de audio del Kindle, mientras suena le
  pide al Kindle que espere antes de dormirse. En pausa, el Kindle se duerme como siempre.
- **Arranca con el Kindle**, en pausa en la última canción. No suena nada hasta que lo pides.
- **Botones del auricular o el parlante:** reproducir, pausa, siguiente y anterior.
- **La app KAP:** biblioteca de música, reproductor, aleatorio y repetir, temporizador, radio por
  internet, subir canciones por Wi-Fi desde el teléfono o el PC y cambiar de aparato Bluetooth.
- **Solo por Bluetooth:** el Kindle no tiene parlante. Sin un aparato conectado, KAP no suena y
  avisa «Conecta auriculares Bluetooth para reproducir música.». Si se corta mientras suena,
  pausa al momento.
- **Modo USB:** al conectar el cable, KAP pausa y suelta los archivos; al desconectarlo, vuelve a
  leer la carpeta de música.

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
   instalado.» y vuelve al inicio.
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

- **Revisar sin cambiar nada:** `sh /mnt/us/kap/instalar.sh --revisar`
- **Actualizar:** copia la carpeta `kap` nueva encima de la vieja y vuelve a tocar *KAP Installer*.
  Se conservan tus ajustes y la última canción.
- **Desinstalar:** `sh /mnt/us/kap/instalar.sh --quitar` detiene KAP y quita el arranque. Después
  borra por USB la carpeta `kap` y los dos lanzadores. Tu música no se toca.

## Más

- **[INSTALAR.md](INSTALAR.md):** la guía detallada, con registros, qué hacer si algo falla, cómo
  compilar desde el código (Zig, Python con Pillow, LuaJIT para las pruebas) y cómo armar el
  paquete (`python -X utf8 empaquetar.py`).
- Carpetas: `kap/` (lo que va al Kindle), `documents/` (lanzadores de la biblioteca),
  `nativo/kapd` y `nativo/kapmenu` (los programas nativos, en C), `mp3dec/` y `aacdec/`
  (decodificadores), `logo/`, `pruebas/`.

## Licencia

KAP es software libre bajo la **GNU AGPL v3** ([LICENSE](LICENSE)). Incluye:

- **minimp3** (decodificador MP3): CC0 / dominio público (`mp3dec/LICENSE-minimp3`).
- **FAAD2 2.11.4** (decodificador AAC de la radio, dentro de `kap-aacdec`): GPL v2 o posterior. Su
  código fuente completo está en `aacdec/faad2/` (`aacdec/faad2/COPYING`). El código de FAAD2 es
  copyright (c) Nero AG, www.nero.com.
- Glifos de **Noto Sans** (texto del menú desplegable): SIL Open Font License 1.1.

KOReader (AGPL v3) se usa ya instalado en el Kindle; KAP no lo trae ni lo modifica.

KAP no está afiliado a Amazon ni respaldado por Amazon. Kindle es una marca de Amazon.com, Inc.
Hacer jailbreak y modificar el Kindle es bajo tu propio riesgo.
