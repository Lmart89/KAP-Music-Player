# KAP (Kindle Audio Player): installation

KAP plays MP3s and internet radio on the Kindle over **Bluetooth** (headphones or a speaker).
It runs in the background: the music keeps playing with the screen off, and you control it from
the Kindle's dropdown menu, from the KAP app, or with the buttons on your headphones or speaker.

Tested on a **Kindle Paperwhite 4 (10th gen.), firmware 5.18.1.1.1**, jailbroken.

(Guía en español: `INSTALAR.md`.)

## What's included

| Part | What it is | Where it goes on the Kindle |
|---|---|---|
| **kapd** | The music service (no screen): queue, shuffle, repeat, sleep timer, radio, last song, Bluetooth buttons, music with the screen off. Starts by itself at power on. | `/mnt/us/kap/bin/kapd` (runs as `/var/tmp/kapd.bin`) |
| **KAP in the dropdown menu** | When you pull down the Kindle menu: the 5 icons in one row and, below, the song, progress, ⏮ ⏯ ⏭ and volume. | `/mnt/us/kap/bin/kap-menu` and `kap-menu.sh` |
| **KAP** (full app) | Music library, player, radio, songs over Wi-Fi, Bluetooth, sleep timer. Uses the installed KOReader (without modifying it). | `app/`, `kap.sh`, `documents/KAP.sh` |
| Decoders | MP3 (minimp3) and AAC for the radio (FAAD2). | `bin/kap-mp3dec`, `bin/kap-aacdec`, `bin/kap-play.sh`, `bin/kap-radio.sh` |
| Autostart | Upstart job that launches kapd at power on. | `/etc/upstart/kapd.conf` (copy of `sistema/kapd.conf`) |
| Installer | Checks, installs, updates or removes. | `instalar.sh`, `documents/KAP Installer.sh` |

## Requirements

- **A jailbroken Kindle**, firmware 5.x on an ARMv7 hard-float processor. Only tested on the PW4
  5.18.1.1.1. KAP in the dropdown menu is made for the PW4 screen (1072×1448): on other models it
  is not drawn (the rest of KAP works).
- The library must open `.sh` launchers from `/mnt/us/documents` (*scriptlets*). The test PW4
  already does (KOReader.sh, jobman.sh…).
- **KOReader in `/mnt/us/koreader`**, only for the full app (`KAP.sh`). Tested with
  KOReader v2026.07.1. kapd and the dropdown menu don't need it.
- **Paired Bluetooth** headphones or speaker, in the Kindle's *Settings → Bluetooth* (the PW4 has
  no speaker or headphone jack). Without a connected device KAP stays silent: it remains paused
  and says "Connect Bluetooth headphones to play music." (in the dropdown menu and in the app).
  If Bluetooth drops while playing, it pauses right away; after reconnecting, press ▶.
- MP3s in `/mnt/us/music` (the `music` folder on the USB drive; you can change it inside KAP).
- Optional, to install or check over Wi-Fi: SSH (jobman in Wi-Fi mode).

## Language

KAP is in **English** and **Spanish**. By default it follows the Kindle's language; in the app,
**More → Language** lets you choose *Automatic*, *English* or *Español*. The choice is saved in
`/mnt/us/kap/lang` (`auto`, `en` or `es`) and the dropdown menu picks it up the next time it
opens. The 5 Kindle icons in the dropdown menu always follow the Kindle's language.

## Install

### 1. Build the package (on the PC)

```
python -X utf8 empaquetar.py
```

It creates `salida/KAP-<date>.zip` with the same layout as the Kindle's drive:

```
kap/          → goes to the root of the drive  (= /mnt/us/kap)
documents/    → its contents go into the documents folder
INSTALL.md    this guide (INSTALAR.md in Spanish)
MD5SUMS       checksums for everything
```

### 2. Copy to the Kindle (USB)

1. Connect the Kindle by USB. The "Kindle" drive appears.
2. Copy the **`kap`** folder to the root of the drive. If it already exists, replace the files
   (KAP's settings and state are not in the package, so they are kept).
3. Copy **`KAP.sh`** and **`KAP Installer.sh`** into the drive's **`documents`** folder.
4. Put your MP3s in the **`music`** folder (create it if it isn't there).
5. Eject the drive and unplug the cable.

### 3. Install (on the Kindle)

In the library, tap **"KAP Installer"**. The screen says "Installing KAP..." and, a few seconds
later, "KAP installed." or "KAP: there were errors.", then goes back home. The details of
everything that was checked and done are in `kap/instalar.log` (you can open it over USB).

**Or over SSH:**

```
sh /mnt/us/kap/instalar.sh
```

What `instalar.sh` does, in order (it can be run as many times as needed):

1. **Checks the Kindle:** ARMv7 processor, firmware, that `lipc-*`, `gst-launch-0.10` with
   `mixersink` (the Bluetooth audio path) and `dbus-send` are there; the screen (for the menu) and
   KOReader (for the full app). Anything missing for the menu or the full app is only a warning.
2. **Checks KAP's files** and makes the programs and `.sh` files executable.
3. Creates `/mnt/us/music` if it doesn't exist.
4. **Installs `/etc/upstart/kapd.conf`** so kapd starts at power on (with `mntroot rw` and then
   `ro`). It is the only file touched outside `/mnt/us`. If it is already the same, it is left alone.
5. **Starts kapd and kap-menu.** If they were running another version, it restarts them (the music
   stays paused at the same point). If nothing changed, they are left alone.

If there are errors nothing is installed, and it says why.

### 4. Check

- Pull down the **dropdown menu**: KAP appears below the row of icons in ~0.3 s.
- Tap ⏯: it plays over Bluetooth (the button is highlighted when tapped).
- `sh /mnt/us/kap/instalar.sh --check` checks everything without changing anything.
- **Restart the Kindle** and pull down the menu: KAP must appear without doing anything else.
- Optional, to verify the files arrived intact: copy `MD5SUMS` to the root of the drive and, over
  SSH, `cd /mnt/us && md5sum -c MD5SUMS`.

## Update

**Over Wi-Fi (from version 2026.12.13 on):** with Wi-Fi on, tap **"KAP Installer"**. It asks
GitHub for the latest release and, if it is newer than the installed one (`kap/VERSION`), downloads
it with `curl`, checks every file against its `MD5SUMS` and installs it. In KAP Native the same is
in **More → About KAP → Check for updates**; the app reopens itself afterwards.

- Only the parts you already have are updated: KAP Native only if `kap/native` exists, the
  KOReader app only if `kap/app` exists. Your stations, playlists, language, logos and settings,
  and the `KAP.sh` launcher, are never touched.
- The files it replaces are saved first in `kap/anterior.tgz`.
- With no internet, "KAP Installer" just installs from the files on the Kindle, as before.
- Log: `kap/actualizar.log`. From SSH: `sh /mnt/us/kap/actualizar.sh --check` (only look) or
  `sh /mnt/us/kap/actualizar.sh` (update).

**Over USB:** same as installing: copy the new package over the old one (steps 2 and 3) and tap
"KAP Installer". Only what changed is restarted.

Over SSH, to change a single program: copy it to `/mnt/us/kap/bin/` and run
`sh /mnt/us/kap/instalar.sh`. (With the KAP app open, KAP relaunches kapd as soon as it exits:
that's why the new binary must be in place **before** restarting it, which is what the installer
does.)

## Remove

```
sh /mnt/us/kap/instalar.sh --remove
```

Stops kapd and kap-menu, gives the taps back to the Kindle and deletes `/etc/upstart/kapd.conf`.
The files stay: delete the `kap` folder over USB and, in `documents`, `KAP.sh` and
`KAP Installer.sh` (and their `.sdr` folders). Your music is not touched.

## Usage

- **Dropdown menu:** ⏮ ⏯ ⏭, tap the progress bar to jump, volume with − / + or by tapping the bar.
  The 5 icons work as always. Swipe up or tap the arrow to close the menu.
- **KAP** (library): the full app, with the tabs *Playing*, *Songs*, *Radio* and *More*.
  "Exit KAP" does not stop the music.
- **Songs tab:** *All songs* (the `music` folder and its subfolders), *Albums* (each folder with
  MP3 files) and *Playlists*. Tapping a song plays it within that view; *Play* and *Shuffle* play
  the whole view. In a playlist, *Edit* adds songs (*Add songs*), moves them (↑ ↓), removes them
  (✕), renames or deletes the playlist. Hold a song or an album to add it to a playlist.
- **Album covers:** *More → Album covers* shows the cover in the player and the albums as
  thumbnails. KAP reads the picture inside the MP3 (ID3) or a `cover.jpg`, `folder.jpg` or
  `front.jpg` (or `.png`) in the album's folder, and keeps a small copy in `kap/cache/portadas`.
- **Radio stations:** in the Radio tab, **Edit** lists your stations (tap one to play it, *Remove*
  to take it out), the suggested ones by group (*+ Add*), and *Add your own station…* (a name and
  the address of an AAC or HE-AAC stream; KAP plays it right away to test it).
- **Headphone or speaker buttons:** play, pause, next, previous.
- **Screen off:** the music keeps playing (kapd asks the Kindle to wait, like Amazon's player).
  When paused, the Kindle sleeps as usual. **Battery:** while music plays the Kindle stays awake
  and Bluetooth audio uses power all the time, so the battery drains much faster than when
  reading (a clear drop after an hour of listening is normal). Pause when you're done, or use
  the sleep timer.
- **USB mode:** when you plug in the cable, kapd pauses and releases the MP3s; when you unplug it,
  it reads the folder again.

## Files and logs on the Kindle

| File | What it is |
|---|---|
| `/mnt/us/kap/kapd.estado` | kapd's settings and last song (kept when updating). |
| `/mnt/us/kap/emisoras.txt` | Your radio stations (`name|description|url`), edited from Radio → Edit; kept when updating. |
| `/mnt/us/kap/emisoras-sugeridas.txt` | The suggested stations (tested on the PW4). |
| `/mnt/us/kap/lang` | KAP's language: `auto`, `en` or `es` (kept when updating). |
| `/mnt/us/kap/listas/` | Your playlists (`.m3u`, one song per line, relative to the music folder); kept when updating. |
| `/mnt/us/kap/cache/portadas/` | Album covers already prepared (can be deleted; KAP makes them again). |
| `/mnt/us/kap/settings.reader.lua` | Settings of the full app. |
| `/mnt/us/kap/kapd.log` | kapd's log (cleared when it passes 200 KB). |
| `/var/tmp/kap-menu.log` | kap-menu's log (in memory: lost on restart). |
| `/mnt/us/kap/arranque.log`, `crash.log` | Startup and errors of the full app. |
| `/mnt/us/kap/instalar.log` | What the last `instalar.sh` did. |
| `/var/tmp/kapd.sock` | kapd's socket: `/var/tmp/kapd.bin -c status` (or `toggle`, `next`, `prev`, `vol 50`, `seek 30`, `quit`…). |

## Troubleshooting

- **The Kindle doesn't respond to any tap.** If kap-menu stopped badly, winmgr may keep eating
  the taps: over SSH, `lipc-set-prop com.lab126.winmgr eatTapMode 0`. If in `/var/log/messages`
  every tap says `tapOffModal … media-player-bar`, it is the invisible bar of Amazon's player:
  `restart pillow` (changes no files). If nothing helps: restart (hold the power button ~40 s).
- **KAP doesn't appear in the menu.** Is it running? `pidof kap-menu.bin kapd.bin`. Look at
  `/var/tmp/kap-menu.log`. Start it by hand: `/mnt/us/kap/kap-menu.sh &`. After 5 crashes in a
  row the wrapper stops retrying (it says so in the log).
- **No sound.** If you see the "connect headphones" notice, no Bluetooth device is connected (the
  menu's Bluetooth icon shows the device name; kapd's `status` says `bt 0`). Check
  `/var/tmp/kapd.bin -c status` and `kapd.log`. A file that isn't a real MP3 (e.g. a renamed M4A)
  is skipped.
- **The menu looks mixed up or covered.** Close and open the menu; if it happens again, send a
  screenshot (`dd if=/dev/fb0 bs=1088 count=1448 > capture.raw`, 8-bit gray, 1088 wide, crop to
  1072) and `/var/tmp/kap-menu.log`.
- **Stop everything without uninstalling:** `kill $(cat /var/tmp/kap-menu.pid); /var/tmp/kapd.bin -c quit`
  (it starts again when the Kindle restarts).

## Building from source (on a Windows PC)

Tools: **Zig 0.17** (on the PATH, in `~/tools/zig-*/` or its path in the `ZIG` variable),
**Python 3 with Pillow**, the Noto fonts from `koreader_2510/fonts/noto`, **Git Bash** (for the
`compilar.sh` scripts) and **LuaJIT** for the tests.
Everything is built static (musl): it doesn't depend on the Kindle's libraries.

| Part | Source | Command (from the project folder) | Output |
|---|---|---|---|
| kapd | `nativo/kapd/kapd.c` | `python nativo/kapd/armar.py` | `kap/bin/kapd` |
| kap-menu | `nativo/kapmenu/kapmenu.c` | `python -X utf8 nativo/kapmenu/armar.py` | `kap/bin/kap-menu` |
| MP3 | `mp3dec/kap-mp3dec.c` (minimp3) | `sh mp3dec/compilar.sh` | `kap/bin/kap-mp3dec` |
| AAC (radio) | `aacdec/kap-aacdec.c` + `faad2/` | `sh aacdec/compilar.sh` | `kap/bin/kap-aacdec` |
| Full app | `kap/app/*.lua` | (Lua: not compiled) | — |
| App texts | `kap/app/kap_es.lua` (English → Spanish) | (Lua) | — |
| KAP.sh icon | `logo/` | `python logo/icono_lanzador.py` | `documents/KAP.sh` |
| KAP Installer (icon and launcher) | `logo/icono_instalador.py` | `python -X utf8 logo/icono_instalador.py` | `documents/KAP Installer.sh` |

`kap/` is exactly the tree that is installed in `/mnt/us/kap`.

**Tests:**

```
luajit pruebas/kap_prueba.lua        (on the PC)
luajit pruebas/kap_wifi_prueba.lua   (on the PC)
BSH_DIR=<empty temp folder> luajit pruebas/kap_listas_prueba.lua   (on the PC)
```

kapd is tested **on the Kindle**, without sound and without touching the running KAP (fake
decoders, its own socket):

```
scp -O kap/bin/kapd nativo/kapd/pruebas/prueba.sh root@<ip>:/var/tmp/
ssh root@<ip> 'sh /var/tmp/prueba.sh /var/tmp/kapd'
```

kap-menu can be checked without touching the screen with `KAPMENU_VOLCAR=out.raw kap-menu capture.raw`
(it composes over a capture of the open menu; `KAPMENU_IDIOMA=en` or `es` picks the language).

**Package:** `python -X utf8 empaquetar.py` (checks that nothing is missing).

## Licenses

- KAP code: this project.
- **minimp3** (MP3 decoder): CC0 / public domain (`mp3dec/LICENSE-minimp3`).
- **FAAD2 2.11.4** (AAC decoder, inside `kap-aacdec`): GPL v2 or later
  (`aacdec/faad2/COPYING`). When distributing `kap-aacdec` its source code must be offered
  (`aacdec/`); the credit is in "About KAP".
- **Inter** (the app's font, `kap/app/fonts/`): SIL Open Font License 1.1.
- **Noto Sans** (dropdown menu font): SIL Open Font License 1.1.
- **KOReader** (AGPL v3): KAP uses the one already installed on the Kindle; it doesn't ship or
  modify it.
