-- Pruebas de la biblioteca de KAP en el PC: toda la música, álbumes, listas de reproducción y la
-- portada que trae un MP3 (ID3v2). Usa archivos de verdad en una carpeta temporal.
--   BSH_DIR=<carpeta temporal> luajit pw4/pruebas/kap_listas_prueba.lua   (desde la carpeta del proyecto)
package.path = "pw4/kap/app/?.lua;kap/app/?.lua;" .. package.path
local fallos, total = 0, 0
local function ok(c, msg)
    total = total + 1
    if not c then fallos = fallos + 1 print("FALLA: " .. msg) end
end

local BASE = assert(os.getenv("BSH_DIR"), "falta BSH_DIR (una carpeta temporal vacía)")
local MUSICA = BASE .. "/music"
local WIN = package.config:sub(1, 1) == "\\"
local function sh(ruta) return '"' .. (WIN and ruta:gsub("/", "\\") or ruta) .. '"' end
local function mkdir(r) os.execute((WIN and "mkdir " or "mkdir -p ") .. sh(r) .. (WIN and " 2>nul" or "")) end
local function escribir(r, t) local f = assert(io.open(r, "wb")) f:write(t) f:close() end
local function leer(r) local f = io.open(r, "rb") if not f then return nil end local t = f:read("*a") f:close() return t end

-- lfs sobre el disco (lo justo: dir, attributes, mkdir)
local carpetas = {}
package.loaded["libs/libkoreader-lfs"] = {
    dir = function(r)
        local p = io.popen((WIN and "dir /b /a " or "ls -a ") .. sh(r) .. (WIN and " 2>nul" or " 2>/dev/null"))
        local l = {}
        for n in p:lines() do l[#l + 1] = n end
        p:close()
        local i = 0
        return function() i = i + 1 return l[i] end
    end,
    attributes = function(r)
        if carpetas[r] then return { mode = "directory" } end
        local f = io.open(r, "rb")
        if not f then return nil end
        local sz = f:seek("end")
        f:close()
        if not sz then return { mode = "directory" } end
        return { mode = "file", size = sz }
    end,
    mkdir = function(r) mkdir(r) carpetas[r] = true return true end,
}
package.loaded["ui/uimanager"] = { scheduleIn = function() end, unschedule = function() end,
    getNthTopWidget = function() return nil end, show = function() end }
package.loaded["logger"] = { warn = function() end, info = function() end }
package.loaded["ffi/util"] = { template = function(t, ...) local a = { ... } return (t:gsub("%%(%d)", function(i) return tostring(a[tonumber(i)]) end)) end }
G_reader_settings = { readSetting = function() return nil end, saveSetting = function() end }

mkdir(MUSICA .. "/Disco")
carpetas[MUSICA], carpetas[MUSICA .. "/Disco"], carpetas[BASE] = true, true, true
escribir(MUSICA .. "/a.mp3", "x")
escribir(MUSICA .. "/Disco/b.mp3", "xx")
escribir(MUSICA .. "/Disco/c.mp3", "xxx")
escribir(MUSICA .. "/notas.txt", "no")

local Mu = require("kap_musica")
local kapd = { source = "all", source_arg = "" }
local enviadas = {}
Mu.sistema = {
    rpc = function(l)
        enviadas[#enviadas + 1] = l
        local k, a = l:match("^source (%S+) ?(.*)$")
        if k then kapd.source, kapd.source_arg = k, a end
        if l ~= "status" then return "ok\n" end
        return "state stopped\nfolder " .. MUSICA .. "\nsource " .. kapd.source .. "\nsource_arg " .. kapd.source_arg
            .. "\ncount 0\nend\n"
    end,
    arrancar = function() end, programar = function() end, cancelar = function() end,
    reloj = (function() local t = 0 return function() t = t + 1 return t end end)(),
    leerEmisoras = function() return "" end,
}
local function enviada(t) for _k, l in ipairs(enviadas) do if l == t then return true end end return false end

-- toda la música y álbumes
local todas = Mu.allSongs()
ok(#todas == 3, "toda la música: 3 MP3 con la subcarpeta (no el .txt)")
ok(todas[1] and todas[1].name == "a.mp3" and todas[2].name == "b.mp3", "ordenadas por ruta, como kapd")
local albumes = Mu.albums()
ok(#albumes == 2 and albumes[1].root and albumes[2].name == "Disco" and albumes[2].count == 2,
    "álbumes: la carpeta de música (sueltas) primero, luego Disco con 2")
ok(#Mu.songsOf("folder", MUSICA .. "/Disco") == 2, "un álbum: solo sus MP3")
ok(Mu.source() == "all", "fuente de partida: toda la música")

-- listas
ok(Mu.cleanName(" a/b ") == "a b" and Mu.cleanName("  ") == nil and Mu.cleanName(".x") == nil, "nombres de lista limpios")
local n = Mu.createPlaylist("Mi lista")
ok(n == "Mi lista" and leer(Mu.playlistFile("Mi lista")) == "#EXTM3U\n", "crear una lista vacía")
ok(select(2, Mu.createPlaylist("Mi lista")) == "exists", "no crea dos listas con el mismo nombre")
ok(Mu.addToPlaylist("Mi lista", { MUSICA .. "/Disco/c.mp3", MUSICA .. "/a.mp3" }) == 2, "añadir 2 canciones")
ok(Mu.addToPlaylist("Mi lista", { MUSICA .. "/a.mp3" }) == 0, "una que ya está no se repite")
ok(leer(Mu.playlistFile("Mi lista")) == "#EXTM3U\nDisco/c.mp3\na.mp3\n", "se guardan relativas a la carpeta de música")
local l = Mu.playlistSongs("Mi lista")
ok(#l == 2 and l[1].name == "c.mp3" and l[2].name == "a.mp3", "las canciones de la lista, en su orden")
Mu.movePlaylistSong("Mi lista", MUSICA .. "/a.mp3", -1)
l = Mu.playlistSongs("Mi lista")
ok(l[1].name == "a.mp3" and l[2].name == "c.mp3", "subir una canción")
ok(not Mu.movePlaylistSong("Mi lista", MUSICA .. "/a.mp3", -1), "la primera no sube más")
local pl = Mu.playlists()
ok(#pl == 1 and pl[1].name == "Mi lista" and pl[1].count == 2, "la lista aparece con 2 canciones")

-- poner a sonar desde la lista: kapd cambia la cola y pone la canción
enviadas = {}
Mu.playIn("list", Mu.playlistFile("Mi lista"), MUSICA .. "/Disco/c.mp3", 0)
ok(enviada("source list " .. Mu.playlistFile("Mi lista")) and enviada("play 0 " .. MUSICA .. "/Disco/c.mp3"),
    "playIn: source list y luego play")
enviadas = {}
Mu.playIn("list", Mu.playlistFile("Mi lista"), MUSICA .. "/a.mp3", 0)
ok(not enviada("source list " .. Mu.playlistFile("Mi lista")) and enviada("play 0 " .. MUSICA .. "/a.mp3"),
    "en la misma fuente no la vuelve a pedir")
-- cambiar la lista que suena: kapd la relee
enviadas = {}
Mu.removeFromPlaylist("Mi lista", MUSICA .. "/a.mp3")
ok(enviada("refresh") and #Mu.playlistSongs("Mi lista") == 1, "quitar una canción de la lista que suena: kapd la relee")
-- renombrar la que suena: kapd sigue con el archivo nuevo
enviadas = {}
ok(Mu.renamePlaylist("Mi lista", "Otra") == "Otra" and leer(Mu.playlistFile("Otra")) ~= nil
    and leer(Mu.playlistFile("Mi lista")) == nil, "renombrar")
ok(enviada("source list " .. Mu.playlistFile("Otra")), "renombrar la que suena: kapd sigue con el archivo nuevo")
enviadas = {}
ok(Mu.deletePlaylist("Otra") and leer(Mu.playlistFile("Otra")) == nil, "eliminar")
ok(enviada("source all"), "eliminar la que suena: vuelve a toda la música")

-- la portada que trae el MP3 (ID3v2.3 y 2.4 con APIC, 2.2 con PIC)
local Portada = require("kap_portada")
local function ss(n) -- entero «syncsafe» de 4 bytes
    return string.char(math.floor(n / 2097152) % 128, math.floor(n / 16384) % 128, math.floor(n / 128) % 128, n % 128)
end
local function be(n, b) local t = {} for i = b - 1, 0, -1 do t[#t + 1] = string.char(math.floor(n / 256 ^ i) % 256) end return table.concat(t) end
local IMG = "\255\216\255\224FALSA-JPEG-0123456789"
local apic = "\0image/jpeg\0\3portada\0" .. IMG
local otra = "\0image/png\0\4atras\0" .. "\137PNG-otra-imagen-0123"
local function etiqueta(ver, marcos) return "ID3" .. string.char(ver, 0, 0) .. ss(#marcos) .. marcos end
local tit = "TIT2" .. be(6, 4) .. "\0\0" .. "\0Hola!"
escribir(BASE .. "/v3.mp3", etiqueta(3, tit .. "APIC" .. be(#otra, 4) .. "\0\0" .. otra .. "APIC" .. be(#apic, 4) .. "\0\0" .. apic .. string.rep("\0", 20)) .. "audio")
ok(Portada.embedded(BASE .. "/v3.mp3") == IMG, "ID3v2.3: prefiere la portada delantera (tipo 3)")
escribir(BASE .. "/v4.mp3", etiqueta(4, "APIC" .. ss(#apic) .. "\0\0" .. apic) .. "audio")
ok(Portada.embedded(BASE .. "/v4.mp3") == IMG, "ID3v2.4: tamaño syncsafe")
local pic = "\0JPG\3desc\0" .. IMG
escribir(BASE .. "/v2.mp3", etiqueta(2, "PIC" .. be(#pic, 3) .. pic) .. "audio")
ok(Portada.embedded(BASE .. "/v2.mp3") == IMG, "ID3v2.2: el marco PIC")
local u16 = "\1image/jpeg\0\3\255\254d\0\0\0" .. IMG
escribir(BASE .. "/u16.mp3", etiqueta(3, "APIC" .. be(#u16, 4) .. "\0\0" .. u16) .. "audio")
ok(Portada.embedded(BASE .. "/u16.mp3") == IMG, "descripción en UTF-16 (termina en dos ceros)")
escribir(BASE .. "/sin.mp3", "\255\251audio sin etiqueta")
ok(Portada.embedded(BASE .. "/sin.mp3") == nil, "sin etiqueta: sin portada")
escribir(MUSICA .. "/Disco/Folder.JPG", IMG)
ok(Portada.folderImage(MUSICA .. "/Disco") == MUSICA .. "/Disco/Folder.JPG", "la imagen de la carpeta (sin mayúsculas)")
ok(Portada.folderImage(MUSICA) == nil, "una carpeta sin imagen")

print(string.format("%d de %d pruebas bien", total - fallos, total))
os.exit(fallos == 0 and 0 or 1)
