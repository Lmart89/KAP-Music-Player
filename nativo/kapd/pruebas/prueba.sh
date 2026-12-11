#!/bin/sh
# Prueba de kapd en el Kindle, sin sonido: decodificadores falsos (cada «canción» dura 3 s).
#   sh prueba.sh /ruta/a/kapd
KAPD="$1"
D=/var/tmp/kapd-prueba
rm -rf "$D"; mkdir -p "$D/bin" "$D/music" "$D/tmp"
# aislada de KAP: sus propios archivos de trabajo y sin avisos a powerd ni btfd
export KAPD_TMP="$D/tmp" KAPD_SIN_LIPC=1
# eventos de powerd falsos: se escriben en $D/eventos; los aplazamientos quedan en $D/aplazos
: >"$D/eventos"
export KAPD_EVENTOS="exec tail -n 0 -f $D/eventos" KAPD_APLAZAR="echo aplazo >>$D/aplazos"
for n in "03 Tres" "01 Uno" "02 Dos"; do : >"$D/music/$n.mp3"; done
: >"$D/music/notas.txt"
cat >"$D/bin/kap-mp3dec" <<'EOF'
#!/bin/sh
[ "$1" = "-i" ] && echo "44100 2 3000 128"
EOF
cat >"$D/bin/kap-play.sh" <<'EOF'
#!/bin/sh
echo "$$" >"$6"; echo "$1 $2" >>/var/tmp/kapd-prueba/sonadas; sleep 3
EOF
cat >"$D/bin/kap-radio.sh" <<'EOF'
#!/bin/sh
echo "$$" >"$3"; echo sonando >"$4"; echo "$1" >>/var/tmp/kapd-prueba/sonadas; sleep 100
EOF
chmod +x "$D/bin/"*
printf '# prueba\nEmisora A|info A|http://a\nEmisora B|info B|http://b\n' >"$D/emisoras.txt"
printf 'folder=%s/music\nrepeat=off\n' "$D" >"$D/kapd.estado"

bien=0; mal=0
probar() { # descripción, condición
    if eval "$2"; then bien=$((bien + 1)); echo "  ok   $1"; else mal=$((mal + 1)); echo "  FALLA $1"; fi
}
c() { "$KAPD" -c "$@"; }
campo() { c status | sed -n "s/^$1 //p" | head -1; }

"$KAPD" -c quit >/dev/null 2>&1; sleep 1
"$KAPD" -d "$D"; sleep 1
echo "== estado inicial"; c status | sed 's/^/     /'
probar "lee 3 MP3 (no el .txt)" '[ "$(campo count)" = 3 ]'
probar "empieza detenido" '[ "$(campo state)" = stopped ]'
c play 0 "$D/music/01 Uno.mp3" >/dev/null
probar "suena la 1" '[ "$(campo state)" = playing ] && [ "$(campo index)" = 1 ]'
probar "a continuación: 2 y 3 en orden" '[ "$(c status | grep -c "^next ")" = 2 ] && c status | grep -q "^next .*02 Dos"'
sleep 4
probar "al terminar pasa sola a la 2 (sin interfaz)" '[ "$(campo index)" = 2 ]'
c toggle >/dev/null
probar "pausa" '[ "$(campo state)" = paused ]'
c toggle >/dev/null
probar "continúa" '[ "$(campo state)" = playing ]'
c next >/dev/null
probar "siguiente: la 3" '[ "$(campo index)" = 3 ]'
sleep 4
probar "repetir no: al final se detiene" '[ "$(campo state)" = stopped ]'
c repeat one >/dev/null; c play 0 "$D/music/02 Dos.mp3" >/dev/null; sleep 4
probar "repetir una: vuelve a la 2" '[ "$(campo index)" = 2 ] && [ "$(campo state)" = playing ]'
c vol 130 >/dev/null
probar "volumen máximo 100 y archivo" '[ "$(campo vol)" = 100 ] && [ "$(cat "$D/tmp/kap.vol")" = 100 ]'
c station 2 >/dev/null; sleep 2
probar "radio: emisora 2 en vivo" '[ "$(campo mode)" = radio ] && [ "$(campo station)" = 2 ] && [ "$(campo state)" = playing ]'
probar "radio: dice el nombre de la emisora" '[ "$(campo station_name)" = "Emisora B" ]'
c next >/dev/null; sleep 1
probar "siguiente emisora da la vuelta a la 1" '[ "$(campo station)" = 1 ]'
printf 'Emisora C|info C|http://c\nEmisora A|info A|http://a\n' >"$D/emisoras.txt"; c stations >/dev/null
probar "stations: la emisora sigue con su nuevo índice" '[ "$(campo station)" = 2 ] && [ "$(campo station_name)" = "Emisora A" ] && [ "$(campo mode)" = radio ]'
printf 'Emisora C|info C|http://c\n' >"$D/emisoras.txt"; c stations >/dev/null
probar "stations: si la quitan, se detiene" '[ -z "$(campo station)" ] && [ "$(campo state)" = stopped ]'
printf '# prueba\nEmisora A|info A|http://a\nEmisora B|info B|http://b\n' >"$D/emisoras.txt"; c stations >/dev/null
c station 1 >/dev/null; sleep 1
c play 0 "$D/music/01 Uno.mp3" >/dev/null
probar "una canción quita la radio" '[ "$(campo mode)" = file ] && [ -z "$(campo station)" ]'
c sleep 5 >/dev/null
probar "temporizador: 5 min" '[ "$(campo sleep)" = 5 ]'
c stop >/dev/null
probar "detener" '[ "$(campo state)" = stopped ] && [ -z "$(campo path)" ]'
probar "recuerda la última y ajustes" 'grep -q "^last_path=.*01 Uno" "$D/kapd.estado" && grep -q "^vol=100" "$D/kapd.estado"'
probar "orden desconocida" 'c bla | grep -q "^error"'
c quit >/dev/null; sleep 1
"$KAPD" -d "$D"; sleep 1
probar "al volver a arrancar carga la última en pausa" '[ "$(campo state)" = paused ] && [ "$(campo index)" = 1 ]'
# el reproductor se corta antes del final (otro proceso lo mató): pausa ahí, no salta
printf '#!/bin/sh
[ "$1" = "-i" ] && echo "44100 2 30000 128"
' >"$D/bin/kap-mp3dec"
c play 0 "$D/music/01 Uno.mp3" >/dev/null; sleep 5
probar "cortado desde fuera: queda en pausa en la misma, donde iba" '[ "$(campo state)" = paused ] && [ "$(campo index)" = 1 ] && [ "$(campo pos | cut -d. -f1)" -ge 2 ]'
# powerd: con la pantalla apagada avisa readyToSuspend; si suena se aplaza, si no, no
c play 0 "$D/music/01 Uno.mp3" >/dev/null; sleep 1
echo "readyToSuspend 10" >>"$D/eventos"; sleep 2
probar "sonando: aplaza la suspensión" '[ "$(wc -l <"$D/aplazos" 2>/dev/null)" = 1 ] && grep -q "suena, que espere" "$D/kapd.log"'
sleep 2
echo "readyToSuspend 10" >>"$D/eventos"; sleep 2
probar "en pausa: no aplaza" '[ "$(wc -l <"$D/aplazos")" = 1 ] && grep -q "no suena, que suspenda" "$D/kapd.log"'
# el sonido se atasca (sin Bluetooth): el decodificador no gasta CPU → pausa a los 12 s
cat >"$D/bin/kap-play.sh" <<'EOF'
#!/bin/sh
echo "$$" >"$6"; "$(dirname "$0")/kap-mp3dec" "$(cat /var/tmp/kapd-prueba/modo)"
EOF
cat >"$D/bin/kap-mp3dec" <<'EOF'
#!/bin/sh
[ "$1" = "-i" ] && { echo "44100 2 60000 128"; exit 0; }
if [ "$1" = gira ]; then f=$(($(date +%s) + 18)); while [ "$(date +%s)" -lt "$f" ]; do :; done; exit 0; fi
sleep 40
EOF
echo quieto >"$D/modo"
c play 0 "$D/music/02 Dos.mp3" >/dev/null; sleep 16
probar "atascado: en pausa (no suena para siempre)" '[ "$(campo state)" = paused ] && grep -q "el sonido no avanza" "$D/kapd.log"'
echo gira >"$D/modo"
c play 0 "$D/music/02 Dos.mp3" >/dev/null; sleep 16
probar "decodificando: sigue sonando" '[ "$(campo state)" = playing ]'
# botones Bluetooth (btfd: BTavrcpCommand 0 pausa, 1 reproducir, 3 siguiente, 4 anterior)
b() { echo "BTavrcpCommand $1" >>"$D/eventos"; sleep 2; }
c play 0 "$D/music/02 Dos.mp3" >/dev/null; sleep 1
b 0; probar "botón pausa" '[ "$(campo state)" = paused ]'
b 0; probar "pausa otra vez: sigue en pausa (no alterna)" '[ "$(campo state)" = paused ]'
b 1; probar "botón reproducir" '[ "$(campo state)" = playing ] && [ "$(campo index)" = 2 ]'
b 1; probar "reproducir otra vez: sigue sonando la misma" '[ "$(campo state)" = playing ] && [ "$(campo index)" = 2 ]'
b 3; probar "botón siguiente" '[ "$(campo index)" = 3 ]'
b 4; probar "botón anterior" '[ "$(campo index)" = 2 ]'
b 9; probar "botón desconocido: solo lo anota" 'grep -q "botón Bluetooth 9: sin uso" "$D/kapd.log" && [ "$(campo state)" = playing ]'
c stop >/dev/null
b 1; probar "reproducir estando detenido: vuelve la última" '[ "$(campo state)" = playing ] && [ "$(campo index)" = 2 ]'
c stop >/dev/null
# un archivo que no es MP3 (p. ej. M4A con nombre .mp3): se salta
cat >"$D/bin/kap-mp3dec" <<'EOF'
#!/bin/sh
[ "$1" = "-i" ] && { case "$2" in *Dos*) exit 1;; esac; echo "44100 2 60000 128"; exit 0; }
sleep 40
EOF
echo quieto >"$D/modo"
c play 0 "$D/music/01 Uno.mp3" >/dev/null; sleep 1; c next >/dev/null; sleep 1
probar "siguiente salta el archivo que no se lee" '[ "$(campo index)" = 3 ] && [ "$(campo state)" = playing ] && grep -q "se salta" "$D/kapd.log"'
c play 0 "$D/music/02 Dos.mp3" >/dev/null
probar "elegido a mano y sin leer: error, no salta" '[ "$(campo state)" = error ] && [ "$(campo index)" = 2 ]'
c play 0 "$D/music/01 Uno.mp3" >/dev/null; sleep 1; c stop >/dev/null
# modo USB: al avisar volumd se pausa; al volver relee la carpeta (canciones nuevas)
c play 0 "$D/music/01 Uno.mp3" >/dev/null; sleep 1
echo "userstoreIsLikelyToUnMount" >>"$D/eventos"; sleep 2
probar "USB: pausa para soltar /mnt/us" '[ "$(campo state)" = paused ] && grep -q "USB: se suelta" "$D/kapd.log"'
: >"$D/music/04 Cuatro.mp3"
echo "userstoreUnAvailable" >>"$D/eventos"; echo "userstoreAvailable" >>"$D/eventos"; sleep 2
probar "USB: al volver ve la canción nueva y sigue en pausa en la misma" '[ "$(campo count)" = 4 ] && [ "$(campo state)" = paused ] && [ "$(campo index)" = 1 ]'
c stop >/dev/null
# Bluetooth (btfd BTstate: 1 sin aparato, 2 conectado): sin aparato no suena nada y se avisa
echo "BTstateChanged 1" >>"$D/eventos"; sleep 2
c play 0 "$D/music/01 Uno.mp3" >/dev/null
probar "sin Bluetooth: no suena, queda elegida en pausa con el aviso" '[ "$(campo state)" = paused ] && [ "$(campo bt)" = 0 ] && campo error | grep -q "Bluetooth" && [ "$(campo index)" = 1 ]'
n=$(wc -l <"$D/sonadas"); c toggle >/dev/null; c next >/dev/null; c station 1 >/dev/null
probar "sin Bluetooth: ni ▶, ni siguiente, ni la radio lanzan nada" '[ "$(wc -l <"$D/sonadas")" = "$n" ] && [ "$(campo state)" = paused ]'
echo "BTstateChanged 2" >>"$D/eventos"; sleep 2
probar "al conectar: se quita el aviso y sigue en pausa" '[ "$(campo bt)" = 1 ] && [ -z "$(campo error)" ] && [ "$(campo state)" = paused ]'
c toggle >/dev/null; sleep 1
probar "conectado: ▶ suena" 'case "$(campo state)" in playing|connecting) true;; *) false;; esac'
echo "btavDisconnected" >>"$D/eventos"; sleep 2
probar "se desconecta sonando: pausa al momento, con el aviso" '[ "$(campo state)" = paused ] && [ "$(campo bt)" = 0 ] && grep -q "se desconectó el Bluetooth" "$D/kapd.log"'
echo "BTstateChanged 2" >>"$D/eventos"; sleep 2
c stop >/dev/null
# fuentes: toda la música (con subcarpetas), una carpeta (un álbum) y una lista .m3u
mkdir -p "$D/music/Disco"; : >"$D/music/Disco/b2.mp3"; : >"$D/music/Disco/a1.mp3"
c refresh >/dev/null
probar "toda la música: incluye las subcarpetas" '[ "$(campo count)" = 6 ] && [ "$(campo source)" = all ]'
c source folder "$D/music/Disco" >/dev/null
probar "carpeta: solo sus MP3" '[ "$(campo count)" = 2 ] && [ "$(campo source)" = folder ] && [ "$(campo source_arg)" = "$D/music/Disco" ]'
c play 0 "$D/music/Disco/a1.mp3" >/dev/null; sleep 1; c next >/dev/null; sleep 1
probar "carpeta: la siguiente es del mismo álbum" '[ "$(campo path)" = "$D/music/Disco/b2.mp3" ]'
printf '#EXTM3U\nDisco/b2.mp3\n%s/music/01 Uno.mp3\nno-existe.mp3\n' "$D" >"$D/lista.m3u"
c source list "$D/lista.m3u" >/dev/null
probar "lista: sigue sonando la que está en ella (la que falta se salta)" '[ "$(campo count)" = 2 ] && [ "$(campo index)" = 1 ] && [ "$(campo state)" = playing ]'
c next >/dev/null; sleep 1
probar "lista: la siguiente, en el orden del archivo" '[ "$(campo path)" = "$D/music/01 Uno.mp3" ]'
c source folder "$D/music/Disco" >/dev/null
probar "otra fuente sin la que suena: se detiene" '[ "$(campo state)" = stopped ]'
probar "fuente mal escrita: error" 'c source folder | grep -q "^error"'
c source all >/dev/null
probar "de vuelta a toda la música (y se guarda)" '[ "$(campo count)" = 6 ] && grep -q "^source=all" "$D/kapd.estado"'
# en reposo no despierta: los cambios de contexto voluntarios no suben en 6 s
pk=$(pgrep -f "^$KAPD -d $D" | head -1)
cs() { sed -n 's/^voluntary_ctxt_switches:[^0-9]*//p' /proc/$pk/status; }
v1=$(cs); sleep 6; v2=$(cs)
probar "detenido: no despierta (antes $v1, después $v2)" '[ $((v2 - v1)) -le 1 ]'
echo "BTavrcpCommand 1" >>"$D/eventos"; sleep 2
probar "desde el reposo, un botón lo despierta y suena" '[ "$(campo state)" = playing ]'
c stop >/dev/null
c quit >/dev/null; sleep 1
probar "quit cierra el socket" '[ ! -e "$D/tmp/kapd.sock" ]'
probar "quit cierra también la escucha de powerd" '! pgrep -f "[t]ail -n 0 -f $D/eventos" >/dev/null'
pkill -f "[s]leep 40" 2>/dev/null
echo "== sonadas:"; sed 's/^/     /' "$D/sonadas"
echo "== kapd.log (últimas líneas):"; tail -6 "$D/kapd.log" | sed 's/^/     /'
echo "$bien bien, $mal mal"
