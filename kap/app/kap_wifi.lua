--[[--
KAP: canciones por Wi-Fi. Desde el navegador de un celular o un PC en la misma red se ven las
canciones de la carpeta de música, se suben MP3 (varios a la vez) y se eliminan (una o varias;
marca los posibles duplicados). La música sigue sonando mientras tanto.

Idea tomada del servidor web de Bible Study Hub (bsh_servidor_web), escrita aparte para KAP, que
es una app independiente. Usa el servidor TCP de KOReader (ui/message/simpletcpserver), que entrega
las cabeceras; el cuerpo de una subida se lee aquí **por trozos entre vueltas del bucle de
KOReader** (UIManager:scheduleIn), para que la pantalla, el reloj y el paso a la canción siguiente
no se congelen mientras llega un archivo grande. El sonido lo lleva kapd, en procesos aparte.

Para entrar hay que escribir el código de 4 cifras que muestra el Kindle; luego una cookie lo
recuerda. En el Kindle abre el puerto en su cortafuegos mientras está encendido.

    GET  /                      la página
    GET  /entrar?pin=1234       comprueba el código
    GET  /lista                 JSON: { libre, archivos = [ { n, t, f, sonando, dup, grupo, conservar } ] }
    PUT  /subir?n=nombre.mp3    sube un MP3 (409 si ya existe, salvo con &reemplazar=1)
    POST /eliminar?n=nombre.mp3 lo borra (409 si es la canción del reproductor)

    local Wifi = require("kap_wifi")
    local s = Wifi.nuevo{ carpeta = function() return "/mnt/us/music" end,
        en_uso = function() return ruta_de_la_cancion_puesta end,
        al_cambio = function(tipo, nombre) end }      -- "conectado", "subida", "eliminada"
    s:iniciar()   …   s:detener()
--]]--

local lfs = require("libs/libkoreader-lfs")
local logger = require("logger")
local tr = require("kap_idioma").tr

local M = {}

M.PUERTOS = { 8080, 8081, 8082, 8090 } -- se usa el primero libre
local TROZO = 65536
local POR_VUELTA = 512 * 1024 -- lo más que se lee de una subida antes de devolver el control
local ESPERA = 20             -- segundos sin datos antes de dar por perdida una subida
local MAX_ARCHIVO = 1024 * 1024 * 1024

local ESTADOS = { [200] = "OK", [302] = "Found", [400] = "Bad Request", [403] = "Forbidden",
    [404] = "Not Found", [409] = "Conflict", [411] = "Length Required", [415] = "Unsupported Media Type",
    [500] = "Internal Server Error", [507] = "Insufficient Storage" }

-- se pueden cambiar en las pruebas del PC
M.sistema = {
    programar = function(segundos, f) require("ui/uimanager"):scheduleIn(segundos, f) end,
    ahora = function() return os.time() end,
    libre = function(carpeta) -- bytes libres, o nil
        local p = io.popen("df -k '" .. carpeta:gsub("'", "'\\''") .. "' 2>/dev/null")
        if not p then return nil end
        local s = p:read("*a") or ""
        p:close()
        local kb = s:match("\n%S+%s+%d+%s+%d+%s+(%d+)")
        return kb and tonumber(kb) * 1024 or nil
    end,
}

---------------------------------------------------------------- texto

local function html(s)
    return (tostring(s):gsub("&", "&amp;"):gsub("<", "&lt;"):gsub(">", "&gt;"):gsub('"', "&quot;"))
end

function M.decodificar(s)
    return ((s or ""):gsub("%+", " "):gsub("%%(%x%x)", function(h) return string.char(tonumber(h, 16)) end))
end

local function consulta(q)
    local t = {}
    for par in (q or ""):gmatch("[^&]+") do
        local k, v = par:match("^([^=]*)=?(.*)$")
        t[M.decodificar(k)] = M.decodificar(v)
    end
    return t
end

--- Nombre de archivo que acepta FAT32, sin carpetas. nil si queda vacío.
function M.limpiarNombre(n)
    n = (n or ""):gsub("^.*[/\\]", ""):gsub("[%c]", ""):gsub('[:%*%?"<>|]', "_")
    n = n:gsub("^[%s%.]+", ""):gsub("[%s%.]+$", "")
    return n ~= "" and n or nil
end

local function json(s)
    return '"' .. tostring(s):gsub('[%c"\\]', function(c)
        if c == "\n" then return "\\n" end
        if c == '"' or c == "\\" then return "\\" .. c end
        return string.format("\\u%04x", c:byte())
    end) .. '"'
end

--- Lo que queda de un nombre para comparar: sin extensión, número de pista, «(1)», «- copia»…
function M.clave(nombre)
    local t = nombre:lower():gsub("%.[^%.]+$", "")
    t = t:gsub("^%d+%s*[%-%._]?%s+", "")
    for _ = 1, 3 do
        local antes = t
        t = t:gsub("%s*%(%d+%)%s*$", ""):gsub("%s*%[%d+%]%s*$", "")
            :gsub("%s*[%-_]?%s*cop[iy][ae]?%s*%d*%s*$", ""):gsub("%s*[%-_]%s*%d+%s*$", "")
        if t == antes then break end
    end
    return (t:gsub("[%s%p]+", " "):gsub("^%s+", ""):gsub("%s+$", ""))
end

--- Marca los posibles duplicados: el mismo tamaño o el mismo nombre (según clave). En cada grupo
-- se conserva el de nombre más corto (el «original»); los demás quedan para eliminar.
function M.duplicados(archivos)
    local padre = {}
    local function raiz(i) while padre[i] ~= i do i = padre[i] end return i end
    local function unir(a, b) padre[raiz(a)] = raiz(b) end
    local por_tam, por_clave = {}, {}
    for i, a in ipairs(archivos) do
        padre[i] = i
        local k = M.clave(a.n)
        if a.t and a.t > 0 then
            if por_tam[a.t] then unir(i, por_tam[a.t]) else por_tam[a.t] = i end
        end
        if k ~= "" then
            if por_clave[k] then unir(i, por_clave[k]) else por_clave[k] = i end
        end
    end
    local grupos = {}
    for i in ipairs(archivos) do
        local r = raiz(i)
        grupos[r] = grupos[r] or {}
        table.insert(grupos[r], i)
    end
    local n = 0
    for _, g in pairs(grupos) do
        if #g > 1 then
            n = n + 1
            table.sort(g, function(x, y)
                local a, b = archivos[x].n, archivos[y].n
                if #a ~= #b then return #a < #b end
                return a < b
            end)
            for j, i in ipairs(g) do
                archivos[i].dup, archivos[i].grupo, archivos[i].conservar = true, n, j == 1
            end
        end
    end
    return n
end

---------------------------------------------------------------- peticiones

function M.leerPeticion(texto)
    local metodo, destino = texto:match("^(%u+) (%S+) HTTP/")
    if not metodo then return nil end
    local ruta, q = destino:match("^([^?]*)%??(.*)$")
    local cab = {}
    for linea in texto:gmatch("[^\r\n]+") do
        local k, v = linea:match("^([%w%-]+):%s*(.-)%s*$")
        if k then cab[k:lower()] = v end
    end
    return { metodo = metodo, ruta = ruta, consulta = consulta(q), cabeceras = cab }
end

local Servidor = {}
Servidor.__index = Servidor

function M.nuevo(o)
    local s = setmetatable({ carpeta = o.carpeta, en_uso = o.en_uso or function() end,
        al_cambio = o.al_cambio or function() end, subidas = 0 }, Servidor)
    math.randomseed(os.time() + math.floor((os.clock() % 1) * 1e6))
    s.pin = string.format("%04d", math.random(0, 9999))
    local t = {}
    for i = 1, 16 do t[i] = string.format("%x", math.random(0, 15)) end
    s.clave = table.concat(t)
    return s
end

local function enviar(cliente, datos)
    local i = 1
    while i <= #datos do
        local ultimo, err, parcial = cliente:send(datos, i)
        ultimo = ultimo or parcial
        if not ultimo or ultimo < i then return nil, err end
        i = ultimo + 1
        if err and err ~= "timeout" then return nil, err end
    end
    return true
end

local function cabecera(codigo, extra)
    local t = { "HTTP/1.0 " .. codigo .. " " .. (ESTADOS[codigo] or "Error") }
    for _, l in ipairs(extra or {}) do t[#t + 1] = l end
    t[#t + 1] = "Connection: close"
    return table.concat(t, "\r\n") .. "\r\n\r\n"
end

function Servidor:responder(cliente, codigo, tipo, cuerpo, extra)
    cuerpo = cuerpo or ""
    local lineas = { "Content-Type: " .. tipo, string.format("Content-Length: %d", #cuerpo), "Cache-Control: no-store" }
    for _, l in ipairs(extra or {}) do lineas[#lineas + 1] = l end
    enviar(cliente, cabecera(codigo, lineas) .. cuerpo)
end

local TEXTO = "text/plain; charset=utf-8"

--- Atiende una petición. Cierra la conexión, salvo en una subida, que sigue por su cuenta.
function Servidor:atender(texto, cliente)
    cliente:settimeout(5)
    local ok, sigue = pcall(function()
        local p = M.leerPeticion(texto)
        if not p then return self:responder(cliente, 400, TEXTO, tr("Invalid request")) end
        if p.ruta == "/entrar" then return self:entrar(cliente, p) end
        if not self:autorizado(p) then
            return self:responder(cliente, 403, "text/html; charset=utf-8", M.paginaEntrar(nil))
        end
        if p.ruta == "/" and p.metodo == "GET" then
            return self:responder(cliente, 200, "text/html; charset=utf-8", M.pagina())
        end
        if p.ruta == "/lista" and p.metodo == "GET" then return self:lista(cliente) end
        if p.ruta == "/subir" and p.metodo == "PUT" then return self:subir(cliente, p) end
        if p.ruta == "/eliminar" and p.metodo == "POST" then return self:eliminar(cliente, p) end
        self:responder(cliente, 404, TEXTO, tr("Not found"))
    end)
    if not ok then
        logger.warn("[KAP] wifi:", sigue)
        pcall(self.responder, self, cliente, 500, TEXTO, tr("Error on the Kindle"))
    end
    if not (ok and sigue == "sigue") then cliente:close() end
end

function Servidor:autorizado(p)
    return (p.cabeceras.cookie or ""):find("kap=" .. self.clave, 1, true) ~= nil
end

function Servidor:entrar(cliente, p)
    if p.consulta.pin == self.pin then
        self.al_cambio("conectado")
        return self:responder(cliente, 302, TEXTO, "", {
            "Set-Cookie: kap=" .. self.clave .. "; Path=/; SameSite=Strict", "Location: /" })
    end
    self:responder(cliente, 403, "text/html; charset=utf-8", M.paginaEntrar(p.consulta.pin ~= nil))
end

local function esMp3(nombre) return nombre:lower():match("%.mp3$") ~= nil end

--- Los MP3 de la carpeta (sin los que se están subiendo).
function Servidor:archivos()
    local carpeta = self.carpeta()
    local l = {}
    pcall(function()
        for n in lfs.dir(carpeta) do
            if n:sub(1, 1) ~= "." and esMp3(n) then
                local a = lfs.attributes(carpeta .. "/" .. n)
                if a and a.mode == "file" then l[#l + 1] = { n = n, t = a.size, f = a.modification } end
            end
        end
    end)
    table.sort(l, function(a, b) return a.n:lower() < b.n:lower() end)
    return l
end

function Servidor:lista(cliente)
    local l = self:archivos()
    M.duplicados(l)
    local carpeta = self.carpeta()
    local puesta = self.en_uso()
    local t = {}
    for i, a in ipairs(l) do
        local partes = { '"n":' .. json(a.n), '"t":' .. a.t, '"f":' .. (a.f or 0) }
        if puesta == carpeta .. "/" .. a.n then partes[#partes + 1] = '"sonando":true' end
        if a.dup then
            partes[#partes + 1] = '"dup":true,"grupo":' .. a.grupo .. ',"conservar":' .. tostring(a.conservar)
        end
        t[i] = "{" .. table.concat(partes, ",") .. "}"
    end
    local libre = M.sistema.libre(carpeta)
    self:responder(cliente, 200, "application/json; charset=utf-8", "{"
        .. '"carpeta":' .. json(carpeta) .. (libre and (',"libre":' .. libre) or "")
        .. ',"archivos":[' .. table.concat(t, ",") .. "]}")
end

--- Un MP3 nuevo. Se recibe por trozos (bomba) entre vueltas del bucle de KOReader.
function Servidor:subir(cliente, p)
    local nombre = M.limpiarNombre(p.consulta.n)
    if not nombre then return self:responder(cliente, 400, TEXTO, tr("Invalid name")) end
    if not esMp3(nombre) then return self:responder(cliente, 415, TEXTO, tr("MP3 files only")) end
    local largo = tonumber(p.cabeceras["content-length"] or "")
    if not largo or largo <= 0 or largo > MAX_ARCHIVO then
        return self:responder(cliente, 411, TEXTO, tr("Missing size"))
    end
    local carpeta = self.carpeta()
    if lfs.attributes(carpeta, "mode") ~= "directory" then
        return self:responder(cliente, 404, TEXTO, tr("The music folder does not exist"))
    end
    local ruta = carpeta .. "/" .. nombre
    local existe = lfs.attributes(ruta, "mode")
    if existe == "directory" or (existe and p.consulta.reemplazar ~= "1") then
        return self:responder(cliente, 409, TEXTO, "exists") -- (la página lo reconoce por esta palabra)
    end
    if existe and self.en_uso() == ruta then
        return self:responder(cliente, 409, TEXTO, tr("It is in the player"))
    end
    local libre = M.sistema.libre(carpeta)
    if libre and largo > libre - 2 * 1024 * 1024 then
        return self:responder(cliente, 507, TEXTO, tr("Not enough space on the Kindle"))
    end
    if (p.cabeceras.expect or ""):lower() == "100-continue" then
        enviar(cliente, "HTTP/1.1 100 Continue\r\n\r\n")
    end
    local tmp = ruta .. ".subiendo"
    local f = io.open(tmp, "wb")
    if not f then return self:responder(cliente, 500, TEXTO, tr("Could not write")) end

    cliente:settimeout(0)
    self.subidas = self.subidas + 1
    local resto, ultimo = largo, M.sistema.ahora()
    local function terminar(bien)
        self.subidas = self.subidas - 1
        f:close()
        if not bien then
            os.remove(tmp)
            pcall(cliente.close, cliente)
            return
        end
        cliente:settimeout(5)
        if existe then os.remove(ruta) end
        if os.rename(tmp, ruta) then
            self:responder(cliente, 200, TEXTO, "OK")
            self.al_cambio("subida", nombre)
        else
            os.remove(tmp)
            self:responder(cliente, 500, TEXTO, tr("Could not save"))
        end
        cliente:close()
    end
    local bomba
    bomba = function()
        if self.apagado then return terminar(false) end
        local leidos = 0
        while resto > 0 and leidos < POR_VUELTA do
            local datos, err, parcial = cliente:receive(math.min(resto, TROZO))
            datos = datos or parcial
            if datos and #datos > 0 then
                if not f:write(datos) then return terminar(false) end
                resto, leidos = resto - #datos, leidos + #datos
                ultimo = M.sistema.ahora()
            end
            if err == "closed" then
                logger.warn("[KAP] wifi: subida cortada:", nombre)
                return terminar(false)
            end
            if err and not (datos and #datos > 0) then break end -- "timeout": no hay más por ahora
        end
        if resto <= 0 then return terminar(true) end
        if M.sistema.ahora() - ultimo > ESPERA then
            logger.warn("[KAP] wifi: subida sin datos:", nombre)
            return terminar(false)
        end
        M.sistema.programar(leidos > 0 and 0 or 0.05, bomba)
    end
    bomba()
    return "sigue"
end

function Servidor:eliminar(cliente, p)
    local nombre = M.limpiarNombre(p.consulta.n)
    if not nombre or not esMp3(nombre) then return self:responder(cliente, 400, TEXTO, tr("Invalid name")) end
    local ruta = self.carpeta() .. "/" .. nombre
    if lfs.attributes(ruta, "mode") ~= "file" then return self:responder(cliente, 404, TEXTO, tr("Not found")) end
    if self.en_uso() == ruta then return self:responder(cliente, 409, TEXTO, tr("It is in the player")) end
    if not os.remove(ruta) then return self:responder(cliente, 500, TEXTO, tr("Could not delete")) end
    self.al_cambio("eliminada", nombre)
    self:responder(cliente, 200, TEXTO, "OK")
end

---------------------------------------------------------------- páginas

M.LOGO = '<svg viewBox="0 0 120 120" aria-hidden="true"><rect width="120" height="120" rx="26" fill="#111"/>'
    .. '<ellipse cx="42" cy="82" rx="14" ry="11" transform="rotate(-20 42 82)" fill="#fff"/>'
    .. '<rect x="50" y="28" width="7" height="54" fill="#fff"/>'
    .. '<path d="M53 30 Q74 34 72 56" stroke="#fff" stroke-width="7" fill="none" stroke-linecap="round"/>'
    .. '<path d="M84 48 A18 18 0 0 1 84 76" stroke="#fff" stroke-width="6" fill="none" stroke-linecap="round"/>'
    .. '<path d="M95 38 A30 30 0 0 1 95 86" stroke="#fff" stroke-width="6" fill="none" stroke-linecap="round"/></svg>'

local ESTILO = [[
*{box-sizing:border-box}
body{font-family:system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;margin:0;color:#1d1d1f;background:#f5f5f7}
header{background:#fff;border-bottom:1px solid #e3e3e8;display:flex;align-items:center;gap:12px;padding:14px 18px}
header svg{width:44px;height:44px;flex:none}
header b{font-size:20px}header span{color:#6e6e73;font-size:14px}
main{max-width:860px;margin:0 auto;padding:16px}
.subir{border:2px dashed #b0b0b8;border-radius:12px;padding:18px;text-align:center;background:#fff}
.subir.encima{border-color:#111;background:#f0f0f2}
.subir label{display:inline-block;padding:10px 18px;border-radius:8px;background:#111;color:#fff;cursor:pointer;font-weight:600}
.subir input{display:none}
.ayuda{font-size:14px;color:#6e6e73;margin-top:8px}
#cola .item{background:#fff;border-radius:10px;padding:10px 14px;margin-top:8px;font-size:14px}
.barra{height:8px;background:#e8e8ed;border-radius:5px;overflow:hidden;margin-top:6px}
.barra div{height:100%;width:0;background:#111;transition:width .2s}
.item.ok .barra div{background:#1b8a3a}.item.mal .barra div{background:#b3261e}
.item.mal{color:#b3261e}
.acciones{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin:18px 0 10px}
.acciones button{font-size:14px;padding:8px 14px;border-radius:8px;border:1px solid #c4c4cc;background:#fff;cursor:pointer}
.acciones button.peligro{background:#b3261e;border-color:#b3261e;color:#fff}
.acciones button:disabled{opacity:.4;cursor:default}
.resumen{color:#6e6e73;font-size:14px;margin-left:auto}
table{width:100%;border-collapse:collapse;background:#fff;border-radius:12px;overflow:hidden}
td{padding:10px 10px;border-top:1px solid #eee;font-size:15px;vertical-align:middle}
tr:first-child td{border-top:0}
td.c{width:34px}td.c input{width:18px;height:18px}
td.n{word-break:break-word}
td.t{color:#777;font-size:13px;white-space:nowrap;text-align:right}
td.e button{border:0;background:none;color:#b3261e;font-size:14px;cursor:pointer;white-space:nowrap}
.et{display:inline-block;font-size:12px;border-radius:10px;padding:1px 8px;margin-left:6px;vertical-align:1px}
.et.son{background:#111;color:#fff}.et.dup{background:#fff4e5;color:#8a5300;border:1px solid #f0c27b}
tr.dup td{background:#fffaf2}
.vacia{padding:20px;text-align:center;color:#777;background:#fff;border-radius:12px}
form{max-width:320px;margin:60px auto;background:#fff;padding:24px;border-radius:12px;text-align:center}
form input{font-size:28px;letter-spacing:8px;width:160px;text-align:center;padding:8px;margin:12px 0;border:1px solid #bbb;border-radius:8px}
form button{font-size:16px;padding:10px 24px;border:0;border-radius:8px;background:#111;color:#fff;font-weight:600}
.error{color:#b3261e}
#aviso{display:none;background:#fff4e5;border:1px solid #f0c27b;border-radius:12px;padding:14px 16px;margin-top:14px;color:#5c3b00}
]]

local function documento(titulo, cuerpo)
    return '<!DOCTYPE html><html lang="' .. require("kap_idioma").lang .. '"><head><meta charset="utf-8">'
        .. '<meta name="viewport" content="width=device-width,initial-scale=1">'
        .. "<title>" .. html(titulo) .. " · KAP</title><style>" .. ESTILO .. "</style></head><body>"
        .. "<header>" .. M.LOGO .. "<div><b>KAP</b><br><span>" .. html(tr("Songs on the Kindle")) .. "</span></div></header>"
        .. "<main>" .. cuerpo .. "</main></body></html>"
end

function M.paginaEntrar(error)
    return documento(tr("Sign in"), '<form action="/entrar" method="get">'
        .. "<div>" .. html(tr("Type the code shown on the Kindle")) .. "</div>"
        .. '<input name="pin" inputmode="numeric" maxlength="4" autofocus autocomplete="off">'
        .. (error and '<div class="error">' .. html(tr("Wrong code")) .. '</div>' or "")
        .. "<div><button>" .. html(tr("Sign in")) .. "</button></div></form>")
end

--- Textos del script (se pasan como L, ya traducidos).
local TEXTOS_JS = {
    songs = "songs",
    free = "free",
    selDups = "Select duplicates",
    noSongs = "No songs yet",
    inPlayer = "in the player",
    hasCopy = "has a copy",
    maybeDup = "possible duplicate",
    del = "Delete",
    delSel = "Delete selected",
    delOne = "Delete “%1” from the Kindle?",
    delMany = "Delete %1 songs from the Kindle?",
    notDeleted = "Not deleted:",
    uploading = "uploading %1 %",
    notMp3 = "not an MP3",
    queued = "queued",
    lost = "connection lost",
    replace = "“%1” already exists. Replace it?",
    skipped = "not uploaded (it already existed)",
    done = "done",
}

local SCRIPT = [[
<script>
const L=%%L%%;
const $=s=>document.querySelector(s),cola=$('#cola'),tabla=$('#tabla'),resumen=$('#resumen');
let archivos=[],ocupado=false,pendientes=[];
const tam=b=>b<1048576?Math.round(b/1024)+' KB':(b/1048576).toFixed(1)+' MB';
const esc=s=>s.replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
function sinConexion(){$('#aviso').style.display='block'}
async function cargar(){let r;try{r=await fetch('/lista',{cache:'no-store'})}catch(e){sinConexion();return}
if(r.status==403){location.reload();return}const d=await r.json();archivos=d.archivos;pintar(d)}
function pintar(d){const dups=archivos.filter(a=>a.dup&&!a.conservar).length;
let total=archivos.reduce((s,a)=>s+a.t,0);
resumen.textContent=archivos.length+' '+L.songs+' · '+tam(total)+(d.libre!=null?' · '+L.free+' '+tam(d.libre):'');
$('#dups').disabled=!dups;$('#dups').textContent=L.selDups+(dups?' ('+dups+')':'');
if(!archivos.length){tabla.innerHTML='<div class="vacia">'+L.noSongs+'</div>';marcar();return}
tabla.innerHTML='<table>'+archivos.map((a,i)=>'<tr class="'+(a.dup?'dup':'')+'"><td class="c">'+(a.sonando?'':'<input type="checkbox" data-i="'+i+'">')
+'</td><td class="n">'+esc(a.n)+(a.sonando?'<span class="et son">'+L.inPlayer+'</span>':'')
+(a.dup?'<span class="et dup">'+(a.conservar?L.hasCopy:L.maybeDup)+'</span>':'')
+'</td><td class="t">'+tam(a.t)+'</td><td class="e">'+(a.sonando?'':'<button data-i="'+i+'">'+L.del+'</button>')+'</td></tr>').join('')+'</table>';
tabla.querySelectorAll('input').forEach(c=>c.onchange=marcar);
tabla.querySelectorAll('button').forEach(b=>b.onclick=()=>eliminar([archivos[b.dataset.i].n]));marcar()}
function elegidos(){return Array.from(tabla.querySelectorAll('input:checked')).map(c=>archivos[c.dataset.i].n)}
function marcar(){const n=elegidos().length;$('#borrar').disabled=!n;$('#borrar').textContent=L.delSel+(n?' ('+n+')':'')}
$('#dups').onclick=()=>{tabla.querySelectorAll('input').forEach(c=>{const a=archivos[c.dataset.i];c.checked=a.dup&&!a.conservar});marcar()};
$('#borrar').onclick=()=>eliminar(elegidos());
async function eliminar(nombres){if(!nombres.length)return;
if(!confirm(nombres.length==1?L.delOne.replace('%1',nombres[0]):L.delMany.replace('%1',nombres.length)))return;
let mal=[];for(const n of nombres){try{const r=await fetch('/eliminar?n='+encodeURIComponent(n),{method:'POST'});
if(r.status==403){location.reload();return}if(r.status!=200)mal.push(n+' ('+(await r.text())+')')}catch(e){sinConexion();break}}
if(mal.length)alert(L.notDeleted+'\n'+mal.join('\n'));cargar()}
function item(nombre){const d=document.createElement('div');d.className='item';d.innerHTML='<span></span><div class="barra"><div></div></div>';
d.querySelector('span').textContent=nombre;cola.prepend(d);
return{pon(t,p,c){d.querySelector('span').textContent=nombre+' — '+t;d.querySelector('.barra div').style.width=p+'%';if(c)d.className='item '+c}}}
function put(url,f,it){return new Promise(ok=>{const x=new XMLHttpRequest();x.open('PUT',url);
x.upload.onprogress=e=>{if(e.lengthComputable)it.pon(L.uploading.replace('%1',Math.round(e.loaded*100/e.total)),e.loaded*100/e.total)};
x.onload=()=>ok(x);x.onerror=()=>ok(null);x.send(f)})}
async function subirUno(f){const it=item(f.name);
if(!/\.mp3$/i.test(f.name)){it.pon(L.notMp3,100,'mal');return}
let url='/subir?n='+encodeURIComponent(f.name);it.pon(L.queued,0);
let x=await put(url,f,it);if(!x){it.pon(L.lost,100,'mal');sinConexion();return}
if(x.status==409&&x.responseText=='exists'){if(!confirm(L.replace.replace('%1',f.name))){it.pon(L.skipped,100,'mal');return}
x=await put(url+'&reemplazar=1',f,it);if(!x){it.pon(L.lost,100,'mal');return}}
if(x.status==403){location.reload();return}
if(x.status==200){it.pon(L.done,100,'ok');cargar()}else it.pon(x.responseText||('error '+x.status),100,'mal')}
async function subir(lista){pendientes.push(...lista);if(ocupado)return;ocupado=true;
while(pendientes.length)await subirUno(pendientes.shift());ocupado=false;$('#archivo').value=''}
$('#archivo').onchange=e=>subir(Array.from(e.target.files));
const zona=$('.subir');['dragenter','dragover'].forEach(t=>zona.addEventListener(t,e=>{e.preventDefault();zona.classList.add('encima')}));
['dragleave','drop'].forEach(t=>zona.addEventListener(t,e=>{e.preventDefault();zona.classList.remove('encima')}));
zona.addEventListener('drop',e=>subir(Array.from(e.dataTransfer.files)));
cargar();
</script>]]

local function textosScript()
    local partes = {}
    for k, v in pairs(TEXTOS_JS) do
        partes[#partes + 1] = string.format("%q:%q", k, tr(v)):gsub("\\\n", "\\n")
    end
    return "{" .. table.concat(partes, ",") .. "}"
end

function M.pagina()
    return documento(tr("Songs"), '<div class="subir"><label>' .. html(tr("Upload songs (MP3)")) .. ''
        .. '<input type="file" id="archivo" multiple accept=".mp3,audio/mpeg"></label>'
        .. '<div class="ayuda">' .. html(tr("or drag them here · the Kindle keeps playing music")) .. '</div></div>'
        .. '<div id="cola"></div>'
        .. '<div id="aviso"><b>' .. html(tr("Lost the connection to the Kindle.")) .. '</b> ' .. html(tr("In KAP, open More → Songs over Wi-Fi again, reload this page and type the new code.")) .. '</div>'
        .. '<div class="acciones"><button id="dups" disabled>' .. html(tr("Select duplicates")) .. '</button>'
        .. '<button id="borrar" class="peligro" disabled>' .. html(tr("Delete selected")) .. '</button>'
        .. '<span class="resumen" id="resumen"></span></div><div id="tabla"></div>' .. SCRIPT:gsub("%%%%L%%%%", textosScript, 1))
end

---------------------------------------------------------------- encendido

--- Dirección IP del Kindle en la red Wi-Fi, o nil.
function M.ip()
    local ok, socket = pcall(require, "socket")
    if ok then
        local u = socket.udp()
        -- un socket UDP «conectado» no envía nada, pero muestra la dirección que usaría
        if u and u:setpeername("192.168.0.1", 80) then
            local ip = u:getsockname()
            u:close()
            if ip and ip ~= "0.0.0.0" and ip ~= "127.0.0.1" then return ip end
        end
    end
    local p = io.popen("ifconfig wlan0 2>/dev/null")
    if p then
        local s = p:read("*a") or ""
        p:close()
        return s:match("inet addr:(%d+%.%d+%.%d+%.%d+)") or s:match("inet (%d+%.%d+%.%d+%.%d+)")
    end
end

local function cortafuegos(puerto, accion)
    os.execute(string.format("iptables -%s INPUT -p tcp --dport %d -m conntrack --ctstate NEW,ESTABLISHED -j ACCEPT 2>/dev/null", accion, puerto))
    os.execute(string.format("iptables -%s OUTPUT -p tcp --sport %d -m conntrack --ctstate ESTABLISHED -j ACCEPT 2>/dev/null", accion, puerto))
end

--- Borra lo que quedó de subidas cortadas (*.subiendo).
function Servidor:limpiar()
    local carpeta = self.carpeta()
    pcall(function()
        for n in lfs.dir(carpeta) do
            if n:match("%.subiendo$") then os.remove(carpeta .. "/" .. n) end
        end
    end)
end

--- Enciende el servidor en el primer puerto libre. Devuelve true, o nil y el error.
function Servidor:iniciar()
    local Device = require("device")
    local UIManager = require("ui/uimanager")
    local SimpleTCPServer = require("ui/message/simpletcpserver")
    self:limpiar()
    local ultimo_error
    for _, puerto in ipairs(M.PUERTOS) do
        local tcp = SimpleTCPServer:new{ host = "*", port = puerto,
            receiveCallback = function(datos, cliente) self:atender(datos, cliente) end }
        local ok, err = tcp:start()
        if ok then
            self.tcp, self.puerto, self.apagado = tcp, puerto, false
            self.kindle = Device:isKindle()
            if self.kindle then cortafuegos(puerto, "A") end
            UIManager:insertZMQ(tcp)
            return true
        end
        ultimo_error = err
    end
    return nil, ultimo_error
end

function Servidor:detener()
    self.apagado = true -- las subidas a medias se cortan y se borran en su próxima vuelta
    if not self.tcp then return end
    local UIManager = require("ui/uimanager")
    UIManager:removeZMQ(self.tcp)
    pcall(self.tcp.stop, self.tcp)
    if self.kindle then cortafuegos(self.puerto, "D") end
    self.tcp = nil
end

M.Servidor = Servidor

return M
