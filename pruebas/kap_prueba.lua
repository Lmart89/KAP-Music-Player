-- Pruebas de KAP en el PC (sin Kindle): la interfaz de kapd y la biblioteca con el sistema simulado.
-- luajit pw4/pruebas/kap_prueba.lua   (desde la carpeta del proyecto)
-- desde la carpeta del proyecto (pw4/kap) o desde la raíz del repositorio de KAP (kap/)
package.path = "pw4/kap/app/?.lua;kap/app/?.lua;" .. package.path
local fallos, total = 0, 0
local function ok(c, msg)
    total = total + 1
    if not c then fallos = fallos + 1 print("FALLA: " .. msg) end
end

-- kap_musica: la interfaz de kapd, con un kapd simulado y KOReader simulado
local tareas = {}
package.loaded["ui/uimanager"] = {
    scheduleIn = function(_, _s, f) tareas[#tareas + 1] = f end,
    unschedule = function() end,
    getNthTopWidget = function() return nil end,
    show = function() end,
}
package.loaded["logger"] = { warn = function() end, info = function() end }
package.loaded["ffi/util"] = { template = function(t, ...) local a = { ... } return (t:gsub("%%(%d)", function(i) return tostring(a[tonumber(i)]) end)) end }
local archivos = { "03 Tres.mp3", "01 Uno.mp3", "02 Dos.MP3", "notas.txt" }
package.loaded["libs/libkoreader-lfs"] = {
    dir = function() local i = 0 return function() i = i + 1 return archivos[i] end end,
    attributes = function(_p) return { mode = "file", size = 1000 } end,
}
local anunciado = nil
package.loaded["ui/widget/infomessage"] = { new = function(_, o) anunciado = o.text return o end }
package.loaded["kap_mp3"] = { parse = function() return { dur = 200 } end }
local ajustes = { kap = { vol = 55, repeat_mode = "one", last = { path = "/mnt/us/music/02 Dos.MP3", pos = 42 } } }
G_reader_settings = { readSetting = function(_, k) return ajustes[k] end, saveSetting = function(_, k, v) ajustes[k] = v end }

local Mu = require("kap_musica")
local M_ = "/mnt/us/music/"
local kapd = { vivo = false, state = "paused", path = M_ .. "01 Uno.mp3", fresh = "1", vol = "70",
    ["repeat"] = "all", shuffle = "0", sleep = "0", pos = "12.5", dur = "180.0", count = "3",
    folder = "/mnt/us/music", next = { M_ .. "02 Dos.MP3", M_ .. "03 Tres.mp3" } }
local enviadas, arranco, reloj_t = {}, false, 0
Mu.sistema = {
    rpc = function(l)
        if not kapd.vivo then return nil end
        enviadas[#enviadas + 1] = l
        if l ~= "status" then return "ok\n" end
        local t = {}
        for _k, k in ipairs{ "state", "mode", "pos", "dur", "vol", "repeat", "shuffle", "sleep", "folder", "fresh",
            "last_station", "path", "index", "count", "station", "bt", "error" } do
            if kapd[k] then t[#t + 1] = k .. " " .. kapd[k] end
        end
        for _k, n in ipairs(kapd.next) do t[#t + 1] = "next " .. n end
        t[#t + 1] = "end"
        return table.concat(t, "\n") .. "\n"
    end,
    arrancar = function() arranco = true kapd.vivo = true end,
    programar = function(_s, f) tareas[#tareas + 1] = f end,
    cancelar = function() end,
    reloj = function() return reloj_t end,
    leerEmisoras = function() return "# emisoras\nEmisora A|info A|http://a\nEmisora B|info B|http://b\n" end,
}
local function enviada(t) for _k, l in ipairs(enviadas) do if l == t then return true end end return false end

local l = Mu.songs()
ok(arranco, "si kapd no corre, lo arranca")
ok(#l == 3 and l[1].title == "Uno" and l[3].title == "Tres", "lista ordenada y títulos sin número de pista")
Mu.loadLast()
ok(enviada("vol 55") and enviada("repeat one") and enviada("last 42 " .. M_ .. "02 Dos.MP3"),
    "la primera vez le pasa a kapd los ajustes viejos de KOReader")
kapd.fresh = "0"
ok(select(2, Mu.current()) == 1, "la actual la dice kapd (por la ruta)")
local s = Mu.status()
ok(s.state == "paused" and s.pos == 12.5 and s.dur == 180, "estado de kapd")
local up = Mu.upNext(3)
ok(#up == 2 and up[1].index == 2 and up[2].song.title == "Tres", "a continuación: las que dice kapd")
enviadas = {}
Mu.play(2, 30)
ok(enviada("play 30 " .. M_ .. "02 Dos.MP3"), "play manda la ruta y el segundo")
Mu.volume(150)
ok(enviada("vol 100"), "volumen hasta 100")
Mu.sleepIn(15)
ok(enviada("sleep 15"), "temporizador")
kapd.sleep = "14" reloj_t = 1
ok(Mu.sleepLeft() == 14, "minutos que quedan")
local st_l = Mu.stations()
ok(#st_l == 2 and st_l[2].name == "Emisora B" and st_l[2].url == "http://b", "emisoras de emisoras.txt")
kapd.station, kapd.path, kapd.mode, kapd.state = "2", nil, "radio", "connecting" reloj_t = 2
ok(select(2, Mu.station()) == 2 and Mu.playing() and Mu.badge(), "radio en kapd: conectando cuenta como sonando")

-- editar la lista de emisoras (el archivo simulado)
local archivo_emisoras = "# emisoras\nEmisora A|info A|http://a\nEmisora B|info B|http://b\n"
Mu.sistema.leerEmisoras = function(nombre)
    if nombre == "emisoras-sugeridas.txt" then
        return "# sugeridas\n## Grupo 1\n+Emisora A|info A|http://a\nEmisora C|info C|http://c\n\n## Grupo 2\nEmisora D|x · AAC|https://d\n"
    end
    return archivo_emisoras
end
Mu.sistema.escribirEmisoras = function(t) archivo_emisoras = t return true end
Mu._stations = nil
local sug = Mu.suggested()
ok(#sug == 2 and sug[1].group == "Grupo 1" and #sug[1].stations == 2 and sug[1].stations[1].name == "Emisora A"
    and sug[2].stations[1].url == "https://d", "sugeridas por grupos (el + no queda en el nombre)")
enviadas = {}
ok(Mu.addStation(sug[1].stations[2]) and #Mu.stations() == 3 and Mu.stations()[3].name == "Emisora C", "añade una sugerida al final")
ok(enviada("stations"), "y se lo dice a kapd")
ok(Mu.addStation(sug[1].stations[2]) and #Mu.stations() == 3, "no la repite")
ok(Mu.addStation({ name = "Mía | rara", info = "Tu emisora · AAC", url = "http://mia\n" }) and Mu.stationIndex("http://mia ") == 4,
    "una propia: sin | ni saltos de línea que rompan el archivo")
ok(Mu.removeStation("http://a") and #Mu.stations() == 3 and Mu.stations()[1].name == "Emisora B", "quita una")
ok(archivo_emisoras:find("^# KAP radio stations") and not archivo_emisoras:find("http://a|", 1, true), "el archivo queda con su cabecera")
Mu.saveStations({})
ok(#Mu.stations() == 0, "lista vacía: vacía (no vuelven las de fábrica)")
archivo_emisoras = nil Mu._stations = nil
ok(#Mu.stations() == 2 and Mu.stations()[1].name == "Radio Swiss Classic", "sin archivo: las de fábrica")
archivo_emisoras = "# emisoras\nEmisora A|info A|http://a\nEmisora B|info B|http://b\n" Mu._stations = nil
local avisos = {}
local escucha = function(c) avisos[#avisos + 1] = c end
Mu.listen(escucha)
kapd.station, kapd.path, kapd.mode, kapd.state = nil, M_ .. "03 Tres.mp3", "file", "playing" reloj_t = 3
tareas = {}
Mu.loadLast() -- el estado que ya vieron las pantallas
kapd.path = M_ .. "01 Uno.mp3" reloj_t = 4 -- kapd pasó sola a la siguiente
avisos = {}
local hb = nil
Mu.sistema.programar = function(_s, f) hb = f end
Mu.listen(escucha)
hb()
ok(avisos[1] == "track", "el latido avisa cuando kapd cambia de canción sola: " .. tostring(avisos[1]))
ok(anunciado and anunciado:find("Uno", 1, true), "y muestra «Sonando: Uno»")
-- sin Bluetooth kapd no suena y dice «bt 0»: la app avisa que conecte los auriculares
local AVISO = "Conecta auriculares Bluetooth para reproducir música."
anunciado = nil
kapd.bt, kapd.state, kapd.error = "0", "paused", AVISO
Mu.toggle()
ok(anunciado and anunciado:find(AVISO, 1, true), "sin Bluetooth: ▶ avisa que conecte los auriculares")
anunciado = nil
Mu.volume(40)
ok(anunciado == nil, "sin Bluetooth: el volumen no avisa")
kapd.bt, kapd.state, kapd.error = "1", "playing", nil
Mu.toggle() -- conectado y sonando (lo que ya vieron las pantallas)
ok(anunciado == nil, "con Bluetooth no avisa")
kapd.bt, kapd.state, kapd.error = "0", "paused", AVISO
hb()
ok(anunciado and anunciado:find(AVISO, 1, true), "se desconecta sonando: el latido avisa por qué se pausó")
kapd.bt, kapd.error = "1", nil
enviadas = {}
Mu.shutdown()
ok(#enviadas == 0, "al salir de KAP no se detiene la música")
Mu.forget(escucha)

-- aparatos Bluetooth (salida real de lipc-hash-prop com.lab126.btfd ListPaired en el PW4)
local App = require("kap_app")
local ap = App.leerAparatos('Hash Index: 0\n\tbd_name = "Azzorti"\n\tbd_address = "12:11:69:48:E1:E4"\n'
    .. '\tclass_of_device = "Audio/Video"\n\trssi = (-47)\n\tis_paired = (1)\n\tis_connected = (1)\n\n'
    .. 'Hash Index: 1\n\tbd_name = ""\n\tbd_address = "AA:BB:CC:DD:EE:FF"\n\tis_connected = (0)\n'
    .. 'Hash Index: 2\n\tbd_name = "malo"\n\tbd_address = "x; reboot"\n')
ok(#ap == 2 and ap[1].nombre == "Azzorti" and ap[1].direccion == "12:11:69:48:E1:E4" and ap[1].conectado, "lee el aparato conectado")
ok(ap[2].nombre == "AA:BB:CC:DD:EE:FF" and not ap[2].conectado, "sin nombre: la dirección")
ok(not App.bluetoothOrden("Connect", "x; reboot") and not App.bluetoothOrden("Unbond", "AA:BB:CC:DD:EE:FF"), "solo direcciones y órdenes válidas")

-- ahorro de luz
local Luz = require("kap_luz")
local t_luz, hw = 0, 15
local pd = { fl_intensity = 15 }
function pd:frontlightIntensityHW() return hw end
function pd:setIntensityHW(n) hw = n end
Luz.sistema = {
    ahora = function() return t_luz end,
    programar = function() end,
    powerd = function() return pd end,
    nivelKOReader = function(n) return n + 1 end, -- PW4: escalón extra
}
Luz.ultimo = 0
t_luz = 59 Luz.revisar()
ok(hw == 15 and not Luz.bajada, "antes del minuto no baja")
t_luz = 61 Luz.revisar()
ok(hw == 5 and Luz.bajada and pd.fl_intensity == 15, "al minuto baja al 4 del Kindle sin tocar el configurado")
t_luz = 70
ok(Luz.gesto() and hw == 15 and not Luz.bajada, "el primer toque la devuelve y se come")
t_luz = 70.5
ok(Luz.gesto(), "el resto de ese toque también se come")
t_luz = 71
ok(not Luz.gesto(), "los toques siguientes funcionan")
t_luz = 140 Luz.revisar() hw = 0 -- se durmió: KOReader la apagó
t_luz = 150
ok(not Luz.gesto() and not Luz.bajada and hw == 0, "si otro la cambió no se toca ni se come el toque")
hw, pd.fl_intensity, Luz.ultimo = 3, 3, 0
t_luz = 300 Luz.revisar()
ok(hw == 3 and not Luz.bajada, "si ya está más baja no hace nada")

print(string.format("%d de %d pruebas bien", total - fallos, total))
os.exit(fallos == 0 and 0 or 1)
