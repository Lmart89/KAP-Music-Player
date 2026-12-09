--[[--
KAP (Kindle Audio Player): reproductor de MP3 por Bluetooth para el Kindle Paperwhite 4, con la
interfaz de K3 Audio Player adaptada al táctil.

Corre sobre el KOReader instalado (/mnt/us/koreader) sin modificarlo, igual que Bible Study Hub 2:
kap.sh busca KOReader y ejecuta app/bsh_arranque.lua con BSH_DIR = la carpeta de KAP,
BSH_APP = kap_app y BSH_BASE = kap_base; reader.lua de KOReader llama a App:abrir().
Los ajustes van en la carpeta de KAP (KO_HOME), no en los de KOReader.

    bin/kapd       servicio nativo en segundo plano: cola, orden, repetir, radio, temporizador
    kap_musica     la interfaz de kapd (por su socket Unix)
    kap_pantallas  reproductor, lista de canciones y opciones (de K3 Audio Player)
    kap_luz        baja la luz tras un minuto sin tocar; el primer toque la devuelve
--]]--

local DIR = os.getenv("BSH_DIR") or "."

local App = {
    dir = DIR,
    bin = DIR .. "/bin",
}

--- Nombre del aparato Bluetooth conectado, o nil.
function App.dispositivoBluetooth()
    local f = io.popen("lipc-get-prop com.lab126.btfd BTconnectedDevName 2>/dev/null")
    if not f then return nil end
    local t = f:read("*a") or ""
    f:close()
    t = t:gsub("^%s+", ""):gsub("%s+$", "")
    if t == "" then return nil end
    return t
end

--- Lee la salida de lipc-hash-prop: { { nombre, direccion, conectado }, … }.
function App.leerAparatos(texto)
    local l, a = {}, nil
    for linea in (texto or ""):gmatch("[^\n]+") do
        if linea:match("^Hash Index:") then
            a = {}
            l[#l + 1] = a
        elseif a then
            local k, v = linea:match("^%s*([%w_]+)%s*=%s*(.-)%s*$")
            if k == "bd_name" then a.nombre = v:match('^"(.*)"$') or v
            elseif k == "bd_address" then a.direccion = v:match('^"(.*)"$') or v
            elseif k == "is_connected" then a.conectado = v:match("%((%d+)%)") == "1" end
        end
    end
    local bien = {}
    for _k, x in ipairs(l) do
        if x.direccion and x.direccion:match("^%x%x:%x%x:%x%x:%x%x:%x%x:%x%x$") then
            x.nombre = (x.nombre and x.nombre ~= "") and x.nombre or x.direccion
            bien[#bien + 1] = x
        end
    end
    return bien
end

--- Los aparatos Bluetooth emparejados (btfd ListPaired).
function App.bluetoothEmparejados()
    local f = io.popen('echo "{}" | lipc-hash-prop com.lab126.btfd ListPaired 2>/dev/null')
    if not f then return {} end
    local t = f:read("*a")
    f:close()
    return App.leerAparatos(t)
end

--- Conecta o desconecta un aparato emparejado (btfd Connect / Disconnect con su dirección).
function App.bluetoothOrden(accion, direccion)
    if (accion ~= "Connect" and accion ~= "Disconnect")
        or not (direccion or ""):match("^%x%x:%x%x:%x%x:%x%x:%x%x:%x%x$") then return false end
    local r = os.execute("lipc-set-prop com.lab126.btfd " .. accion .. " '" .. direccion .. "' >/dev/null 2>&1")
    return r == 0 or r == true -- (LuaJIT da el número; con la compatibilidad 5.2, true)
end

function App:abrir()
    -- la música la lleva kapd (bin/kapd), que kap_musica arranca si no corre y sigue al cerrar KAP
    local Musica = require("kap_musica")
    local lfs = require("libs/libkoreader-lfs")
    local carpeta = Musica.folder()
    if lfs.attributes(carpeta, "mode") ~= "directory" then lfs.mkdir(carpeta) end
    local Pantallas = require("kap_pantallas")
    Pantallas.dispositivoBluetooth = App.dispositivoBluetooth
    Pantallas.bluetoothEmparejados = App.bluetoothEmparejados
    Pantallas.bluetoothOrden = App.bluetoothOrden
    Pantallas.open()
    -- un minuto sin tocar: la luz baja al nivel 4; el primer toque la devuelve
    local ok, err = pcall(function() require("kap_luz").iniciar() end)
    if not ok then require("logger").warn("[KAP] luz:", err) end
end

return App
