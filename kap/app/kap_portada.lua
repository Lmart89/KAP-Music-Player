--[[--
KAP: las portadas de los álbumes.

Una canción tiene portada si el MP3 la trae dentro (etiqueta ID3v2: el marco APIC, o PIC en la
versión 2.2) o si en su carpeta hay una imagen como cover.jpg, folder.jpg o front.png. La de un
álbum (una carpeta) es esa imagen de la carpeta o, si no hay, la que traiga una de sus canciones.

La imagen se decodifica una vez (JPEG, PNG…: el lector de imágenes de KOReader), se pasa a grises,
se ajusta a un cuadrado (sin deformarla, con blanco alrededor) y se guarda como PNG en
KAP/cache/portadas; la próxima vez se lee de ahí, que es mucho más rápido.

    local Portada = require("kap_portada")
    Portada.forSong(cancion, lado)   Blitbuffer (BB8) de lado × lado, o nil
    Portada.forAlbum(album, lado)    ídem, para { path = carpeta, … }
--]]--

local bit = require("bit")

local Portada = {}

local DIR = os.getenv("BSH_DIR") or "/mnt/us/kap"
Portada.CACHE = DIR .. "/cache/portadas"

-- nombres de imagen de carpeta que se reconocen (sin mayúsculas), en orden de preferencia
local NOMBRES = { "cover", "folder", "front", "album", "albumart", "albumartsmall", "thumb" }
local EXT = { jpg = true, jpeg = true, png = true }

local MAX_ETIQUETA = 16 * 1024 * 1024

---------------------------------------------------------------- ID3v2

local function syncsafe(s, i)
    local a, b, c, d = s:byte(i, i + 3)
    return bit.bor(bit.lshift(bit.band(a, 0x7f), 21), bit.lshift(bit.band(b, 0x7f), 14),
        bit.lshift(bit.band(c, 0x7f), 7), bit.band(d, 0x7f))
end

local function be(s, i, n)
    local v = 0
    for k = 0, n - 1 do v = v * 256 + s:byte(i + k) end
    return v
end

--- Quita la «des-sincronización» de ID3 (cada FF 00 vuelve a ser FF).
local function resincronizar(s) return (s:gsub("\255%z", "\255")) end

--- Salta un texto terminado en cero según la codificación (1 y 2 son UTF-16: dos ceros alineados).
local function saltarTexto(s, i, enc)
    if enc == 1 or enc == 2 then
        local j = i
        while j + 1 <= #s do
            if s:byte(j) == 0 and s:byte(j + 1) == 0 then return j + 2 end
            j = j + 2
        end
        return nil
    end
    local z = s:find("\0", i, true)
    return z and z + 1 or nil
end

--- La imagen de un marco APIC (v2.3/2.4) o PIC (v2.2): los bytes y el tipo de imagen.
local function imagenDeMarco(d, v22)
    local enc = d:byte(1)
    if not enc then return nil end
    local i
    if v22 then
        i = 5 -- formato de 3 letras («JPG», «PNG»)
    else
        local z = d:find("\0", 2, true)
        if not z then return nil end
        i = z + 1
    end
    local tipo = d:byte(i)
    i = saltarTexto(d, i + 1, enc)
    if not i or i > #d then return nil end
    return d:sub(i), tipo
end

--- Los bytes de la portada que trae el MP3, o nil. Prefiere la «portada delantera» (tipo 3).
function Portada.embedded(path)
    local f = io.open(path, "rb")
    if not f then return nil end
    local h = f:read(10)
    if not h or #h < 10 or h:sub(1, 3) ~= "ID3" then f:close() return nil end
    local ver, flags = h:byte(4), h:byte(6)
    local size = syncsafe(h, 7)
    if ver < 2 or ver > 4 or size <= 0 or size > MAX_ETIQUETA then f:close() return nil end
    local tag = f:read(size)
    f:close()
    if not tag then return nil end
    local unsync_tag = bit.band(flags, 0x80) ~= 0
    if unsync_tag and ver < 4 then tag = resincronizar(tag) end
    local pos = 1
    if bit.band(flags, 0x40) ~= 0 and ver >= 3 then -- encabezado extendido
        if ver == 3 then pos = pos + 4 + be(tag, 1, 4) else pos = pos + syncsafe(tag, 1) end
    end
    local v22 = ver == 2
    local hl = v22 and 6 or 10
    local primera
    while pos + hl <= #tag do
        local id = tag:sub(pos, pos + (v22 and 2 or 3))
        if not id:match("^[A-Z0-9]+$") then break end -- relleno
        local fsize
        if v22 then fsize = be(tag, pos + 3, 3)
        elseif ver == 4 then fsize = syncsafe(tag, pos + 4)
        else fsize = be(tag, pos + 4, 4) end
        if fsize <= 0 or pos + hl + fsize - 1 > #tag then break end
        if id == "APIC" or id == "PIC" then
            local d = tag:sub(pos + hl, pos + hl + fsize - 1)
            if ver == 4 then
                local ff = tag:byte(pos + 9)
                if bit.band(ff, 0x01) ~= 0 then d = d:sub(5) end -- indicador de longitud
                if bit.band(ff, 0x02) ~= 0 or unsync_tag then d = resincronizar(d) end
            end
            local img, tipo = imagenDeMarco(d, v22)
            if img and #img > 16 then
                if tipo == 3 then return img end
                primera = primera or img
            end
        end
        pos = pos + hl + fsize
    end
    return primera
end

---------------------------------------------------------------- imagen de la carpeta

local de_carpeta = {} -- [carpeta] = ruta de la imagen o false

--- La imagen de la carpeta (cover.jpg, folder.jpg…), o nil.
function Portada.folderImage(dir)
    local r = de_carpeta[dir]
    if r ~= nil then return r or nil end
    local lfs = require("libs/libkoreader-lfs")
    local mejor, rango = nil, math.huge
    local ok, iter, obj = pcall(lfs.dir, dir)
    if ok and iter then
        for name in iter, obj do
            local base, ext = name:lower():match("^(.+)%.(%a+)$")
            if base and EXT[ext] and name:sub(1, 1) ~= "." then
                for k, n in ipairs(NOMBRES) do
                    if (base == n or base:match("^" .. n .. "[%s_%-%.]")) and k < rango then
                        mejor, rango = dir .. "/" .. name, k
                    end
                end
            end
        end
    end
    de_carpeta[dir] = mejor or false
    return mejor
end

function Portada.forget()
    de_carpeta = {}
end

---------------------------------------------------------------- decodificar y guardar

local memoria, en_memoria = {}, 0 -- [clave|lado] = Blitbuffer o false
local MAX_MEMORIA = 80

local function md5(s)
    local ok, sha2 = pcall(require, "ffi/sha2")
    if ok and sha2 and sha2.md5 then return sha2.md5(s) end
    -- (sin sha2: un número a partir del texto, suficiente para el nombre del archivo)
    local h = 5381
    for i = 1, #s do h = (h * 33 + s:byte(i)) % 4294967296 end
    return string.format("%08x%d", h, #s)
end

--- De los bytes de una imagen a un cuadrado gris de lado × lado (sin deformarla).
function Portada.square(data, lado)
    local Blitbuffer = require("ffi/blitbuffer")
    local RenderImage = require("ui/renderimage")
    local ok, img = pcall(RenderImage.renderImageData, RenderImage, data, #data, false)
    if not ok or not img or not img.getWidth then return nil end
    local w, h = img:getWidth(), img:getHeight()
    if w < 1 or h < 1 then img:free() return nil end
    local s = math.min(lado / w, lado / h)
    local fw, fh = math.max(1, math.floor(w * s + 0.5)), math.max(1, math.floor(h * s + 0.5))
    local ok2, sc = pcall(RenderImage.scaleBlitBuffer, RenderImage, img, fw, fh)
    if not ok2 or not sc then pcall(img.free, img) return nil end
    local out = Blitbuffer.new(lado, lado, Blitbuffer.TYPE_BB8)
    out:fill(Blitbuffer.COLOR_WHITE)
    out:blitFrom(sc, math.floor((lado - fw) / 2), math.floor((lado - fh) / 2), 0, 0, fw, fh)
    sc:free()
    return out
end

--- La imagen de una fuente («clave» que cambia si cambia la imagen; leer() da sus bytes), en
-- memoria, en la caché del disco o decodificándola.
local function imagen(clave, lado, leer)
    local mk = clave .. "|" .. lado
    local m = memoria[mk]
    if m ~= nil then return m or nil end
    if en_memoria >= MAX_MEMORIA then memoria, en_memoria = {}, 0 end
    local archivo = Portada.CACHE .. "/" .. md5(clave) .. "_" .. lado .. ".png"
    local bb
    local f = io.open(archivo, "rb")
    if f then
        local data = f:read("*a")
        f:close()
        local RenderImage = require("ui/renderimage")
        local ok, img = pcall(RenderImage.renderImageData, RenderImage, data, #data, false)
        if ok and img and img.getWidth and img:getWidth() == lado then
            local Blitbuffer = require("ffi/blitbuffer")
            if img:getType() == Blitbuffer.TYPE_BB8 then bb = img
            else
                bb = Blitbuffer.new(lado, lado, Blitbuffer.TYPE_BB8)
                bb:blitFrom(img, 0, 0, 0, 0, lado, lado)
                img:free()
            end
        elseif ok and img and img.free then img:free() end
    end
    if not bb then
        local data = leer()
        bb = data and Portada.square(data, lado)
        if bb then
            local lfs = require("libs/libkoreader-lfs")
            if not lfs.attributes(Portada.CACHE) then
                lfs.mkdir(DIR .. "/cache")
                lfs.mkdir(Portada.CACHE)
            end
            pcall(bb.writePNG, bb, archivo)
        end
    end
    memoria[mk] = bb or false
    en_memoria = en_memoria + 1
    return bb
end

local function leerArchivo(ruta)
    local f = io.open(ruta, "rb")
    if not f then return nil end
    local d = f:read("*a")
    f:close()
    return d
end

local sin_portada = {} -- [ruta de canción] = true (no trae portada)

--- La portada de una canción ({ path, size }): la que trae dentro o la de su carpeta.
function Portada.forSong(c, lado)
    if not c or not c.path then return nil end
    if not sin_portada[c.path] then
        local bb = imagen(c.path .. "|" .. tostring(c.size or 0), lado, function() return Portada.embedded(c.path) end)
        if bb then return bb end
        sin_portada[c.path] = true
    end
    local dir = c.path:match("^(.*)/[^/]+$")
    local img = dir and Portada.folderImage(dir)
    if not img then return nil end
    return imagen(img, lado, function() return leerArchivo(img) end)
end

--- La portada de un álbum ({ path = carpeta }): la imagen de la carpeta o la de una de sus
-- primeras canciones (songs: las del álbum, si ya se tienen).
function Portada.forAlbum(album, lado, songs)
    local img = Portada.folderImage(album.path)
    if img then return imagen(img, lado, function() return leerArchivo(img) end) end
    for k = 1, math.min(3, songs and #songs or 0) do
        local c = songs[k]
        if not sin_portada[c.path] then
            local bb = imagen(c.path .. "|" .. tostring(c.size or 0), lado, function() return Portada.embedded(c.path) end)
            if bb then return bb end
            sin_portada[c.path] = true
        end
    end
    return nil
end

return Portada
