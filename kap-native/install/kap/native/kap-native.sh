#!/bin/sh
# KAP Native: the KAP app built in C with LVGL (no KOReader).
# Pauses the Kindle's own UI, runs the app full screen and gives the UI back on exit.
# The music is played by kapd (installed with KAP); this app is a remote control for it.

DIR="/mnt/us/kap/native"
LOG="${DIR}/kap-native.log"
cd "${DIR}" || exit 1

# Opened from the library: don't let its close signal kill us halfway
trap "" TERM

# kapd normally starts with the Kindle; start it if it isn't running
if [ ! -S /var/tmp/kapd.sock ]; then
    start kapd >/dev/null 2>&1
    sleep 2
fi

PILLOW_OFF="no"
AWESOME_STOPPED="no"
BARRA_STOPPED="no"
# cvm (Amazon's framework) is never frozen: the power button goes through it, and with cvm
# stopped the Kindle hung on the button press until its watchdog restarted it. KOReader doesn't
# stop it either on these models. An older KAP Native may have left it stopped: resume it.
killall -CONT cvm 2>/dev/null
lipc-set-prop com.lab126.pillow disableEnablePillow disable 2>/dev/null && PILLOW_OFF="yes"
lipc-set-prop com.lab126.pillow interrogatePillow '{"pillowId": "default_status_bar", "function": "nativeBridge.hideMe();"}' 2>/dev/null
if pidof awesome >/dev/null 2>&1; then
    killall -STOP awesome 2>/dev/null && AWESOME_STOPPED="yes"
    if pidof JunoStatusBarDriver >/dev/null 2>&1; then
        killall -STOP JunoStatusBarDriver 2>/dev/null && BARRA_STOPPED="yes"
    fi
fi
# No preventScreenSaver: the Kindle sleeps as usual (cover, power button, timeout). The app
# listens to powerd, draws its own sleep screen and stays open; kapd keeps the music playing.
# Older versions set it: clear it in case one was left behind.
lipc-set-prop com.lab126.powerd preventScreenSaver 0 2>/dev/null
usleep 400000 2>/dev/null || sleep 1

# Local time: musl doesn't read /etc/localtime; POSIX TZ (sign inverted)
TZ=$(date +%z | awk '{s=substr($0,1,1); printf "LOC%s%d:%s", (s=="-"?"+":"-"), substr($0,2,2)+0, substr($0,4,2)}')
export TZ

echo "--- $(date) ---" >>"${LOG}"
"${DIR}/kap-native" >>"${LOG}" 2>&1
echo "exit: $?" >>"${LOG}"

lipc-set-prop com.lab126.powerd preventScreenSaver 0 2>/dev/null
[ "${BARRA_STOPPED}" = "yes" ] && killall -CONT JunoStatusBarDriver 2>/dev/null
[ "${AWESOME_STOPPED}" = "yes" ] && killall -CONT awesome 2>/dev/null
if [ "${PILLOW_OFF}" = "yes" ]; then
    lipc-set-prop com.lab126.pillow disableEnablePillow enable 2>/dev/null
    lipc-set-prop com.lab126.pillow interrogatePillow '{"pillowId": "default_status_bar", "function": "nativeBridge.showMe();"}' 2>/dev/null
    lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home 2>/dev/null
fi
exit 0
