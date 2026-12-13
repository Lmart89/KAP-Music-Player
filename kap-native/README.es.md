# KAP Native: la app KAP en C con LVGL (sin KOReader)

**KAP Native** es una segunda versión de la app KAP. Muestra las mismas pantallas y maneja la
misma música, pero está **escrita en C con [LVGL](https://lvgl.io) 9.6** y dibuja directamente en
la pantalla del Kindle. **No usa KOReader.**

*English: [README.md](README.md).*

> **Versión preliminar.** KAP Native es nueva. Solo se ha probado en un **Kindle Paperwhite 4,
> firmware 5.18.1.1.1**. La app KAP de siempre (sobre KOReader) sigue siendo la versión principal.
> Las dos pueden estar instaladas a la vez.

<p align="center">
  <img src="capturas/playing.png" width="24%" alt="Sonando">
  <img src="capturas/songs.png" width="24%" alt="Canciones">
  <img src="capturas/playlist-edit.png" width="24%" alt="Editar una lista">
  <img src="capturas/radio.png" width="24%" alt="Radio por internet">
</p>

## Dónde encaja en KAP

La música de KAP la hace sonar **kapd**, el servicio en segundo plano. Las apps son solo controles
de kapd. KAP Native **reemplaza solo la app**: kapd, el reproductor del menú desplegable y los
botones del auricular siguen igual.

```
                       ┌──────── kapd (servicio en segundo plano) ────────┐
  app KAP (KOReader) ──┤                                                  │
  KAP Native (LVGL)  ──┤  la misma cola, radio, listas y ajustes          │── audio Bluetooth
  menú desplegable   ──┤                                                  │
                       └──────────────────────────────────────────────────┘
```

Las dos apps leen los mismos archivos de `/mnt/us/kap`: emisoras (`emisoras.txt`), listas
(`listas/`), idioma (`lang`) y la carpeta de música. Una lista creada en una aparece en la otra, y
puedes pasar de una a otra cuando quieras.

## Diferencias con la app sobre KOReader

| | App KAP | KAP Native |
|---|---|---|
| Hecha con | El entorno de KOReader (Lua sobre LuaJIT) | C + LVGL 9.6, con su propio controlador de pantalla de tinta |
| Necesita KOReader | Sí, en `/mnt/us/koreader` | **No** |
| Programa | Scripts Lua que corre KOReader | Un solo binario estático (≈1,2 MB), ≈7 MB de memoria abierta |
| Sensación | Los controles de KOReader | Responde al tacto más rápido y más fluido; solo se refresca la parte de la pantalla que cambia |
| Pantallas | Sonando, Canciones, Radio, Más | Las mismas, con el mismo diseño (letra Inter, botones de píldora negros, barra de pestañas) |
| Portadas | La imagen del MP3 o `cover.jpg` / `folder.jpg` | Igual (JPEG y PNG); con su propio ajuste y su propia caché |
| Logos de emisoras | No | **Sí:** pon una imagen en `/mnt/us/kap/logos/` con el nombre de la emisora |
| Tocar una canción | Abre *Sonando* | **Te quedas en la lista**, para elegir otra mientras suena |
| *Tocar* / *Aleatorio* en las listas | Empiezan la lista y abren *Sonando* | **Actúan ahí mismo:** *Tocar* pasa a *Pausa* y *Seguir*; *Aleatorio* se enciende y se apaga |
| Cerrar | *Más → Salir de KAP* | *Más → Salir de KAP*. Se cierra sola tras 15 minutos sin tocarla |
| Tapa / botón de encendido | El Kindle se duerme y la música sigue | El Kindle se duerme y KAP muestra su propia pantalla de reposo (la canción y «la música sigue sonando»); la música sigue. Al abrir la tapa KAP vuelve donde estaba |
| Idiomas | Inglés y español | Inglés y español (el mismo ajuste `lang`) |

Cerrar cualquiera de las dos **no** detiene la música: kapd sigue sonando.

### Logos de emisoras

Copia un PNG o JPEG en **`kap/logos/`** del Kindle, con el nombre de la emisora como está en tu
lista. Mayúsculas, espacios, signos y tildes no importan: `BBN Radio Español.png` y
`bbn-radio-espanol.jpg` valen los dos para «BBN Radio Español». El logo sale en la tarjeta de
*Radio* y como portada grande en *Sonando* mientras suena esa emisora. Los PNG con fondo
transparente salen sobre blanco. Los JPEG progresivos no se leen. KAP no trae logos: son de las
emisoras.

## Cambios recientes

- **2026.12.13d:** al despertar con la música en pausa (cuando el Kindle se suspende de verdad),
  KAP Native no hacía caso a los toques. Ahora vuelve a conectarse a la pantalla táctil cada vez
  que despierta.
- **2026.12.13c — arreglo importante, actualiza:** con KAP Native abierta, pulsar el botón de
  encendido congelaba el Kindle hasta que se reiniciaba solo. El lanzador pausaba una parte del
  sistema de Amazon (`cvm`) que el botón necesita; ya no lo hace (KOReader tampoco en estos
  modelos). Ahora el botón duerme el Kindle igual que la tapa, con la pantalla de reposo de KAP, y
  la música sigue. La pantalla de reposo además sale limpia (sin imagen tenue de la pantalla
  anterior) y su logo se dibuja del tamaño correcto.
- **2026.12.13b:** cerrar la tapa ya no cierra KAP Native: el Kindle se duerme, KAP muestra su
  propia pantalla de reposo y la música sigue.
- **2026.12.13:** actualizaciones por Wi-Fi desde *Más → Acerca de KAP → Buscar actualizaciones*.

## Instalar

KAP Native necesita **KAP instalado antes** (ver el [README principal](../README.es.md)): usa
kapd. No necesita KOReader.

1. Conecta el Kindle por USB y copia:
   - la carpeta **`install/kap/native`** dentro de la carpeta **`kap`** del Kindle, para que quede
     como `kap/native/`;
   - **`install/documents/KAP Native.sh`** en la carpeta **`documents`** del Kindle.
2. Expulsa la unidad y desconecta el cable.
3. En la biblioteca del Kindle, toca **KAP Native**.

Para quitarla, borra `kap/native/` y `documents/KAP Native.sh`. No se toca nada más.
El registro está en `kap/native/kap-native.log`.

## Compilar

El binario listo para usar está en `install/kap/native/kap-native`. Para compilarlo tú:

1. Instala [Zig](https://ziglang.org) 0.17 o más nuevo. Trae el compilador de C y la biblioteca de
   C para el Kindle (ARMv7 hard-float, musl, estático).
2. Descarga el código de [LVGL 9.6.0](https://github.com/lvgl/lvgl/releases/tag/v9.6.0).
3. Ejecuta:

   ```
   python build.py --lvgl ruta/a/lvgl-9.6.0 --zig ruta/a/zig
   ```

Deja el resultado en `install/kap/native/kap-native`. `src/lv_conf.h` tiene los ajustes de LVGL
(gris de 8 bits, letras TTF, decodificadores JPEG/PNG, código QR para *Canciones por Wi-Fi*).

Carpetas: `src/` (el código en C, con comentarios en español), `install/` (lo que va al Kindle),
`capturas/`.

## Licencia

La misma que KAP: **GNU AGPL v3** ([LICENSE](../LICENSE)). Incluye:

- **LVGL** (enlazada dentro del binario): licencia MIT. Su código no viene aquí.
- **Inter** (letra): SIL Open Font License 1.1 (`install/kap/native/LICENSE-Inter.txt`).
- **Symbols Nerd Font** (`symbols.ttf`, iconos de *Más*): MIT
  (`install/kap/native/LICENSE-symbols.txt`).

**Gracias a [Zig](https://ziglang.org)**, que hace la compilación cruzada: `zig cc` compila LVGL y
KAP Native para el Kindle (ARMv7 hard-float, musl, estático) desde cualquier equipo, sin instalar
nada más. Nos facilitó mucho armar esta versión.
