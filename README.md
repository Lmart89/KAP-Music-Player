# KAP Music Player

**KAP** (Kindle Audio Player) plays MP3 files and internet radio on a jailbroken Kindle through
**Bluetooth** headphones or speakers. It runs as a background service: the music keeps playing
with the screen off, and you control it from the Kindle's own **dropdown menu**, from the KAP app,
or with the buttons on your headphones or speaker.

*Español: [README.es.md](README.es.md).* The app is in English and Spanish (it follows the
Kindle's language, or choose it in *More → Language*).

<p align="center">
  <img src="capturas/menu.png" width="24%" alt="KAP in the Kindle dropdown menu">
  <img src="capturas/reproductor.png" width="24%" alt="Player">
  <img src="capturas/radio.png" width="24%" alt="Internet radio">
  <img src="capturas/emisoras.png" width="24%" alt="Choosing radio stations">
</p>

## Features

- **Dropdown menu player:** pull down the Kindle's quick settings and KAP is there, under the
  usual icons: song, progress, ⏮ ⏯ ⏭ and volume.
- **Plays with the screen off.** Like the Kindle's built-in audio player, KAP asks the Kindle to
  wait before sleeping while music plays. When paused, the Kindle sleeps as usual.
- **Starts with the Kindle**, paused on the last song. Nothing plays until you ask.
- **Headphone and speaker buttons:** play, pause, next, previous.
- **The KAP app:** tabs for *Playing*, *Songs*, *Radio* and *More*: music library, player,
  shuffle and repeat, sleep timer, adding songs over Wi-Fi from a phone or computer, and Bluetooth
  device switching.
- **Play your way:** all your music, one **album** (each folder with MP3 files inside `music`) or a
  **playlist**. The *Songs* tab shows *All songs*, *Albums* and *Playlists*; tap a song and the
  music continues within that view.
- **Playlists:** create, rename and delete them; *Edit* adds songs, moves them up or down and
  removes them. Hold your finger on a song or an album to add it to a playlist. Your playlists are
  kept when you update KAP.
- **Album covers** (turn on in *More → Album covers*): the player shows the song's cover and the
  albums appear as a grid of thumbnails. KAP uses the picture inside the MP3 or a `cover.jpg` /
  `folder.jpg` in the album's folder.
- **Internet radio:** pick stations from a list of suggestions (tested on the Kindle) or add your
  own AAC / HE-AAC stream in *Radio → Edit*. Your list is kept when you update KAP.
- **Bluetooth only:** the Kindle has no speaker. With no device connected, KAP doesn't play and
  shows *"Connect Bluetooth headphones to play music."*
  If the connection drops while playing, it pauses right away.
- **USB mode:** when you plug in the cable, KAP pauses and releases the files; when you unplug,
  it rescans the music folder.

> **Battery:** playing music keeps the Kindle awake, also with the screen off, and Bluetooth
> audio uses power continuously. The battery drains much faster than when reading: a clear drop
> after an hour of listening is normal, not a fault. To save battery, pause when you're done
> (when paused the Kindle sleeps as usual) or set the **sleep timer** in *More*.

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
4. In the Kindle library, tap **KAP Installer**. It shows *"Installing KAP..."* and then
   *"KAP installed."*, and goes back to the home screen.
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

- **Check without changing anything:** `sh /mnt/us/kap/instalar.sh --check`
- **Update over Wi-Fi (from 2026.12.13):** with Wi-Fi on, tap *KAP Installer*, or in KAP Native
  *More → About KAP → Check for updates*. It downloads the latest release from GitHub, checks it
  and installs it. Your settings, last song, language, radio stations and playlists are kept.
- **First time, on a Kindle with an older KAP and no PC at hand:** open KOReader's
  *Terminal emulator* (Tools menu) and type, in one line:
  `cd /mnt/us/kap && curl -fLO https://github.com/Lmart89/KAP-Music-Player/releases/latest/download/actualizar.sh && sh actualizar.sh`
- **Update over USB:** copy the new `kap` folder over the old one and tap *KAP Installer* again.
- **Uninstall:** `sh /mnt/us/kap/instalar.sh --remove` stops KAP and removes the boot task.
  Then delete the `kap` folder and the two launchers by USB. Your music is not touched.

## KAP Native (preview): the app in C with LVGL, without KOReader

**[`kap-native/`](kap-native/README.md)** holds a second version of the KAP app, written in C
with [LVGL](https://lvgl.io) instead of running on KOReader. It talks to the same kapd and uses
the same stations, playlists and settings, so it can be installed next to the regular app.

- **No KOReader needed:** one small native program draws the screens directly.
- **Smoother touch response** and partial refresh of only what changes.
- **Same screens and design:** *Playing*, *Songs*, *Radio*, *More*.
- **A few behaviour changes:** tapping a song keeps you on the list; *Play* and *Shuffle* in the
  song lists work in place (*Play* becomes *Pause* / *Resume*); radio stations can show their
  logo.

It is a preview, tested only on the Paperwhite 4. The comparison table, installation and build
steps are in **[kap-native/README.md](kap-native/README.md)**.

## More

- **[INSTALL.md](INSTALL.md)** ([INSTALAR.md](INSTALAR.md) in Spanish): the detailed guide with logs, troubleshooting,
  building from source (Zig, Python + Pillow, LuaJIT for the tests) and packaging
  (`python -X utf8 empaquetar.py`).
- Folders: `kap/` (what goes to the Kindle), `documents/` (library launchers), `nativo/kapd` and
  `nativo/kapmenu` (the native programs, C), `kap-native/` (KAP Native, the LVGL app),
  `mp3dec/` and `aacdec/` (decoders), `logo/`, `pruebas/` (tests).

## License

KAP is free software under the **GNU AGPL v3** ([LICENSE](LICENSE)). It includes:

- **minimp3** (MP3 decoder): CC0 / public domain (`mp3dec/LICENSE-minimp3`).
- **FAAD2 2.11.4** (AAC decoder for the radio, inside `kap-aacdec`): GPL v2 or later. Its full
  source code is in `aacdec/faad2/` (`aacdec/faad2/COPYING`). Code from FAAD2 is copyright (c)
  Nero AG, www.nero.com.
- **Inter** (the app's font, `kap/app/fonts/`): SIL Open Font License 1.1.
- **Noto Sans** glyphs (dropdown menu text): SIL Open Font License 1.1.
- **LVGL** (inside KAP Native's binary): MIT. **Symbols Nerd Font** (KAP Native's icons): MIT.

KOReader (AGPL v3) is used as already installed on the Kindle; it is not included or modified.

### Thanks to Zig

All of KAP's native programs (kapd, kap-menu, the MP3 and AAC decoders and KAP Native) are
cross-compiled for the Kindle with **[Zig](https://ziglang.org)**. Its `zig cc` brings a C
compiler and the C library for ARM Kindles in one download, on Windows, macOS or Linux, with no
Kindle toolchain to set up. It made building KAP far easier: thank you to the Zig project and
its contributors.

KAP is not affiliated with or endorsed by Amazon. Kindle is a trademark of Amazon.com, Inc.
Jailbreaking and changing your Kindle is at your own risk.
