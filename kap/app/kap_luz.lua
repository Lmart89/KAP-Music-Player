--[[--
KAP: ahorro de luz. Si pasa un minuto sin tocar la pantalla, la luz frontal baja al nivel 4 (el de la
barra del Kindle); el primer toque la devuelve al brillo configurado y no hace nada más (para no
apretar algo sin verlo bien). Solo cambia el brillo del aparato: el configurado (fl_intensity) no se
toca, así que al dormir, despertar o salir de KAP vuelve el de siempre.

    require("kap_luz").iniciar()   -- una vez, al abrir KAP
--]]--

local M = {
    ESPERA = 60, -- segundos sin tocar
    NIVEL = 4, -- nivel de la barra del Kindle (0–24)
    REVISAR = 5, -- cada cuánto se mira
    TRAGAR = 0.8, -- segundos de gestos que se comen tras el toque que despierta la luz
    bajada = false,
    ultimo = 0,
    tragar_hasta = 0,
}

--- Lo que toca el sistema (se cambia en las pruebas).
M.sistema = {
    ahora = function() local t = require("ui/time") return t.to_s(t.now()) end,
    programar = function(s, f) require("ui/uimanager"):scheduleIn(s, f) end,
    powerd = function()
        local Device = require("device")
        return Device:hasFrontlight() and Device:getPowerDevice() or nil
    end,
    -- en los Kindle que no apagan la luz del todo KOReader agrega un escalón: su nivel 5 es el 4 del Kindle
    nivelKOReader = function(n)
        local Device = require("device")
        return Device:canTurnFrontlightOff() and n or n + 1
    end,
}

local function brilloActual(pd)
    local ok, v = pcall(pd.frontlightIntensityHW, pd)
    return ok and v or nil
end

--- Baja la luz si toca.
function M.revisar()
    if M.bajada then return end
    if M.sistema.ahora() - M.ultimo < M.ESPERA then return end
    local pd = M.sistema.powerd()
    if not pd then return end
    local bajo = M.sistema.nivelKOReader(M.NIVEL)
    local actual = brilloActual(pd)
    -- apagada o ya más tenue que el nivel bajo: nada que ahorrar
    if not actual or actual <= bajo or (pd.fl_intensity or 0) <= bajo then return end
    pd:setIntensityHW(bajo)
    M.bajada = true
end

--- Devuelve el brillo configurado (si estaba bajada por KAP).
function M.restaurar()
    if not M.bajada then return false end
    M.bajada = false
    local pd = M.sistema.powerd()
    if not pd then return false end
    -- si mientras tanto otro la cambió (dormir, el Kindle), no se toca
    if brilloActual(pd) ~= M.sistema.nivelKOReader(M.NIVEL) then return false end
    pd:setIntensityHW(pd.fl_intensity)
    return true
end

--- Un gesto: cuenta como actividad. Devuelve true si hay que comérselo (despertó la luz).
function M.gesto()
    local ahora = M.sistema.ahora()
    M.ultimo = ahora
    if ahora < M.tragar_hasta then return true end
    if M.restaurar() then
        M.tragar_hasta = ahora + M.TRAGAR
        return true
    end
    return false
end

function M.iniciar()
    if M.iniciada then return end
    M.iniciada = true
    M.ultimo = M.sistema.ahora()
    local UIManager = require("ui/uimanager")
    local original = UIManager.handleInputEvent
    UIManager.handleInputEvent = function(this, ev)
        if type(ev) == "table" and ev.handler == "onGesture" then
            if M.gesto() then return end
        elseif type(ev) == "string" then
            -- dormir, despertar, cargar…: cuenta como actividad (al despertar no se baja enseguida)
            M.ultimo = M.sistema.ahora()
        end
        return original(this, ev)
    end
    local quit = UIManager.quit
    UIManager.quit = function(this, ...)
        M.restaurar()
        return quit(this, ...)
    end
    local function ciclo()
        M.revisar()
        M.sistema.programar(M.REVISAR, ciclo)
    end
    M.sistema.programar(M.REVISAR, ciclo)
end

return M
