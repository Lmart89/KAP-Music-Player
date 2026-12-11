--[[--
KAP: la música, vista desde la interfaz. La lleva kapd, el servicio nativo en segundo plano
(bin/kapd): la cola, el orden, repetir, aleatorio, el temporizador, la radio y la última canción.
Aquí solo se le piden cosas por su socket Unix (/var/tmp/kapd.sock) y se lee su estado, así que
la música sigue sonando, y pasando de canción, aunque KAP se cierre.

    local Musica = require("kap_musica")
    Musica.songs()               canciones de la carpeta: { {path, name, title, size}, … }, ordenadas
    Musica.play(i, desde)  Musica.toggle()  Musica.next()  Musica.prev()
    Musica.move(s)  Musica.seek(s)  Musica.volume(v)  Musica.stop()  Musica.shutdown()
    Musica.status()              { state, pos, dur } (segundos)
    Musica.listen(f)             f(cambio) cuando algo cambia ("track", "state", "pos", "volume",
                                 "settings", "list")

Radio por internet: Musica.stations() (de emisoras.txt), Musica.playStation(i), Musica.station().
--]]--

local ffi = require("ffi")
local T = require("ffi/util").template

math.randomseed(os.time())

local DIR = os.getenv("BSH_DIR") or "/mnt/us/kap"

local Music = {
    DEFAULT_FOLDER = "/mnt/us/music",
    REPEAT_MODES = { "all", "one", "off" },
    SOCKET = "/var/tmp/kapd.sock",
}

local SETTING_DUR = "kap_duraciones" -- { ["nombre|tamaño"] = segundos } (solo para mostrar)

---------------------------------------------------------------- el socket de kapd

for _k, decl in ipairs{
    "int socket(int, int, int);",
    "int connect(int, const void *, unsigned int);",
    "int setsockopt(int, int, int, const void *, unsigned int);",
    "int close(int);",
    "struct kap_sun { unsigned short family; char path[108]; };",
    "struct kap_tv { long s; long us; };",
} do pcall(ffi.cdef, decl) end
for _k, decl in ipairs{
    "long write(int, const void *, unsigned long);",
    "long read(int, void *, unsigned long);",
} do pcall(ffi.cdef, decl) end

local function rpcSocket(linea)
    local C = ffi.C
    local fd = C.socket(1, 1, 0) -- AF_UNIX, SOCK_STREAM
    if fd < 0 then return nil end
    local a = ffi.new("struct kap_sun")
    a.family = 1
    ffi.copy(a.path, Music.SOCKET)
    -- KOReader ya declara connect(int, const struct sockaddr *, …): se pasa como void *
    if C.connect(fd, ffi.cast("void *", a), ffi.sizeof(a)) ~= 0 then
        C.close(fd)
        return nil
    end
    local tv = ffi.new("struct kap_tv", 4, 0) -- que un kapd colgado no congele la pantalla
    C.setsockopt(fd, 1, 20, ffi.cast("void *", tv), ffi.sizeof(tv)) -- SOL_SOCKET, SO_RCVTIMEO
    local s = linea .. "\n"
    C.write(fd, s, #s)
    local buf = ffi.new("char[4096]")
    local partes = {}
    while true do
        local n = tonumber(C.read(fd, buf, 4096))
        if not n or n <= 0 then break end
        partes[#partes + 1] = ffi.string(buf, n)
    end
    C.close(fd)
    return table.concat(partes)
end

local function citar(s) return "'" .. tostring(s):gsub("'", "'\\''") .. "'" end

--- Lo que toca el sistema (se cambia en las pruebas).
Music.sistema = {
    rpc = rpcSocket,
    arrancar = function()
        os.execute(citar(DIR .. "/bin/kapd") .. " -d " .. citar(DIR) .. " >/dev/null 2>&1")
        for _k = 1, 20 do
            local ok, r = pcall(rpcSocket, "status")
            if ok and r then return true end
            os.execute("usleep 100000")
        end
    end,
    programar = function(s, f) require("ui/uimanager"):scheduleIn(s, f) end,
    cancelar = function(f) require("ui/uimanager"):unschedule(f) end,
    reloj = function()
        local ok, t = pcall(require, "ui/time")
        if ok and t and t.now then return t.to_s(t.now()) end
        return os.clock()
    end,
    leerEmisoras = function(nombre)
        local f = io.open(DIR .. "/" .. (nombre or "emisoras.txt"))
        if not f then return nil end
        local t = f:read("*a")
        f:close()
        return t
    end,
    --- Escribe emisoras.txt de una vez (a un temporal y luego rename: nunca queda a medias).
    escribirEmisoras = function(texto)
        local tmp = DIR .. "/emisoras.txt.tmp"
        local f = io.open(tmp, "w")
        if not f then return false end
        local ok = f:write(texto)
        f:close()
        return ok and os.rename(tmp, DIR .. "/emisoras.txt") or false
    end,
}

--- Una orden a kapd (lo arranca si no corre). Un fallo del socket nunca debe cerrar KAP.
local function pedir(orden)
    local ok, r = pcall(Music.sistema.rpc, orden)
    if not (ok and r) then
        if not ok then require("logger").warn("[KAP] kapd:", r) end
        pcall(Music.sistema.arrancar)
        ok, r = pcall(Music.sistema.rpc, orden)
        if not ok then
            require("logger").warn("[KAP] kapd:", r)
            r = nil
        end
    end
    return r
end

--- «clave valor» por línea; las «next» van a una lista.
local function leerEstado(t)
    local s = { next = {} }
    for l in (t or ""):gmatch("[^\n]+") do
        local k, v = l:match("^(%S+) ?(.*)$")
        if k == "next" then s.next[#s.next + 1] = v
        elseif k then s[k] = v end
    end
    return s
end
Music.leerEstado = leerEstado

local st = {}      -- el último estado de kapd
local st_t = nil   -- cuándo se leyó
local visto = {}   -- el estado que ya conocen las pantallas (para avisar solo de lo nuevo)

local function estado(forzar)
    local ahora = Music.sistema.reloj()
    if forzar or not st_t or ahora - st_t > 0.25 then
        local r = pedir("status")
        if r and r:find("end", 1, true) then
            st = leerEstado(r)
            Music.conectado = true
        else
            Music.conectado = false
        end
        st_t = ahora
    end
    return st
end

---------------------------------------------------------------- avisos

local listeners = {}
local heartbeat -- abajo

local function notify(change)
    for f in pairs(listeners) do
        local ok, err = pcall(f, change)
        if not ok then require("logger").warn("[KAP] listener:", err) end
    end
    -- la insignia de la barra de arriba (♪ ▶ / ♪ ‖) de la pantalla de encima
    if change == "state" or change == "track" then
        local ok, UIManager = pcall(require, "ui/uimanager")
        local top = ok and UIManager:getNthTopWidget()
        if top and top.updateStatus then top:updateStatus() end
    end
end

local function startHeartbeat(s)
    Music.sistema.cancelar(heartbeat)
    Music.sistema.programar(s or 1, heartbeat)
end

--- Sin un aparato Bluetooth conectado kapd no suena (el Kindle no tiene parlante): lo dice «bt 0».
Music.AVISO_BT = "Connect Bluetooth headphones to play music." -- (kapd los manda en inglés)
function Music.sinBluetooth() return estado().bt == "0" end

function Music.avisarBluetooth()
    local UIManager = require("ui/uimanager")
    local InfoMessage = require("ui/widget/infomessage")
    UIManager:show(InfoMessage:new{ text = "\u{F293}  " .. require("kap_idioma").tr(estado().error or Music.AVISO_BT), timeout = 4 })
end

-- las órdenes que piden sonido: si kapd no suena por falta de Bluetooth, se avisa
local PIDE_SONIDO = { play = true, toggle = true, ["next"] = true, prev = true, station = true }

--- Manda una orden a kapd y avisa a las pantallas (el latido ya no repite el aviso).
local function orden(texto, cambio)
    local r = pedir(texto)
    estado(true)
    visto = st
    if cambio then notify(cambio) end
    startHeartbeat()
    if PIDE_SONIDO[texto:match("^%S+")] and st.bt == "0" and st.state ~= "playing"
            and st.state ~= "connecting" then
        Music.avisarBluetooth()
    end
    return r
end

function Music.listen(f)
    listeners[f] = true
    startHeartbeat()
end
function Music.forget(f) listeners[f] = nil end

---------------------------------------------------------------- canciones

function Music.folder(path)
    if path then
        orden("folder " .. path, "track")
        Music._list, Music._all, Music._carpetas = nil, nil, nil
    end
    local f = estado().folder
    return (f and f ~= "") and f or Music.DEFAULT_FOLDER
end

local function titleOf(name)
    local t = name:gsub("%.[^%.]+$", "")
    -- "01 Joy to the World" → "Joy to the World" (el número de pista de muchos discos)
    local without = t:gsub("^%d+%s*[%-%._]?%s+", "")
    if without ~= "" then t = without end
    return t
end
Music.titleOf = titleOf

---------------------------------------------------------------- la biblioteca
-- La cola de kapd sale de una «fuente»: toda la música (la carpeta de música y sus subcarpetas),
-- una carpeta (un álbum: solo sus MP3) o una lista de reproducción (un .m3u en KAP/listas). Aquí
-- se leen igual que en kapd (mismo orden), para mostrarlas.

local PROFUNDIDAD = 8
Music.PLAYLIST_DIR = DIR .. "/listas"

local function cancion(path, name, size)
    return { path = path, name = name, title = titleOf(name), size = size or 0 }
end

local function porRuta(a, b) return a.path:lower() < b.path:lower() end

--- Los MP3 de una carpeta (con profundidad > 0, también los de sus subcarpetas). En carpetas,
-- si se pasa, anota las que tienen MP3 propios: { [ruta] = cuántos }.
local function leerCarpeta(dir, profundidad, out, carpetas)
    local lfs = require("libs/libkoreader-lfs")
    local ok, iter, obj = pcall(lfs.dir, dir)
    if not ok or not iter then return out end
    for name in iter, obj do
        if name:sub(1, 1) ~= "." then
            local path = dir .. "/" .. name
            local attr = lfs.attributes(path)
            if attr and attr.mode == "directory" then
                if profundidad > 0 then leerCarpeta(path, profundidad - 1, out, carpetas) end
            elseif attr and attr.mode == "file" and name:lower():match("%.mp3$") then
                out[#out + 1] = cancion(path, name, attr.size)
                if carpetas then carpetas[dir] = (carpetas[dir] or 0) + 1 end
            end
        end
    end
    return out
end

--- Las rutas de una lista .m3u, en su orden (relativas a la carpeta de música o absolutas).
local function rutasDeLista(archivo)
    local f = io.open(archivo, "r")
    if not f then return {} end
    local t = f:read("*a") or ""
    f:close()
    t = t:gsub("^\239\187\191", "")
    local rutas = {}
    for linea in t:gmatch("[^\r\n]+") do
        local r = linea:gsub("^%s+", "")
        if r ~= "" and r:sub(1, 1) ~= "#" then
            if r:sub(1, 1) ~= "/" then r = Music.folder() .. "/" .. r end
            rutas[#rutas + 1] = r
        end
    end
    return rutas
end

--- Las canciones de una lista (las que ya no existen se saltan, como en kapd).
local function leerLista(archivo)
    local lfs = require("libs/libkoreader-lfs")
    local out = {}
    for _k, r in ipairs(rutasDeLista(archivo)) do
        local attr = lfs.attributes(r)
        if attr and attr.mode == "file" then out[#out + 1] = cancion(r, r:match("([^/]+)$") or r, attr.size) end
    end
    return out
end

--- De dónde sale la cola: "all", "folder" o "list", y la carpeta o el archivo.
function Music.source()
    local s = estado()
    local kind = s.source
    if kind ~= "folder" and kind ~= "list" then return "all", nil end
    local arg = s.source_arg
    if not arg or arg == "" then return "all", nil end
    return kind, arg
end

--- Las canciones de una fuente (sin cambiar la de kapd).
function Music.songsOf(kind, arg)
    if kind == "list" then return leerLista(arg) end
    local out = kind == "folder" and leerCarpeta(arg, 0, {}) or leerCarpeta(Music.folder(), PROFUNDIDAD, {})
    table.sort(out, porRuta)
    return out
end

--- Toda la música (para la vista «Todas» y para elegir canciones de una lista). Se recuerda.
function Music.allSongs(refresh)
    if Music._all and not refresh then return Music._all end
    local carpetas = {}
    local out = leerCarpeta(Music.folder(), PROFUNDIDAD, {}, carpetas)
    table.sort(out, porRuta)
    Music._all, Music._carpetas = out, carpetas
    return out
end

--- Los álbumes: las carpetas que tienen MP3 propios (a cualquier profundidad), por ruta.
-- { {path, name, count}, … }; la carpeta de música misma, si tiene canciones sueltas, va primero.
function Music.albums(refresh)
    if refresh or not Music._carpetas then Music.allSongs(true) end
    local raiz = Music.folder()
    local out = {}
    for path, n in pairs(Music._carpetas or {}) do
        out[#out + 1] = { path = path, name = path:match("([^/]+)/*$") or path, count = n, root = path == raiz }
    end
    table.sort(out, function(a, b)
        if a.root ~= b.root then return a.root end
        return a.path:lower() < b.path:lower()
    end)
    return out
end

---------------------------------------------------------------- listas de reproducción

local function archivoDeLista(nombre) return Music.PLAYLIST_DIR .. "/" .. nombre .. ".m3u" end
Music.playlistFile = archivoDeLista

--- Un nombre de lista válido (sin / ni caracteres raros), o nil.
function Music.cleanName(nombre)
    local n = tostring(nombre or ""):gsub("[/\\:*?\"<>|%c]", " "):gsub("%s+", " "):gsub("^%s+", ""):gsub("%s+$", "")
    if n == "" or n:sub(1, 1) == "." then return nil end
    return n
end

--- Las listas: { {name, file, count}, … } por nombre.
function Music.playlists()
    local lfs = require("libs/libkoreader-lfs")
    local out = {}
    local ok, iter, obj = pcall(lfs.dir, Music.PLAYLIST_DIR)
    if ok and iter then
        for name in iter, obj do
            local n = name:match("^(.+)%.m3u8?$")
            if n and name:sub(1, 1) ~= "." then
                local file = Music.PLAYLIST_DIR .. "/" .. name
                out[#out + 1] = { name = n, file = file, count = #rutasDeLista(file) }
            end
        end
    end
    table.sort(out, function(a, b) return a.name:lower() < b.name:lower() end)
    return out
end

function Music.playlistSongs(nombre) return leerLista(archivoDeLista(nombre)) end

--- Las rutas de una lista, tal cual (también las que ya no existen).
function Music.playlistPaths(nombre) return rutasDeLista(archivoDeLista(nombre)) end

--- Guarda una lista (rutas relativas a la carpeta de música cuando están dentro). Si es la que
-- suena, kapd la vuelve a leer.
function Music.savePlaylist(nombre, rutas)
    local lfs = require("libs/libkoreader-lfs")
    if not lfs.attributes(Music.PLAYLIST_DIR) then lfs.mkdir(Music.PLAYLIST_DIR) end
    local raiz = Music.folder() .. "/"
    local t = { "#EXTM3U\n" }
    for _k, r in ipairs(rutas) do
        if r:sub(1, #raiz) == raiz then r = r:sub(#raiz + 1) end
        t[#t + 1] = r .. "\n"
    end
    local archivo = archivoDeLista(nombre)
    local f = io.open(archivo .. ".tmp", "wb")
    if not f then return false end
    local ok = f:write(table.concat(t))
    f:close()
    if not ok then return false end
    if not os.rename(archivo .. ".tmp", archivo) then
        -- (en Windows, al probar en el PC, rename no reemplaza)
        os.remove(archivo)
        if not os.rename(archivo .. ".tmp", archivo) then return false end
    end
    local kind, arg = Music.source()
    if kind == "list" and arg == archivo then
        pedir("refresh")
        Music._list = nil
        notify("list")
    end
    return true
end

function Music.playlistExists(nombre)
    local f = io.open(archivoDeLista(nombre), "r")
    if f then f:close() return true end
    return false
end

--- Crea una lista vacía. Devuelve el nombre limpio, o nil y el motivo.
function Music.createPlaylist(nombre)
    local n = Music.cleanName(nombre)
    if not n then return nil, "name" end
    if Music.playlistExists(n) then return nil, "exists" end
    if not Music.savePlaylist(n, {}) then return nil, "write" end
    return n
end

function Music.renamePlaylist(viejo, nuevo)
    local n = Music.cleanName(nuevo)
    if not n then return nil, "name" end
    if n == viejo then return n end
    if Music.playlistExists(n) and n:lower() ~= viejo:lower() then return nil, "exists" end
    if not os.rename(archivoDeLista(viejo), archivoDeLista(n)) then return nil, "write" end
    -- si sonaba, kapd sigue con el archivo nuevo
    local kind, arg = Music.source()
    if kind == "list" and arg == archivoDeLista(viejo) then pedir("source list " .. archivoDeLista(n)) end
    return n
end

--- Elimina la lista. Si sonaba, la música sigue con toda la música.
function Music.deletePlaylist(nombre)
    local kind, arg = Music.source()
    local ok = os.remove(archivoDeLista(nombre))
    if ok and kind == "list" and arg == archivoDeLista(nombre) then
        orden("source all", "list")
        Music._list = nil
    end
    return ok and true or false
end

--- Añade canciones al final (las que ya están no se repiten). Devuelve cuántas se añadieron.
function Music.addToPlaylist(nombre, rutas)
    local actuales = Music.playlistPaths(nombre)
    local hay = {}
    for _k, r in ipairs(actuales) do hay[r] = true end
    local n = 0
    for _k, r in ipairs(rutas) do
        if not hay[r] then
            actuales[#actuales + 1] = r
            hay[r] = true
            n = n + 1
        end
    end
    if n > 0 and not Music.savePlaylist(nombre, actuales) then return nil end
    return n
end

function Music.removeFromPlaylist(nombre, ruta)
    local l = {}
    for _k, r in ipairs(Music.playlistPaths(nombre)) do
        if r ~= ruta then l[#l + 1] = r end
    end
    return Music.savePlaylist(nombre, l)
end

--- Sube (delta −1) o baja (+1) una canción en la lista; las que ya no existen no cuentan como
-- vecinas (no se ven).
function Music.movePlaylistSong(nombre, ruta, delta)
    local l = Music.playlistPaths(nombre)
    local lfs = require("libs/libkoreader-lfs")
    local i
    for k, r in ipairs(l) do if r == ruta then i = k break end end
    if not i then return false end
    local j = i + delta
    while l[j] and not lfs.attributes(l[j]) do j = j + delta end
    if not l[j] then return false end
    l[i], l[j] = l[j], l[i]
    return Music.savePlaylist(nombre, l)
end

--- Canciones MP3 de la fuente que suena, en el orden de kapd. Con refresh, se vuelve a leer.
function Music.songs(refresh)
    if Music._list and not refresh then return Music._list end
    local found = Music.songsOf(Music.source())
    local list = Music._list
    if list and #list == #found then
        local igual = true
        for i, c in ipairs(found) do if list[i].path ~= c.path then igual = false break end end
        if igual then return list end
    end
    Music._list = found
    return found
end

--- Vuelve a leer la carpeta (se subieron o eliminaron canciones); kapd también.
function Music.refresh()
    local antes = Music._list
    Music.songs(true)
    Music.allSongs(true)
    pedir("refresh")
    if Music._list ~= antes then notify("list") end
end

local durations = nil

--- Duración en segundos (de la cabecera; se recuerda por nombre y tamaño).
function Music.duration(c)
    durations = durations or G_reader_settings:readSetting(SETTING_DUR) or {}
    local key = c.name .. "|" .. tostring(c.size)
    if not durations[key] then
        local info = require("kap_mp3").parse(c.path)
        durations[key] = info and math.floor(info.dur + 0.5) or 0
        Music._dur_changed = true
    end
    return durations[key]
end

--- Suma de las duraciones conocidas y si se conocen todas.
function Music.total()
    local t, all = 0, true
    durations = durations or G_reader_settings:readSetting(SETTING_DUR) or {}
    for _k, c in ipairs(Music.songs()) do
        local d = durations[c.name .. "|" .. tostring(c.size)]
        if d then t = t + d else all = false end
    end
    return t, all
end

function Music.saveDurations()
    if Music._dur_changed and durations then
        G_reader_settings:saveSetting(SETTING_DUR, durations)
        Music._dur_changed = false
    end
end

local function indiceDe(path)
    if not path then return nil end
    for _pase = 1, 2 do
        for i, c in ipairs(Music.songs(_pase == 2)) do
            if c.path == path then return i, c end
        end
    end
end

function Music.current()
    local i, c = indiceDe(estado().path)
    return c, i
end

--- Las n canciones que siguen a la actual (las dice kapd).
function Music.upNext(n)
    local res = {}
    for _k, path in ipairs(estado().next or {}) do
        if #res >= n then break end
        local i, c = indiceDe(path)
        if i then res[#res + 1] = { index = i, song = c } end
    end
    return res
end

---------------------------------------------------------------- radio por internet

-- Si falta emisoras.txt: las marcadas «+» en emisoras-sugeridas.txt (probadas en el PW4).
Music.STATIONS = {
    { name = "Radio Swiss Classic", info = "SRG SSR · AAC 96 kbps", url = "http://stream.srg-ssr.ch/m/rsc_de/aacp_96" },
    { name = "Radio Paradise", info = "Radio Paradise · AAC 128 kbps", url = "http://stream.radioparadise.com/aac-128" },
}

function Music.stations()
    if Music._stations then return Music._stations end
    local l = {}
    local texto = Music.sistema.leerEmisoras()
    for linea in (texto or ""):gmatch("[^\r\n]+") do
        if linea:sub(1, 1) ~= "#" then
            local nombre, info, url = linea:match("^([^|]+)|([^|]*)|(.+)$")
            if nombre then l[#l + 1] = { name = nombre, info = info, url = url, codec = "aac" } end
        end
    end
    if not texto then l = Music.STATIONS end -- (sin el archivo; vacío es vacío: el usuario las quitó)
    Music._stations = l
    return l
end

--- Las emisoras sugeridas (emisoras-sugeridas.txt): { {group = "Christian", stations = {…}}, … }.
function Music.suggested()
    local grupos, actual = {}, nil
    for linea in (Music.sistema.leerEmisoras("emisoras-sugeridas.txt") or ""):gmatch("[^\r\n]+") do
        local g = linea:match("^##%s*(.-)%s*$")
        if g then
            actual = { group = g, stations = {} }
            grupos[#grupos + 1] = actual
        elseif linea:sub(1, 1) ~= "#" then
            local nombre, info, url = linea:gsub("^%+", ""):match("^([^|]+)|([^|]*)|(.+)$")
            if nombre then
                if not actual then
                    actual = { group = "", stations = {} }
                    grupos[#grupos + 1] = actual
                end
                actual.stations[#actual.stations + 1] = { name = nombre, info = info, url = url, codec = "aac" }
            end
        end
    end
    return grupos
end

--- ¿Está esta URL en la lista del usuario? Su índice, o nil.
function Music.stationIndex(url)
    for i, s in ipairs(Music.stations()) do
        if s.url == url then return i end
    end
end

local CABECERA_EMISORAS = "# KAP radio stations: name|info|url (one per line; # starts a comment).\n"
    .. "# Edited by KAP (Radio → Edit). Streams must be AAC or HE-AAC, over http or https.\n"

--- Guarda la lista del usuario y se lo dice a kapd (la emisora que suena sigue, si sigue en la lista).
function Music.saveStations(lista)
    local t = { CABECERA_EMISORAS }
    for _k, st in ipairs(lista) do
        local limpio = function(v) return (tostring(v or ""):gsub("[|\r\n]", " ")) end
        t[#t + 1] = limpio(st.name) .. "|" .. limpio(st.info) .. "|" .. limpio(st.url) .. "\n"
    end
    if not Music.sistema.escribirEmisoras(table.concat(t)) then return false end
    Music._stations = nil
    orden("stations", "stations")
    return true
end

function Music.addStation(st)
    if Music.stationIndex(st.url) then return true end
    local l = {}
    for _k, s in ipairs(Music.stations()) do l[#l + 1] = s end
    l[#l + 1] = st
    return Music.saveStations(l)
end

function Music.removeStation(url)
    local l = {}
    for _k, s in ipairs(Music.stations()) do
        if s.url ~= url then l[#l + 1] = s end
    end
    return Music.saveStations(l)
end

--- La emisora puesta y su índice en Music.stations(), o nil.
function Music.station()
    local n = tonumber(estado().station)
    if not n then return nil end
    return Music.stations()[n], n
end

--- Índice de la última emisora escuchada (para que «Radio» empiece ahí).
function Music.lastStation()
    local url = estado().last_station
    for i, s in ipairs(Music.stations()) do
        if s.url == url then return i end
    end
    return 1
end

--- Pone la emisora i (o una tabla de emisora). Reemplaza a la música local.
function Music.playStation(i)
    if type(i) == "table" then
        for k, s in ipairs(Music.stations()) do if s.url == i.url then i = k end end
    end
    if type(i) ~= "number" then return end
    orden("station " .. i, "track")
end

---------------------------------------------------------------- estado y acciones

function Music.status()
    local s = estado()
    return { state = s.state or "stopped", pos = tonumber(s.pos) or 0, dur = tonumber(s.dur) or 0, error = s.error }
end

function Music.active()
    local s = Music.status()
    if Music.station() then return s.state == "playing" or s.state == "paused" or s.state == "connecting" end
    return estado().path ~= nil and (s.state == "playing" or s.state == "paused")
end

function Music.playing()
    local s = Music.status()
    if Music.station() then return s.state == "playing" or s.state == "connecting" end
    return estado().path ~= nil and s.state == "playing"
end

--- Reproduce la canción i de la lista (desde el segundo «from»).
function Music.play(i, from)
    local c = Music.songs()[i]
    if not c then return end
    orden(string.format("play %d %s", math.floor(from or 0), c.path), "track")
end

function Music.toggle() orden("toggle", "state") end

function Music.pause()
    if Music.playing() then orden("pause", "state") end
end

--- Siguiente en el orden (al terminar una canción, kapd pasa solo a la siguiente).
function Music.next() orden("next", "track") end

--- Anterior; con más de 3 s sonados, vuelve al principio de la misma.
function Music.prev() orden("prev", "track") end

function Music.seek(sec) orden("seek " .. math.floor(math.max(0, sec)), "pos") end

function Music.move(delta) orden("move " .. math.floor(delta), "pos") end

function Music.volume(v)
    if v == nil then return tonumber(estado().vol) or 70 end
    v = math.max(0, math.min(100, math.floor(v + 0.5)))
    orden("vol " .. v, "volume")
    return v
end

function Music.repeatMode(mode)
    if mode then orden("repeat " .. mode, "settings") end
    return estado()["repeat"] or "all"
end

function Music.shuffle(on)
    if on ~= nil then orden("shuffle " .. (on and 1 or 0), "settings") end
    return estado().shuffle == "1"
end

--- Toda la lista desde el principio (o en aleatorio).
function Music.playAll(shuffled)
    Music.shuffle(shuffled and true or false)
    local l = Music.songs()
    if #l == 0 then return end
    Music.play(shuffled and math.random(#l) or 1, 0)
end

--- Pone a sonar una canción de otra fuente: kapd cambia la cola y la pone.
function Music.playIn(kind, arg, path, from)
    local k, a = Music.source()
    if k ~= kind or (a or "") ~= (arg or "") then
        pedir(kind == "all" and "source all" or ("source " .. kind .. " " .. arg))
        Music._list = nil
    end
    orden(string.format("play %d %s", math.floor(from or 0), path), "track")
end

--- Toda una fuente desde el principio (o en aleatorio): un álbum, una lista o toda la música.
function Music.playSource(kind, arg, shuffled)
    local l = Music.songsOf(kind, arg)
    if #l == 0 then return false end
    if Music.shuffle() ~= (shuffled and true or false) then Music.shuffle(shuffled and true or false) end
    Music.playIn(kind, arg, l[shuffled and math.random(#l) or 1].path, 0)
    return true
end

function Music.stop() orden("stop", "state") end

--- Temporizador: minutos (nil lo quita). Al cumplirse, kapd pausa la música.
function Music.sleepIn(minutes) orden("sleep " .. math.floor(minutes or 0), "settings") end

--- Minutos que le quedan al temporizador, o nil.
function Music.sleepLeft()
    local n = tonumber(estado().sleep)
    return n and n > 0 and n or nil
end

--- Al abrir KAP: kapd ya cargó la última canción en pausa. La primera vez, se le pasan los
-- ajustes que KAP guardaba antes en KOReader (volumen, repetir, aleatorio, carpeta, la última).
function Music.loadLast()
    local s = estado(true)
    if s.fresh == "1" then
        local viejo = G_reader_settings and G_reader_settings:readSetting("kap") or {}
        if viejo.folder then pedir("folder " .. viejo.folder) end
        if viejo.vol then pedir("vol " .. math.floor(viejo.vol)) end
        if viejo.repeat_mode then pedir("repeat " .. viejo.repeat_mode) end
        if viejo.shuffle then pedir("shuffle 1") end
        local u = viejo.last
        pedir(string.format("last %d %s", math.floor(u and u.pos or 0), u and u.path or ""))
        Music._list = nil
        estado(true)
    end
    visto = st
end

--- Al salir de KAP: la música sigue (la lleva kapd); solo se deja de mirar.
function Music.shutdown()
    Music.saveDurations()
    Music.sistema.cancelar(heartbeat)
    listeners = {}
end

--- El Kindle se duerme (botón de encendido): la música sigue; kapd decide qué hacer con la suspensión.
function Music.onSuspend() end

--- Texto de la insignia de la barra de arriba: "♪ ▶", "♪ ‖" o nil.
function Music.badge()
    local s = Music.status()
    if not estado().path and not Music.station() then return nil end
    if s.state == "playing" or (s.state == "connecting" and Music.station()) then return "\u{F001} \u{F04B}" end
    if s.state == "paused" then return "\u{F001} \u{F04C}" end
    return nil
end

---------------------------------------------------------------- latido: lo que cambió en kapd

heartbeat = function()
    if not next(listeners) then return end
    local antes = visto
    local s = estado(true)
    visto = s
    local cambio
    if s.source ~= antes.source or s.source_arg ~= antes.source_arg then Music._list = nil end
    if s.path ~= antes.path or s.station ~= antes.station then cambio = "track"
    elseif s.source ~= antes.source or s.source_arg ~= antes.source_arg then cambio = "list"
    elseif s.state ~= antes.state then cambio = "state"
    elseif s.vol ~= antes.vol then cambio = "volume"
    elseif s["repeat"] ~= antes["repeat"] or s.shuffle ~= antes.shuffle or s.sleep ~= antes.sleep then cambio = "settings"
    elseif s.count ~= antes.count then
        Music.songs(true)
        cambio = "list"
    elseif s.state == "playing" or s.state == "connecting" then cambio = "pos" end
    if cambio then
        notify(cambio)
        -- cambió de canción sola (kapd pasó a la siguiente)
        if cambio == "track" and s.path and antes.path then Music.announce() end
        -- se desconectó el Bluetooth mientras sonaba: kapd pausó; se dice por qué
        if s.bt == "0" and antes.bt ~= "0" and (antes.state == "playing" or antes.state == "connecting") then
            Music.avisarBluetooth()
        end
    end
    Music.sistema.programar((s.state == "playing" or s.state == "connecting") and 1 or 3, heartbeat)
end

--- Cuando cambia la canción sola: un aviso corto con el título, salvo con el reproductor a la vista.
function Music.announce()
    local UIManager = require("ui/uimanager")
    local top = UIManager:getNthTopWidget()
    if top and top.name == "kap_reproductor" then return end
    local c = Music.current()
    if not c or not Music.playing() then return end
    local InfoMessage = require("ui/widget/infomessage")
    UIManager:show(InfoMessage:new{ text = "\u{F001}  " .. T(require("kap_idioma").tr("Playing: %1"), c.title), timeout = 3 })
end

return Music
