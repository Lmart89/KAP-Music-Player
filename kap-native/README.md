# KAP Native — the KAP app in C with LVGL (no KOReader)

**KAP Native** is a second version of the KAP app. It shows the same screens and controls the
same music, but it is **written in C with [LVGL](https://lvgl.io) 9.6** and runs directly on
the Kindle's screen. **It does not use KOReader.**

*Español: [README.es.md](README.es.md).*

> **Preview.** KAP Native is new. It has been tested only on a **Kindle Paperwhite 4, firmware
> 5.18.1.1.1**. The regular KAP app (built on KOReader) is still the main version. Both can be
> installed at the same time.

<p align="center">
  <img src="capturas/playing.png" width="24%" alt="Playing">
  <img src="capturas/songs.png" width="24%" alt="Songs">
  <img src="capturas/playlist-edit.png" width="24%" alt="Editing a playlist">
  <img src="capturas/radio.png" width="24%" alt="Internet radio">
</p>

## How it fits in KAP

KAP's music is played by **kapd**, the background service. The apps are only remote controls for
kapd. KAP Native **replaces only the app**: kapd, the dropdown menu player and your headphone
buttons work as before.

```
                    ┌──────────── kapd (background service) ────────────┐
  KAP app (KOReader) ──┤                                                │
  KAP Native (LVGL)  ──┤  the same queue, radio, playlists and settings │── Bluetooth audio
  dropdown menu      ──┤                                                │
                    └────────────────────────────────────────────────────┘
```

Both apps read the same files in `/mnt/us/kap`: radio stations (`emisoras.txt`), playlists
(`listas/`), language (`lang`) and the music folder. A playlist made in one appears in the other,
and you can switch between them at any time.

## Differences from the KOReader app

| | KAP app | KAP Native |
|---|---|---|
| Built with | KOReader's framework (Lua on LuaJIT) | C + LVGL 9.6, with its own e-ink display driver |
| Needs KOReader | Yes, in `/mnt/us/koreader` | **No** |
| Program | Lua scripts run by KOReader | One static binary (≈1.2 MB), ≈7 MB of memory while open |
| Feel | KOReader's widgets | Faster and smoother response to touch; only the part of the screen that changes is refreshed |
| Screens | Playing, Songs, Radio, More | The same, with the same design (Inter font, black pill buttons, tab bar) |
| Album covers | Picture in the MP3 or `cover.jpg` / `folder.jpg` | The same (JPEG and PNG); its own on/off setting and cache |
| Station logos | No | **Yes:** put an image in `/mnt/us/kap/logos/` named after the station |
| Tapping a song | Opens *Playing* | **Stays on the list**, so you can pick another song while it plays |
| *Play* / *Shuffle* in the song lists | Start the list and open *Playing* | **Work in place:** *Play* becomes *Pause* and *Resume*; *Shuffle* is an on/off switch |
| Closing | *More → Exit KAP* | *More → Exit KAP*. Closes by itself after 15 minutes without touches |
| Cover / power button | The Kindle sleeps, the music goes on | The Kindle sleeps and KAP shows its own sleep screen (the song and "the music keeps playing"); the music goes on. Opening the cover brings KAP back where it was |
| Languages | English and Spanish | English and Spanish (the same `lang` setting) |

Closing either app does **not** stop the music: kapd keeps playing.

### Station logos

Copy a PNG or JPEG into **`kap/logos/`** on the Kindle drive, named like the station in your list.
Capitals, spaces, punctuation and accents don't matter: `BBN Radio Español.png` and
`bbn-radio-espanol.jpg` both match "BBN Radio Español". The logo shows on the *Radio* card and as
the big cover on *Playing* while that station plays. PNGs with a transparent background come out
on white. Progressive JPEGs are not supported. KAP ships no logos: they belong to the stations.

## Recent changes

- **2026.12.13d:** after waking from sleep with the music paused (when the Kindle really
  suspends), KAP Native ignored taps. It now reconnects to the touchscreen every time it wakes.
- **2026.12.13c — important fix, please update:** with KAP Native open, pressing the power button
  froze the Kindle until it restarted by itself. The launcher paused a part of Amazon's system
  (`cvm`) that the power button needs; it no longer does (KOReader doesn't either on these
  models). The power button now puts the Kindle to sleep like the cover, with KAP's sleep screen,
  and the music goes on. The sleep screen also comes out clean (no faint image of the previous
  screen) and its logo is drawn at the right size.
- **2026.12.13b:** closing the cover no longer closes KAP Native: the Kindle sleeps, KAP shows its
  own sleep screen and the music goes on.
- **2026.12.13:** updates over Wi-Fi from *More → About KAP → Check for updates*.

## Install

KAP Native needs **KAP installed first** (see the [main README](../README.md)): it uses kapd.
It does not need KOReader.

1. Connect the Kindle by USB and copy:
   - the folder **`install/kap/native`** into the Kindle's **`kap`** folder, so it ends up as
     `kap/native/`;
   - **`install/documents/KAP Native.sh`** into the Kindle's **`documents`** folder.
2. Eject the drive and unplug the cable.
3. In the Kindle library, tap **KAP Native**.

To remove it, delete `kap/native/` and `documents/KAP Native.sh`. Nothing else is touched.
The log is in `kap/native/kap-native.log`.

## Build from source

The ready-to-use binary is in `install/kap/native/kap-native`. To build it yourself:

1. Install [Zig](https://ziglang.org) 0.17 or newer. It brings the C compiler and the C library
   for the Kindle (ARMv7 hard-float, musl, static).
2. Download the [LVGL 9.6.0](https://github.com/lvgl/lvgl/releases/tag/v9.6.0) sources.
3. Run:

   ```
   python build.py --lvgl path/to/lvgl-9.6.0 --zig path/to/zig
   ```

It writes `install/kap/native/kap-native`. `src/lv_conf.h` holds the LVGL settings (8-bit gray,
TTF fonts, JPEG/PNG decoders, QR code for *Songs over Wi-Fi*).

Folders: `src/` (the C sources; the code comments are in Spanish), `install/` (what goes to the
Kindle), `capturas/` (screenshots).

### Source files

- `main.c`: start-up, touch input and buttons, the main loop.
- `kindle_pantalla.c`: the e-ink display driver (copies changed rows to the framebuffer and asks
  the EPDC for a partial refresh of just that area).
- `kap_boceto.c`: the *Playing* screen, the tab bar and the connection to kapd
  (`/var/tmp/kapd.sock`).
- `kap_canciones.c`: *Songs* (all songs, albums, playlists, playlist editing).
- `kap_radio.c`: *Radio* and the station editor.
- `kap_mas.c`, `kap_wifi.c`, `kap_idioma.c`: *More*, *Songs over Wi-Fi*, language.
- `kap_portada.c`: album covers and station logos.
- `kap_dialogo.c`, `teclado_kindle.c`: dialogs and the on-screen keyboard.
- `kap_es.h`: the Spanish texts.

## License

Same as KAP: **GNU AGPL v3** ([LICENSE](../LICENSE)). It includes:

- **LVGL** (linked into the binary): MIT license. The sources are not included here.
- **Inter** (font): SIL Open Font License 1.1 (`install/kap/native/LICENSE-Inter.txt`).
- **Symbols Nerd Font** (`symbols.ttf`, icons in *More*): MIT
  (`install/kap/native/LICENSE-symbols.txt`).

**Thanks to [Zig](https://ziglang.org)**, which does the cross-compilation: `zig cc` builds LVGL
and KAP Native for the Kindle (ARMv7 hard-float, musl, static) from any computer, with nothing
else to install. It made this version much easier to build.
