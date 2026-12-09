# KAP Music Player

**KAP** (Kindle Audio Player) plays MP3 files and internet radio on a jailbroken Kindle through
**Bluetooth** headphones or speakers. It runs as a background service: the music keeps playing
with the screen off, and you control it from the Kindle's own **dropdown menu**, from the KAP app,
or with the buttons on your headphones or speaker.

*Español: [README.es.md](README.es.md).* The app's interface is in Spanish.

<p align="center">
  <img src="capturas/menu.png" width="24%" alt="KAP in the Kindle dropdown menu">
  <img src="capturas/canciones.png" width="24%" alt="Song list">
  <img src="capturas/reproductor.png" width="24%" alt="Player">
  <img src="capturas/radio.png" width="24%" alt="Internet radio">
</p>

## Features

- **Dropdown menu player:** pull down the Kindle's quick settings and KAP is there, under the
  usual icons: song, progress, ⏮ ⏯ ⏭ and volume.
- **Plays with the screen off.** Like the Kindle's built-in audio player, KAP asks the Kindle to
  wait before sleeping while music plays. When paused, the Kindle sleeps as usual.
- **Starts with the Kindle**, paused on the last song. Nothing plays until you ask.
- **Headphone and speaker buttons:** play, pause, next, previous.
- **The KAP app:** music library, player, shuffle and repeat, sleep timer, internet radio, adding
  songs over Wi-Fi from a phone or computer, and Bluetooth device switching.
- **Bluetooth only:** the Kindle has no speaker. With no device connected, KAP doesn't play and
  shows *«Conecta auriculares Bluetooth para reproducir música.»* (connect Bluetooth headphones).
  If the connection drops while playing, it pauses right away.
- **USB mode:** when you plug in the cable, KAP pauses and releases the files; when you unplug,
  it rescans the music folder.

## How it works

```
                 ┌────────────── kapd (background service) ──────────────┐
  dropdown menu ─┤  queue, shuffle, repeat, timer, radio, last position, │── MP3 / AAC decoder
  (kap-menu)     │  Bluetooth buttons, screen-off playback               │   → Kindle audio
  KAP app      ──┤                                                       │   → Bluetooth
  BT buttons   ──┘  started at boot by /etc/upstart/kapd.conf            ┘
```

- **kapd** plays the music. It is a small native program that starts with the Kindle (an
  *upstart* task) and keeps running in the background.
- **kap-menu** draws KAP inside the dropdown menu and talks to kapd. kapd starts it.
- **The KAP app** is a full-screen app built on the KOReader already installed on the Kindle
  (KOReader is not included or modified). It is another remote control for kapd: closing it
  doesn't stop the music.

## Requirements

- A **jailbroken Kindle** with firmware 5.x on an ARMv7 hard-float CPU. Tested only on a
  **Kindle Paperwhite 4 (10th gen), firmware 5.18.1.1.1**. The dropdown menu player is made for
  the PW4 screen (1072 × 1448); on other models the rest of KAP still works.
- The library must run `.sh` launchers from the `documents` folder (scriptlets).
- **KOReader** in `/mnt/us/koreader`, only for the KAP app. kapd and the dropdown menu don't need it.
- Bluetooth headphones or a speaker **paired** in *Settings → Bluetooth*.
- MP3 files in the `music` folder of the Kindle's USB drive.

## Install

1. **Download** `KAP-<date>.zip` from the latest
   [release](https://github.com/Lmart89/KAP-Music-Player/releases/latest) and unzip it. It
   contains only what goes to the Kindle (`kap/`, `documents/`), the guide and `MD5SUMS`.
2. **Connect the Kindle by USB** and copy:
   - the **`kap`** folder to the root of the Kindle drive;
   - **`KAP.sh`** and **`KAP Installer.sh`** (from `documents/`) into the Kindle's
     **`documents`** folder;
   - your MP3 files into the **`music`** folder (create it if it isn't there).
3. **Eject** the drive and unplug the cable.
4. In the Kindle library, tap **KAP Installer**. It shows *«Instalando KAP...»* and then
   *«KAP instalado.»*, and goes back to the home screen.
5. Pull down the **dropdown menu**: KAP is there. Connect your headphones and tap ⏯.

That's it. KAP now starts every time the Kindle starts.

### What the installer does

`KAP Installer` runs `kap/instalar.sh`. You can also run it over SSH:
`sh /mnt/us/kap/instalar.sh`. It is safe to run again any time.

1. Checks the Kindle: CPU, firmware, the Bluetooth audio path (GStreamer `mixersink`), the
   screen and KOReader. If something essential is missing, it installs nothing and says why.
2. Checks KAP's files and makes the programs executable.
3. Installs **`/etc/upstart/kapd.conf`** so kapd starts at boot. This is the **only file KAP
   writes outside `/mnt/us`** (it briefly remounts the system read-write and back).
4. Starts kapd and kap-menu, or restarts them if they changed.

The full report is saved to `kap/instalar.log`.

- **Check without changing anything:** `sh /mnt/us/kap/instalar.sh --revisar`
- **Update:** copy the new `kap` folder over the old one and tap *KAP Installer* again. Your
  settings and last song are kept.
- **Uninstall:** `sh /mnt/us/kap/instalar.sh --quitar` stops KAP and removes the boot task.
  Then delete the `kap` folder and the two launchers by USB. Your music is not touched.

## More

- **[INSTALAR.md](INSTALAR.md)** (Spanish): the detailed guide with logs, troubleshooting,
  building from source (Zig, Python + Pillow, LuaJIT for the tests) and packaging
  (`python -X utf8 empaquetar.py`).
- Folders: `kap/` (what goes to the Kindle), `documents/` (library launchers), `nativo/kapd` and
  `nativo/kapmenu` (the native programs, C), `mp3dec/` and `aacdec/` (decoders), `logo/`,
  `pruebas/` (tests).

## License

KAP is free software under the **GNU AGPL v3** ([LICENSE](LICENSE)). It includes:

- **minimp3** (MP3 decoder): CC0 / public domain (`mp3dec/LICENSE-minimp3`).
- **FAAD2 2.11.4** (AAC decoder for the radio, inside `kap-aacdec`): GPL v2 or later. Its full
  source code is in `aacdec/faad2/` (`aacdec/faad2/COPYING`). Code from FAAD2 is copyright (c)
  Nero AG, www.nero.com.
- **Noto Sans** glyphs (dropdown menu text): SIL Open Font License 1.1.

KOReader (AGPL v3) is used as already installed on the Kindle; it is not included or modified.

KAP is not affiliated with or endorsed by Amazon. Kindle is a trademark of Amazon.com, Inc.
Jailbreaking and changing your Kindle is at your own risk.
