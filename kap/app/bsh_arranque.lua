--[[--
Arranque de una app BSH sobre el KOReader ya instalado en el Kindle (desde la versión 2.0): la app vive
en su propia carpeta (solo app/, settings/ y el lanzador) y usa los widgets, las fuentes y las
librerías de la copia de KOReader que haya en la raíz (/mnt/us/koreader). Así basta una sola copia
de KOReader en el Kindle.

El lanzador (bsh.sh) busca KOReader, entra en su carpeta y ejecuta, con el luajit de KOReader:

    ./luajit <carpeta de la app>/app/bsh_arranque.lua

con estas variables:

    BSH_DIR          carpeta de la app (la que tiene app/)
    KO_HOME          la misma: KOReader guarda allí settings.reader.lua y settings/ (no toca los suyos)
    BSH_APP          módulo de la app, p. ej. bsh_pw3_app (debe tener :abrir())
    BSH_BASE         módulo que sustituye a self.ui en el protector de pantalla y el selector de
                     carpetas, p. ej. bsh_pw3_base

Nada de la carpeta de KOReader se modifica:

  * reader.lua: se lee el de KOReader y se cambia solo su final (desde «-- Get which file to start
    with» hasta «-- Exit»): en lugar del gestor de archivos se abre la app. Así vale para la versión
    de KOReader que tenga el usuario.
  * ui/screensaver y ui/widget/pathchooser: sin gestor de archivos su self.ui queda en nil y fallan;
    se cargan desde los archivos de KOReader con la misma línea que llevaba la copia completa
    («… or require("<BSH_BASE>")»).

Si algo no se reconoce, se escribe en crash.log y se sigue con el archivo sin cambiar.
--]]--

local M = {}

-- Desde dónde se cambia reader.lua: la primera que aparezca. Las versiones recientes (legacy
-- v2026.07) comprueban antes si koreader.sh cambió y, con nuestro lanzador, avisarían siempre de
-- que «KOReader's startup script has been updated»: esa comprobación también se salta.
M.MARCAS_INICIO = {
    "\nif not Device:isStartupScriptUpToDate()",
    "\n-- Start app\n",
    "\n-- Get which file to start with",
}
M.MARCA_FIN = "\n-- Exit\n"
-- lo que KOReader pone en esos dos módulos y lo que se añade al final
M.ORIGINAL_UI = 'require("apps/reader/readerui").instance or require("apps/filemanager/filemanager").instance'

local function log(...)
    io.stderr:write("[BSH] ", table.concat({ ... }, " "), "\n")
end

local function leer(ruta)
    local f = io.open(ruta, "rb")
    if not f then return nil end
    local t = f:read("*a")
    f:close()
    return t
end

--- El reader.lua de KOReader con la app en lugar del gestor de archivos, o nil y el motivo.
function M.lectorConApp(fuente, app)
    fuente = fuente:gsub("^#![^\n]*\n", "", 1)
    local a
    for _, marca in ipairs(M.MARCAS_INICIO) do
        local i = fuente:find(marca, 1, true)
        if i and (not a or i < a) then a = i end
    end
    if not a then return nil, "reader.lua de KOReader sin «-- Get which file to start with»" end
    local b = fuente:find(M.MARCA_FIN, a, true)
    if not b then return nil, "reader.lua de KOReader sin «-- Exit»" end
    local medio = "\n-- Bible Study Hub (bsh_arranque): la app en lugar del gestor de archivos\n"
        .. "package.path = os.getenv(\"BSH_DIR\") .. \"/app/?.lua;\" .. package.path\n"
        .. "require(" .. string.format("%q", app) .. "):abrir()\n"
        .. "local exit_code = UIManager:run()\n"
    return fuente:sub(1, a) .. medio .. fuente:sub(b)
end

--- La fuente de un módulo con «… or require("<base>")» tras la búsqueda de self.ui, o nil.
function M.conBase(fuente, base)
    -- (entre paréntesis: gsub devuelve también la cuenta, que si no pasaría como 4.º argumento)
    local patron = (M.ORIGINAL_UI:gsub("%p", "%%%0"))
    local reemplazo = ((M.ORIGINAL_UI .. ' or require("' .. base .. '")'):gsub("%%", "%%%%"))
    local nuevo, n = fuente:gsub(patron, reemplazo)
    if n == 0 then return nil end
    return nuevo
end

--- Hace que require(modulo) cargue el archivo de KOReader con self.ui de reserva.
function M.parchear(modulo, base)
    local ruta = "frontend/" .. modulo .. ".lua"
    package.preload[modulo] = function()
        local fuente = leer(ruta)
        if not fuente then error("no se encontró " .. ruta) end
        local cambiada = M.conBase(fuente, base)
        if not cambiada then
            log("no se reconoció", ruta, "; se usa sin cambiar")
            cambiada = fuente
        elseif fuente:find('require("' .. base .. '")', 1, true) then
            cambiada = fuente -- ya lo tiene (una copia de KOReader parcheada)
        end
        return assert(load(cambiada, "@" .. ruta))(modulo)
    end
end

--- datastorage.lua de KOReader creando solo settings y cache en la carpeta de datos (KO_HOME = la
-- de la app). Las demás (clipboard, data/dict, data/tessdata, ota, plugins, screenshots,
-- styletweaks) son del lector de KOReader y la app no las usa: así no ensucian su carpeta.
M.CARPETAS_DATOS = 'local sub_data_dirs = { "cache", "settings" }'

function M.datosMinimos(fuente)
    local nuevo, n = fuente:gsub("local sub_data_dirs = %b{}", (M.CARPETAS_DATOS:gsub("%%", "%%%%")), 1)
    if n == 0 then return nil end
    return nuevo
end

function M.parchearDatos()
    package.preload["datastorage"] = function(modulo)
        local fuente = leer("datastorage.lua")
        if not fuente then error("no se encontró datastorage.lua") end
        local cambiada = M.datosMinimos(fuente)
        if not cambiada then
            log("no se reconoció datastorage.lua; se usa sin cambiar")
            cambiada = fuente
        end
        return assert(load(cambiada, "@datastorage.lua"))(modulo)
    end
end

function M.ejecutar()
    local app = os.getenv("BSH_APP") or "bsh_pw3_app"
    local base = os.getenv("BSH_BASE") or "bsh_pw3_base"
    if not os.getenv("BSH_DIR") then
        log("falta BSH_DIR: ábrelo con bsh.sh")
        os.exit(1)
    end
    M.parchearDatos()
    M.parchear("ui/screensaver", base)
    M.parchear("ui/widget/pathchooser", base)
    local fuente = leer("reader.lua")
    if not fuente then
        log("no hay reader.lua en", os.getenv("PWD") or "la carpeta de KOReader")
        os.exit(1)
    end
    local lector, err = M.lectorConApp(fuente, app)
    if not lector then
        log(err)
        os.exit(1)
    end
    local f = assert(load(lector, "@reader.lua"))
    return f()
end

if BSH_ARRANQUE_PRUEBA then return M end
return M.ejecutar()
