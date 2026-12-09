-- Pruebas de kap_wifi en el PC: duplicados, código, lista, subida por trozos (sin bloquear),
-- subida cortada, reemplazar y eliminar. Con un socket y un lfs simulados.
-- luajit pw4/pruebas/kap_wifi_prueba.lua   (desde la carpeta del proyecto)
-- desde la carpeta del proyecto (pw4/kap) o desde la raíz del repositorio de KAP (kap/)
package.path = "pw4/kap/app/?.lua;kap/app/?.lua;" .. package.path
local fallos, total = 0, 0
local function ok(c, msg)
    total = total + 1
    if not c then fallos = fallos + 1 print("FALLA: " .. msg) end
end

-- carpeta de música de prueba (real, en el temporal)
local CARPETA = (os.getenv("TEMP") or "/tmp"):gsub("\\", "/") .. "/kap_wifi_prueba"
os.execute('mkdir "' .. CARPETA .. '" 2>nul')
local function escribir(n, datos) local f = assert(io.open(CARPETA .. "/" .. n, "wb")) f:write(datos) f:close() end
local function leer(n) local f = io.open(CARPETA .. "/" .. n, "rb") if not f then return nil end local d = f:read("*a") f:close() return d end
local function existe(n) return leer(n) ~= nil end

package.loaded["logger"] = { warn = function() end, info = function() end, dbg = function() end }
package.loaded["libs/libkoreader-lfs"] = {
    dir = function(ruta)
        local p = io.popen('dir /b "' .. ruta:gsub("/", "\\") .. '" 2>nul')
        local l = {}
        for n in p:lines() do l[#l + 1] = n end
        p:close()
        local i = 0
        return function() i = i + 1 return l[i] end
    end,
    attributes = function(ruta, campo)
        local a
        if ruta == CARPETA then a = { mode = "directory", size = 0 }
        else
            local f = io.open(ruta, "rb")
            if f then a = { mode = "file", size = f:seek("end"), modification = 0 } f:close() end
        end
        if a and campo then return a[campo] end
        return a
    end,
}

local Wifi = require("kap_wifi")
local tareas = {}
Wifi.sistema.programar = function(_s, f) tareas[#tareas + 1] = f end
local reloj = 0
Wifi.sistema.ahora = function() return reloj end
local libre = 100 * 1024 * 1024
Wifi.sistema.libre = function() return libre end

-- un cliente: entrega los trozos en orden; "pausa" = no hay datos por ahora; "corte" = se cerró
local function cliente(trozos)
    local c = { enviado = {}, cerrado = false, i = 1 }
    function c:settimeout() end
    function c:send(d, i) self.enviado[#self.enviado + 1] = d:sub(i or 1) return #d end
    function c:close() self.cerrado = true end
    function c:receive(n)
        local t = trozos[self.i]
        if t == nil or t == "pausa" then
            if t then self.i = self.i + 1 end
            return nil, "timeout", ""
        end
        if t == "corte" then return nil, "closed", "" end
        if #t <= n then self.i = self.i + 1 return t end
        trozos[self.i] = t:sub(n + 1)
        return t:sub(1, n)
    end
    function c:respuesta() return table.concat(self.enviado) end
    return c
end

local function peticion(s, texto, trozos)
    local c = cliente(trozos or {})
    s:atender(texto, c)
    return c
end
local function correrTareas()
    local n = 0
    while #tareas > 0 and n < 1000 do
        local f = table.remove(tareas, 1)
        f()
        n = n + 1
    end
    return n
end

-- duplicados
ok(Wifi.clave("01 Amazing Grace (1).mp3") == "amazing grace", "clave sin pista ni (1): " .. Wifi.clave("01 Amazing Grace (1).mp3"))
ok(Wifi.clave("Amazing Grace - copia.mp3") == "amazing grace", "clave sin «- copia»")
ok(Wifi.clave("Amazing Grace - Copy 2.mp3") == "amazing grace", "clave sin «- Copy 2»")
local l = { { n = "Amazing Grace.mp3", t = 100 }, { n = "Amazing Grace (1).mp3", t = 100 },
    { n = "Otra.mp3", t = 555 }, { n = "Distinta.mp3", t = 555 }, { n = "Sola.mp3", t = 9 } }
ok(Wifi.duplicados(l) == 2, "dos grupos de duplicados")
ok(l[1].dup and l[1].conservar and l[2].dup and not l[2].conservar, "se conserva el nombre más corto")
ok(l[3].dup and l[4].dup and l[4].conservar ~= l[3].conservar, "mismo tamaño = posible duplicado")
ok(not l[5].dup, "la sola no es duplicado")

-- servidor
for _, n in ipairs({ "A.mp3", "A (1).mp3", "B.mp3", "nota.txt" }) do os.remove(CARPETA .. "/" .. n) end
escribir("A.mp3", "aaaa")
escribir("A (1).mp3", "aaaa")
escribir("B.mp3", "bbbbbbbb")
escribir("nota.txt", "x")
local eventos = {}
local en_uso = CARPETA .. "/B.mp3"
local s = Wifi.nuevo{ carpeta = function() return CARPETA end, en_uso = function() return en_uso end,
    al_cambio = function(t, n) eventos[#eventos + 1] = t .. ":" .. tostring(n) end }

local c = peticion(s, "GET / HTTP/1.1\r\n\r\n")
ok(c:respuesta():find("^HTTP/1.0 403") and c.cerrado, "sin código: 403 y cierra")
c = peticion(s, "GET /entrar?pin=xxxx HTTP/1.1\r\n\r\n")
ok(c:respuesta():find("^HTTP/1.0 403") and c:respuesta():find("Wrong code"), "código malo")
c = peticion(s, "GET /entrar?pin=" .. s.pin .. " HTTP/1.1\r\n\r\n")
ok(c:respuesta():find("^HTTP/1.0 302") and c:respuesta():find("kap=" .. s.clave, 1, true), "código bueno: cookie")
ok(eventos[1] == "conectado:nil", "avisa la conexión")
local COOKIE = "Cookie: kap=" .. s.clave .. "\r\n"

c = peticion(s, "GET / HTTP/1.1\r\n" .. COOKIE .. "\r\n")
local pagina = c:respuesta()
ok(pagina:find("^HTTP/1.0 200") and pagina:find("Upload songs", 1, true), "la página")
ok(pagina:find('const L={', 1, true) and pagina:find('"selDups":"Select duplicates"', 1, true)
    and not pagina:find("%%L%%", 1, true), "la página: textos del script")
-- los textos de la página, en español
local tr_es = dofile("pw4/kap/app/kap_es.lua")
ok(tr_es["Upload songs (MP3)"] == "Subir canciones (MP3)" and tr_es["Select duplicates"] == "Seleccionar duplicados"
    and tr_es["Wrong code"] == "Código incorrecto", "textos de la página en español")
c = peticion(s, "GET /lista HTTP/1.1\r\n" .. COOKIE .. "\r\n")
local j = c:respuesta()
ok(j:find('"n":"A.mp3"', 1, true) and j:find('"n":"B.mp3"', 1, true) and not j:find("nota.txt", 1, true), "lista solo MP3: " .. j)
ok(j:find('"n":"B.mp3","t":8,"f":0,"sonando":true', 1, true), "marca la del reproductor")
ok(j:find('"n":"A (1).mp3","t":4,"f":0,"dup":true,"grupo":1,"conservar":false', 1, true), "marca el duplicado")
ok(j:find('"libre":104857600', 1, true), "espacio libre")

-- subida por trozos, con pausas: no bloquea (cada pausa devuelve el control)
local cuerpo = string.rep("0123456789", 30000) -- 300 KB
local trozos = {}
for i = 1, #cuerpo, 70000 do trozos[#trozos + 1] = cuerpo:sub(i, i + 69999) trozos[#trozos + 1] = "pausa" end
c = peticion(s, "PUT /subir?n=Nueva%20canci%C3%B3n.mp3 HTTP/1.1\r\n" .. COOKIE
    .. "Content-Length: " .. #cuerpo .. "\r\n\r\n", trozos)
ok(not c.cerrado and s.subidas == 1, "la subida sigue por su cuenta (conexión abierta)")
ok(#tareas == 1, "devolvió el control al bucle")
local vueltas = correrTareas()
ok(vueltas >= 4, "llegó en varias vueltas: " .. vueltas)
ok(c:respuesta():find("^HTTP/1.0 200") and c.cerrado and s.subidas == 0, "subida terminada: " .. c:respuesta())
ok(leer("Nueva canción.mp3") == cuerpo, "el archivo llegó entero")
ok(not existe("Nueva canción.mp3.subiendo"), "sin el temporal")
ok(eventos[#eventos] == "subida:Nueva canción.mp3", "avisa la subida")

-- ya existe → 409; con reemplazar sí
c = peticion(s, "PUT /subir?n=A.mp3 HTTP/1.1\r\n" .. COOKIE .. "Content-Length: 3\r\n\r\n", { "xyz" })
ok(c:respuesta():find("^HTTP/1.0 409") and leer("A.mp3") == "aaaa", "no pisa sin preguntar")
c = peticion(s, "PUT /subir?n=A.mp3&reemplazar=1 HTTP/1.1\r\n" .. COOKIE .. "Content-Length: 3\r\n\r\n", { "xyz" })
correrTareas()
ok(c:respuesta():find("^HTTP/1.0 200") and leer("A.mp3") == "xyz", "reemplaza")
c = peticion(s, "PUT /subir?n=B.mp3&reemplazar=1 HTTP/1.1\r\n" .. COOKIE .. "Content-Length: 3\r\n\r\n", { "xyz" })
ok(c:respuesta():find("^HTTP/1.0 409") and leer("B.mp3") == "bbbbbbbb", "no reemplaza la del reproductor")
c = peticion(s, "PUT /subir?n=foto.jpg HTTP/1.1\r\n" .. COOKIE .. "Content-Length: 3\r\n\r\n", { "xyz" })
ok(c:respuesta():find("^HTTP/1.0 415") and not existe("foto.jpg"), "solo MP3")
libre = 1000
c = peticion(s, "PUT /subir?n=Grande.mp3 HTTP/1.1\r\n" .. COOKIE .. "Content-Length: 5000\r\n\r\n", {})
ok(c:respuesta():find("^HTTP/1.0 507"), "no cabe")
libre = 100 * 1024 * 1024

-- subida cortada a la mitad: no queda nada
c = peticion(s, "PUT /subir?n=Cortada.mp3 HTTP/1.1\r\n" .. COOKIE .. "Content-Length: 1000\r\n\r\n",
    { string.rep("x", 300), "pausa", "corte" })
correrTareas()
ok(c.cerrado and not existe("Cortada.mp3") and not existe("Cortada.mp3.subiendo") and s.subidas == 0, "subida cortada: se borra")
-- subida que deja de mandar datos: se abandona tras la espera
c = peticion(s, "PUT /subir?n=Lenta.mp3 HTTP/1.1\r\n" .. COOKIE .. "Content-Length: 1000\r\n\r\n",
    { "x", "pausa", "pausa", "pausa", "pausa" })
reloj = 1000
correrTareas()
ok(c.cerrado and not existe("Lenta.mp3.subiendo") and s.subidas == 0, "subida sin datos: se abandona")
-- apagar el servidor a mitad de una subida
c = peticion(s, "PUT /subir?n=Apagada.mp3 HTTP/1.1\r\n" .. COOKIE .. "Content-Length: 1000\r\n\r\n", { "x", "pausa" })
s.apagado = true
correrTareas()
s.apagado = false
ok(c.cerrado and not existe("Apagada.mp3.subiendo"), "al apagar se corta y se borra")

-- eliminar
c = peticion(s, "POST /eliminar?n=A%20(1).mp3 HTTP/1.1\r\n" .. COOKIE .. "\r\n")
ok(c:respuesta():find("^HTTP/1.0 200") and not existe("A (1).mp3"), "elimina")
ok(eventos[#eventos] == "eliminada:A (1).mp3", "avisa la eliminación")
c = peticion(s, "POST /eliminar?n=B.mp3 HTTP/1.1\r\n" .. COOKIE .. "\r\n")
ok(c:respuesta():find("^HTTP/1.0 409") and existe("B.mp3"), "no elimina la del reproductor")
c = peticion(s, "POST /eliminar?n=..%2Fnota.txt HTTP/1.1\r\n" .. COOKIE .. "\r\n")
ok(c:respuesta():find("^HTTP/1.0 400") and existe("nota.txt"), "solo MP3 de la carpeta")
c = peticion(s, "POST /eliminar?n=..%2F..%2Fx.mp3 HTTP/1.1\r\n" .. COOKIE .. "\r\n")
ok(c:respuesta():find("^HTTP/1.0 404"), "no sale de la carpeta (el nombre pierde las rutas)")
c = peticion(s, "GET /eliminar?n=B.mp3 HTTP/1.1\r\n" .. COOKIE .. "\r\n")
ok(c:respuesta():find("^HTTP/1.0 404") and existe("B.mp3"), "eliminar solo con POST")

os.execute('rmdir /s /q "' .. CARPETA:gsub("/", "\\") .. '" 2>nul')
print(string.format("%d de %d pruebas bien", total - fallos, total))
os.exit(fallos == 0 and 0 or 1)
