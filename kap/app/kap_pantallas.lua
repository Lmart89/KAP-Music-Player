--[[--
KAP: las pantallas. Port de las de K3 Audio Player (k3aplayer_screens) al Paperwhite 4, táctil:
botones redondos, píldoras y tarjetas suaves, en grises que la tinta electrónica distingue.

    Player:new{}   lo que suena: portada, título, progreso, 5 botones, píldoras y «A continuación»
    Songs:new{}    la lista de canciones con «Todas» y «Aleatorio»

Con el dedo:
  * Reproductor: los 5 botones; la barra de progreso salta a ese punto; las píldoras cambian
    volumen, repetir y aleatorio; una fila de «A continuación» la pone a sonar; tocar el título
    abre la lista; deslizar a la izquierda / derecha cambia de canción; ☰ abre las opciones.
  * Lista: una fila la pone a sonar; «Todas» y «Aleatorio»; deslizar o los botones de abajo
    cambian de página; la flecha de arriba vuelve al reproductor.

Refresco: solo la parte que cambia (un botón, una fila, el progreso) y con «ui», sin destello.
--]]--

local Blitbuffer = require("ffi/blitbuffer")
local BottomContainer = require("ui/widget/container/bottomcontainer")
local ButtonDialog = require("ui/widget/buttondialog")
local CenterContainer = require("ui/widget/container/centercontainer")
local Device = require("device")
local Font = require("ui/font")
local FrameContainer = require("ui/widget/container/framecontainer")
local Geom = require("ui/geometry")
local GestureRange = require("ui/gesturerange")
local HorizontalGroup = require("ui/widget/horizontalgroup")
local HorizontalSpan = require("ui/widget/horizontalspan")
local IconWidget = require("ui/widget/iconwidget")
local InfoMessage = require("ui/widget/infomessage")
local InputContainer = require("ui/widget/container/inputcontainer")
local InputDialog = require("ui/widget/inputdialog")
local LeftContainer = require("ui/widget/container/leftcontainer")
local LineWidget = require("ui/widget/linewidget")
local OverlapGroup = require("ui/widget/overlapgroup")
local ProgressWidget = require("ui/widget/progresswidget")
local RightContainer = require("ui/widget/container/rightcontainer")
local Size = require("ui/size")
local TextBoxWidget = require("ui/widget/textboxwidget")
local TextWidget = require("ui/widget/textwidget")
local UIManager = require("ui/uimanager")
local VerticalGroup = require("ui/widget/verticalgroup")
local VerticalSpan = require("ui/widget/verticalspan")
local Widget = require("ui/widget/widget")
local datetime = require("datetime")
local T = require("ffi/util").template
local Mp3 = require("kap_mp3")
local Music = require("kap_musica")
local Idioma = require("kap_idioma")
local tr = Idioma.tr
local Screen = Device.screen
local ffi_ok, ffi = pcall(require, "ffi")

local BLACK, WHITE = Blitbuffer.COLOR_BLACK, Blitbuffer.COLOR_WHITE
local FOCUS = Blitbuffer.COLOR_GRAY_B     -- gris de lo tocado
local PILL = Blitbuffer.COLOR_GRAY_D      -- fondo de píldora
local CARD = Blitbuffer.COLOR_GRAY_E      -- fondo de tarjeta
local DIM = Blitbuffer.COLOR_GRAY_5       -- texto secundario

-- símbolos de la fuente de iconos de KOReader (nerdfonts/symbols.ttf)
local I = {
    music = "\u{F001}", play = "\u{F04B}", pause = "\u{F04C}", stop = "\u{F04D}",
    prev = "\u{F048}", next = "\u{F051}", volume = "\u{F028}", clock = "\u{F017}",
    shuffle = "\u{F074}", ["repeat"] = "\u{F01E}", list = "\u{F03A}", go = "\u{F04E}",
    folder = "\u{F07B}", wifi = "\u{F1EB}", exit = "\u{F08B}", bluetooth = "\u{F293}",
    info = "\u{F05A}", upload = "\u{F093}", network = "\u{F0E8}", language = "\u{F0AC}",
}

-- Densidad: las medidas vienen del diseño del K3 (600 px, 167 ppp) y KOReader las agranda ~1,8×
-- en las pantallas de 300 ppp (PW3, PW4…), donde todo quedaba grueso y cabía poco. Ahí se dibuja
-- más fino (80 %): los botones siguen grandes para el dedo y caben más filas.
local DENS = (Screen:getDPI() or 167) >= 250 and 0.8 or 1

local function px(n) return Screen:scaleBySize(n * DENS) end

---------------------------------------------------------------- estilo «tarjetas suaves»
-- Las medidas del diseño están en puntos del boceto: la pantalla del PW4 (1072 px de ancho)
-- dibujada a 536. u(x) los pasa a píxeles de esta pantalla.
local function u(x) return math.floor(x * Screen:getWidth() / 536 + 0.5) end

local GRAY_LINE = Blitbuffer.COLOR_GRAY_E -- separadores y fondo de las tarjetas
local GRAY_SOFT = Blitbuffer.COLOR_GRAY_D -- carril del progreso
local GRAY_EDGE = Blitbuffer.COLOR_GRAY_B -- borde de los chips
local GRAY_TEXT = Blitbuffer.COLOR_GRAY_4 -- texto secundario

-- La fuente Inter (app/fonts). Font:getFace solo busca en la carpeta de fuentes de KOReader:
-- se le da la ruta relativa a esa carpeta. Sin Inter, la de KOReader (con negrita sintética).
local APP_DIR = (debug.getinfo(1, "S").source or ""):match("^@(.*)[/\\]") or "."
local INTER = { regular = "Inter-Regular.ttf", semi = "Inter-SemiBold.ttf", bold = "Inter-Bold.ttf" }
local inter_rutas = {}

local function rutaInter(peso)
    local r = inter_rutas[peso]
    if r ~= nil then return r or nil end
    inter_rutas[peso] = false
    local ok, ruta = pcall(function()
        local util = require("ffi/util")
        local base = util.realpath(require("fontlist").fontdir)
        local dest = util.realpath(APP_DIR .. "/fonts/" .. INTER[peso])
        if not (base and dest) then return nil end
        local subir = select(2, base:gsub("/[^/]+", ""))
        return string.rep("../", subir) .. (dest:gsub("^/", ""))
    end)
    if ok and ruta then inter_rutas[peso] = ruta end
    return inter_rutas[peso] or nil
end

--- La cara de letra de un peso (regular, semi, bold) a un tamaño en píxeles de la pantalla.
-- Devuelve también si es Inter (si no, la negrita la pone TextWidget).
local function cara(peso, pixeles)
    local tam = pixeles / (Screen:scaleBySize(1000) / 1000)
    local ruta = rutaInter(peso)
    local f = ruta and Font:getFace(ruta, tam)
    if f then return f, true end
    return Font:getFace("cfont", tam), false
end

local function textoCon(t, peso, pixeles, o)
    local f, inter = cara(peso, pixeles)
    return TextWidget:new{ text = t, face = f, bold = (not inter) and peso ~= "regular",
        fgcolor = o.color or BLACK, max_width = o.max }
end

--- Texto con las medidas del boceto: tx("Canciones", 30, { bold = true }).
local function tx(t, tam, o)
    o = o or {}
    return textoCon(t, o.bold and "bold" or (o.semi and "semi") or "regular", u(tam), o)
end

--- Texto con las medidas de antes (las pantallas de Wi-Fi, Acerca de y el volumen).
local function text(t, size, o)
    o = o or {}
    return textoCon(t, o.bold and "semi" or "regular", Screen:scaleBySize(math.floor(size * DENS + 0.5)), o)
end

--- ¿El gesto cae dentro del widget ya pintado?
local function dentro(w, ges)
    local d = w and w.dimen
    return d and d.x and ges and ges.pos and ges.pos:intersectWith(d)
end

---------------------------------------------------------------- iconos SVG
-- Se rasterizan una vez (NanoSVG, en C), se aplanan sobre su fondo en el formato de la pantalla y
-- se guardan; después se pintan copiando bytes. Si un SVG no sirve, se usa el dibujo de reserva.

local ICON_DIR = ((debug.getinfo(1, "S").source or ""):match("^@(.*)[/\\]") or ".") .. "/iconos/"
local flats = {}

local function flat(name, w, h, bg, odd)
    local key = table.concat({ name, w, h, bg.a or 0, odd and 1 or 0 }, "|")
    local p = flats[key]
    if p ~= nil then return p or nil end
    flats[key] = false
    if not Screen.bb or not ffi_ok then return nil end
    local ok, svg = pcall(function()
        return require("ui/renderimage"):renderSVGImageFile(ICON_DIR .. name .. ".svg", w, h)
    end)
    if not ok or not svg then
        require("logger").warn("[KAP] icono sin dibujar:", name, ok and "" or tostring(svg))
        return nil
    end
    local left = odd and 1 or 0
    local width = w + left
    width = width + width % 2
    local ok2, b = pcall(function()
        local b = Blitbuffer.new(width, h, Screen.bb:getType())
        b:fill(bg)
        b:alphablitFrom(svg, left, 0, 0, 0, w, h)
        return b
    end)
    pcall(function() svg:free() end)
    if not ok2 then return nil end
    flats[key] = b
    return b
end

local Icon = Widget:extend{ name = nil, w = 0, h = 0, bg = WHITE }

function Icon:getSize() return Geom:new{ w = self.w, h = self.h } end

function Icon:paintTo(bb, x, y)
    self.dimen = Geom:new{ x = x, y = y, w = self.w, h = self.h }
    local t = bb:getType()
    local div = (t == Blitbuffer.TYPE_BB4 and 2) or (t == Blitbuffer.TYPE_BB8 and 1) or nil
    local odd = div == 2 and x % 2 == 1
    local p = flat(self.name, self.w, self.h, self.bg, odd)
    if not p then return end
    local x0 = odd and x - 1 or x
    if div and p:getType() == t and bb:getRotation() == 0 and bb:getInverse() == 0 and p:getInverse() == 0
        and x0 >= 0 and y >= 0 and y + p.h <= bb.h and (x0 + p.w) / div <= bb.stride then
        local nb = p.w / div
        local dst = ffi.cast("uint8_t *", bb.data) + y * bb.stride + x0 / div
        local src = ffi.cast("uint8_t *", p.data)
        for r = 0, p.h - 1 do ffi.copy(dst + r * bb.stride, src + r * p.stride, nb) end
    else
        bb:blitFrom(p, x0, y, 0, 0, p.w, p.h)
    end
end

local function icon(name, w, h, bg, fallback)
    if Screen.bb and flat(name, w, h, bg or WHITE, false) then
        return Icon:new{ name = name, w = w, h = h, bg = bg or WHITE }
    end
    return fallback()
end

--- Píldora: texto sobre un fondo redondeado (o con borde).
local function pill(t, o)
    o = o or {}
    return FrameContainer:new{
        background = o.bg or PILL, bordersize = o.border or 0, color = BLACK,
        radius = px(16), padding = 0,
        padding_left = px(14), padding_right = px(14), padding_top = px(6), padding_bottom = px(6),
        text(t, o.size or 16, { bold = true, color = o.color }),
    }
end

local function ends(left, right, width)
    local h = math.max(left:getSize().h, right:getSize().h)
    return OverlapGroup:new{
        dimen = Geom:new{ w = width, h = h },
        LeftContainer:new{ dimen = Geom:new{ w = width, h = h }, left },
        RightContainer:new{ dimen = Geom:new{ w = width, h = h }, right },
    }
end

local function centered(w, width)
    return CenterContainer:new{ dimen = Geom:new{ w = width, h = w:getSize().h }, w }
end

--- Un marco sin borde: se puede repintar solo (repaintPart) y sabe dónde quedó (para los toques).
local function frame(w)
    return FrameContainer:new{ bordersize = 0, padding = 0, margin = 0, w }
end

--- Lista de opciones con ✓ en la actual.
local function choose(title, choices)
    local dialog
    local rows = {}
    for _k, o in ipairs(choices) do
        if o.section then -- rótulo de un grupo: no hace nada
            rows[#rows + 1] = { { text = o.section, enabled = false, callback = function() end } }
        else
            rows[#rows + 1] = { { text = (o.current and "✓ " or "") .. o.text, callback = function()
                UIManager:close(dialog)
                o.on_tap()
            end } }
        end
    end
    rows[#rows + 1] = { { text = tr("Cancel"), callback = function() UIManager:close(dialog) end } }
    dialog = ButtonDialog:new{ title = title, title_align = "center", buttons = rows }
    UIManager:show(dialog)
end

local REPEAT_TEXT = { all = "all", one = "one", off = "off" } -- (se traducen al usarlas)

local M = {}

---------------------------------------------------------------- base de las dos pantallas

local Screen_ = InputContainer:extend{
    covers_fullscreen = true,
    title = nil,        -- junto a la flecha de volver (Wi-Fi, Acerca de); las pestañas llevan el suyo
    icono_barra = nil,  -- "chevron.left" en las pantallas que se abren encima y se cierran
    tab = nil,          -- "playing", "songs" o "radio": la pantalla es una pestaña (barra de abajo)
}

-- La barra de pestañas de abajo. «Más» abre el panel de opciones.
local TABS = {
    { id = "playing", texto = "Playing", icono = "tab_playing" },
    { id = "songs", texto = "Songs", icono = "tab_songs" },
    { id = "radio", texto = "Radio", icono = "tab_radio" },
    { id = "more", texto = "More", icono = "tab_more" },
}

function Screen_:init()
    self.dimen = Geom:new{ x = 0, y = 0, w = Screen:getWidth(), h = Screen:getHeight() }
    self.ges_events = {
        Tap = { GestureRange:new{ ges = "tap", range = self.dimen } },
        Swipe = { GestureRange:new{ ges = "swipe", range = self.dimen } },
        Hold = { GestureRange:new{ ges = "hold", range = self.dimen } },
    }
    self.listener = function(change) if not self.closed then self:onMusicChange(change) end end
    Music.listen(self.listener)
    self:build()
end

--- Hora, Wi-Fi y batería.
local function deviceStatus()
    local e = { time = datetime.secondsToHour(os.time(), G_reader_settings:isTrue("twelve_hour_clock")) }
    local ok, NetworkMgr = pcall(require, "ui/network/manager")
    e.wifi = ok and NetworkMgr and NetworkMgr:isConnected() and true or false
    if Device:hasBattery() then
        local powerd = Device:getPowerDevice()
        local level = powerd:getCapacity()
        local symbol = powerd:getBatterySymbol(powerd:isCharged(), powerd:isCharging(), level) or ""
        e.battery = string.format("%s %d%%", symbol, level)
    end
    return e
end

--- La insignia (♪ ▶ o ♪ ‖ en una píldora negra), la hora, el Wi-Fi y la batería.
function Screen_:statusGroup()
    local e = deviceStatus()
    local function s(t, color) return tx(t, 13, { semi = true, color = color }) end
    local gap = HorizontalSpan:new{ width = u(12) }
    local group = HorizontalGroup:new{ align = "center" }
    local badge = Music.badge()
    if badge then
        group[#group + 1] = FrameContainer:new{
            background = BLACK, bordersize = 0, radius = u(9),
            padding = 0, padding_left = u(8), padding_right = u(8), padding_top = u(1), padding_bottom = u(1),
            s(badge, WHITE),
        }
        group[#group + 1] = gap
    end
    group[#group + 1] = s(e.time)
    group[#group + 1] = gap
    group[#group + 1] = s(I.wifi, e.wifi and BLACK or Blitbuffer.COLOR_GRAY)
    if e.battery then
        group[#group + 1] = gap
        group[#group + 1] = s(e.battery)
    end
    self.status_text = (badge or "") .. "|" .. e.time .. "|" .. tostring(e.wifi) .. "|" .. (e.battery or "")
    return group
end

--- Barra de arriba, sin caja ni línea: a la derecha la hora, el Wi-Fi y la batería; a la
-- izquierda, en las pantallas que se cierran, la flecha y su título.
function Screen_:topBar(screen_w)
    local height = u(44)
    local group = self:statusGroup()
    local reserve = 0
    if self.status_text:sub(1, 1) == "|" then
        -- sitio para la insignia ♪ ▶, que aparece al sonar algo
        reserve = tx("\u{F001} \u{F04B}", 13, { semi = true }):getSize().w + u(16) + u(12)
    end
    -- holgura: el símbolo de la batería cambia de ancho (cargando, otro nivel) y se repinta solo
    -- esta zona; sin ella el grupo nuevo se salía por la izquierda, encima del Wi-Fi
    reserve = reserve + u(30)
    self.status_widget = RightContainer:new{
        dimen = Geom:new{ w = group:getSize().w + reserve, h = group:getSize().h },
        group,
    }
    local d = self.status_widget.dimen
    self.status_area = Geom:new{ x = screen_w - u(24) - d.w, y = math.floor((height - d.h) / 2), w = d.w, h = d.h }
    local left = HorizontalGroup:new{ align = "center", HorizontalSpan:new{ width = u(16) } }
    self.menu_frame, self.menu_area = nil, nil
    if self.icono_barra then
        local size = u(26)
        self.menu_frame = frame(IconWidget:new{ icon = self.icono_barra, width = size, height = size })
        left[#left + 1] = self.menu_frame
        left[#left + 1] = HorizontalSpan:new{ width = u(8) }
        left[#left + 1] = tx(tr(self.title or ""), 17, { semi = true, max = screen_w - d.w - u(120) })
        -- zona de toque generosa: toda la esquina izquierda de la barra
        self.menu_area = Geom:new{ x = 0, y = 0, w = u(160), h = height }
    end
    local dimen = Geom:new{ w = screen_w, h = height }
    return OverlapGroup:new{
        dimen = dimen,
        LeftContainer:new{ dimen = dimen, left },
        RightContainer:new{ dimen = dimen, HorizontalGroup:new{ align = "center",
            self.status_widget, HorizontalSpan:new{ width = u(24) } } },
    }
end

--- La barra de pestañas: icono y nombre; la de esta pantalla en negrita y con el icono lleno.
function Screen_:tabBar(screen_w)
    local cell_w = math.floor(screen_w / #TABS)
    local height = u(72)
    local row = HorizontalGroup:new{ align = "center" }
    self.tab_frames = {}
    for n, t in ipairs(TABS) do
        local on = t.id == self.tab
        local side = u(24)
        local ic = icon(t.icono .. (on and "_on" or ""), side, side, WHITE, function()
            return CenterContainer:new{ dimen = Geom:new{ w = side, h = side }, tx("•", 18, { bold = on }) }
        end)
        local cell = CenterContainer:new{
            dimen = Geom:new{ w = n == #TABS and screen_w - cell_w * (#TABS - 1) or cell_w, h = height },
            VerticalGroup:new{ align = "center", ic, VerticalSpan:new{ width = u(4) },
                tx(tr(t.texto), 12, { bold = on, color = on and BLACK or GRAY_TEXT }) },
        }
        self.tab_frames[n] = frame(cell)
        row[#row + 1] = self.tab_frames[n]
    end
    return VerticalGroup:new{ align = "left",
        LineWidget:new{ background = GRAY_SOFT, dimen = Geom:new{ w = screen_w, h = math.max(1, u(1)) } },
        row }
end

--- Rehace hora, Wi-Fi y batería si cambiaron; refresca solo esa esquina.
function Screen_:updateStatus()
    if self.closed or not self.status_widget or UIManager:getNthTopWidget() ~= self then return end
    local before = self.status_text
    local group = self:statusGroup()
    if self.status_text == before then return end
    self.status_widget[1] = group
    local z = self.status_area
    if z and Screen.bb then
        Screen.bb:paintRect(z.x, z.y, z.w, z.h, WHITE)
        self.status_widget:paintTo(Screen.bb, z.x, z.y)
        UIManager:setDirty(nil, function() return "ui", Geom:new{ x = z.x, y = z.y, w = z.w, h = z.h } end)
        if self.copy_ok then self:saveCopy(z) end
        return
    end
    UIManager:setDirty(self, "ui")
end

function Screen_:scheduleStatus()
    self.clock = self.clock or function()
        if self.closed then return end
        self:updateStatus()
        UIManager:scheduleIn(60, self.clock)
    end
    UIManager:unschedule(self.clock)
    UIManager:scheduleIn(60, self.clock)
end

function Screen_:onNetworkConnected() self:updateStatus() end
function Screen_:onNetworkDisconnected() self:updateStatus() end

--- La pantalla: la barra de arriba y el contenido; abajo el pie (si hay) y, en las pestañas, la
-- barra de pestañas.
function Screen_:assemble(content, footer)
    local w, h = Screen:getWidth(), Screen:getHeight()
    local bar = self:topBar(w)
    self.bar_height = bar:getSize().h
    local bottom = VerticalGroup:new{ align = "center" }
    if footer then
        self.footer_frame = frame(footer)
        bottom[#bottom + 1] = self.footer_frame
    end
    self.tab_frames = nil
    if self.tab then bottom[#bottom + 1] = self:tabBar(w) end
    self[1] = FrameContainer:new{
        width = w, height = h, background = WHITE, bordersize = 0, padding = 0, margin = 0,
        OverlapGroup:new{
            dimen = Geom:new{ w = w, h = h },
            VerticalGroup:new{ align = "center", bar, content },
            BottomContainer:new{ dimen = Geom:new{ w = w, h = h }, bottom },
        },
    }
end

--- Alto de lo que va abajo (pie y pestañas), para calcular cuánto cabe arriba.
function Screen_:bottomHeight(footer)
    return (footer and footer:getSize().h or 0) + (self.tab and (u(72) + math.max(1, u(1))) or 0)
end

function Screen_:redraw()
    self.copy_ok = false
    self:build()
    UIManager:setDirty(self, "ui")
end

--- Copia de la pantalla pintada: al cerrarse algo encima (el panel, un aviso) basta volver a ponerla.
--- Con area (y ya hay copia) solo copia esas filas: copiar la pantalla entera (1,5 MB) cada segundo,
--- por el progreso, le quitaba tiempo a los toques.
function Screen_:saveCopy(area)
    local bb = Screen.bb
    if not bb or not ffi_ok then return end
    local size = bb.stride * bb.h
    if area and self.copy and self.copy_size == size and bb:getRotation() == 0 then
        local y0 = math.max(0, math.floor(area.y))
        local y1 = math.min(bb.h, math.ceil(area.y + area.h))
        if y1 > y0 then
            local off = y0 * bb.stride
            ffi.copy(ffi.cast("uint8_t *", self.copy.data) + off, ffi.cast("uint8_t *", bb.data) + off,
                (y1 - y0) * bb.stride)
        end
        return
    end
    if not self.copy or self.copy_size ~= size then
        if self.copy then pcall(function() self.copy:free() end) end
        local ok, c = pcall(bb.copy, bb)
        self.copy, self.copy_size = ok and c or nil, size
    else
        ffi.copy(self.copy.data, bb.data, size)
    end
    self.copy_ok = self.copy ~= nil
end

function Screen_:dropCopy()
    if self.copy then pcall(function() self.copy:free() end) end
    self.copy, self.copy_ok = nil, false
end

--- Repinta solo un marco con contenido nuevo. bg: el color detrás del marco.
function Screen_:repaintPart(fr, new, bg)
    if new then fr[1] = new end
    if self.closed or UIManager:getNthTopWidget() ~= self then
        self.copy_ok = false
        return true
    end
    local d = fr.dimen
    if not d or not d.x then return false end
    local area = Geom:new{ x = d.x, y = d.y, w = d.w, h = d.h }
    if not Screen.bb then
        UIManager:setDirty(self, function() return "ui", area end)
        return true
    end
    Screen.bb:paintRect(area.x, area.y, area.w, area.h, bg or WHITE)
    fr:paintTo(Screen.bb, area.x, area.y)
    UIManager:setDirty(nil, function() return "ui", area end)
    if self.copy_ok then self:saveCopy(area) end
    return true
end

function Screen_:paintTo(bb, x, y)
    local full = Screen.bb ~= nil and bb == Screen.bb and x == 0 and y == 0
    if full and self.copy_ok and self.copy and self.copy_size == bb.stride * bb.h then
        ffi.copy(bb.data, self.copy.data, self.copy_size)
        UIManager:nextTick(function()
            if not self.closed and UIManager:getNthTopWidget() == self then
                self.status_text = nil
                self:updateStatus()
                self:saveCopy()
            end
        end)
        return
    end
    InputContainer.paintTo(self, bb, x, y)
    if full then self:saveCopy() end
end

function Screen_:onTap(_, ges)
    if self.menu_area and ges.pos:intersectWith(self.menu_area) then
        self:onMenu()
        return true
    end
    for n, fr in ipairs(self.tab_frames or {}) do
        if dentro(fr, ges) then
            M.irA(TABS[n].id, self)
            return true
        end
    end
    return self:tocar(ges) or true
end

--- Cambia de pestaña: cierra esta pantalla y abre la otra («Más» abre el panel de opciones).
function M.irA(id, desde, o)
    if id == "more" then return M.menu(desde) end
    if desde and desde.tab == id and not o then return end
    local cls = (id == "songs" and M.Songs) or (id == "radio" and M.Radio) or M.Player
    if desde then UIManager:close(desde) end
    UIManager:show(cls:new(o or {}))
end

--- Zona de la orilla izquierda: deslizar desde ahí hacia la derecha abre el menú (como tocar ☰).
local ORILLA = 0.15

function Screen_:onSwipe(_, ges)
    if ges.direction == "east" and ges.pos.x < Screen:getWidth() * ORILLA then
        self:onMenu()
    elseif ges.direction == "west" then self:deslizar(1)
    elseif ges.direction == "east" then self:deslizar(-1) end
    return true
end

function Screen_:tocar() end
function Screen_:deslizar() end
function Screen_:mantener() end

--- Mantener el dedo (en la biblioteca: añadir a una lista).
function Screen_:onHold(_, ges)
    if self:mantener(ges) then return true end
    return self:tocar(ges) or true
end

--- La flecha de arriba (o deslizar desde la orilla): en una pestaña abre «Más»; si no, cierra.
function Screen_:onMenu()
    if self.tab then M.menu(self) else UIManager:close(self) end
    return true
end

function Screen_:onClose()
    UIManager:close(self)
    return true
end

function Screen_:onShow()
    UIManager:setDirty(self, "ui")
    self:scheduleStatus()
    return true
end

function Screen_:onCloseWidget()
    self.closed = true
    self:dropCopy()
    local below = UIManager:getNthTopWidget()
    if below and below ~= self and below.copy_ok ~= nil then below.copy_ok = false end
    Music.forget(self.listener)
    if self.clock then UIManager:unschedule(self.clock) end
    UIManager:setDirty(nil, "ui")
end

function Screen_:onSuspend()
    Music.onSuspend()
end

---------------------------------------------------------------- reproductor

local Player = Screen_:extend{
    name = "kap_reproductor",
    tab = "playing",
}

local BUTTONS = { "minus", "prev", "play", "next", "plus" }
local SALTO = 15 -- segundos de −15 / +15

--- Un chip: texto en una píldora con borde gris, o negra si está activo. o.w: ancho fijo del texto.
local function chip(t, activo, o)
    o = o or {}
    local label = tx(t, 13, { semi = true, color = activo and WHITE or BLACK })
    local border = activo and 0 or math.max(1, u(1.5))
    local inner_w = o.w or label:getSize().w
    return FrameContainer:new{
        background = activo and BLACK or WHITE, bordersize = border, color = GRAY_EDGE,
        radius = u(22), padding = 0, padding_left = u(16) - border, padding_right = u(16) - border,
        CenterContainer:new{ dimen = Geom:new{ w = inner_w, h = u(44) - 2 * border }, label },
    }
end

function Player:build()
    local w = Screen:getWidth()
    self.header_frame = frame(self:header())

    self.progress_frame = FrameContainer:new{
        bordersize = 0, padding = 0, width = w, height = u(40),
        self:progressGroup(),
    }

    local row = self:buttonRow()
    self.buttons_frame = FrameContainer:new{
        bordersize = 0, padding = 0, width = w, height = row:getSize().h,
        row,
    }

    -- los chips; el del volumen tiene ancho fijo (cambia al tocarlo)
    self.volume_frame = frame(self:volumeChip())
    local modo = Music.repeatMode()
    self.repeat_frame = frame(chip(T(tr("Repeat: %1"), tr(REPEAT_TEXT[modo])), modo ~= "off"))
    self.shuffle_frame = frame(chip(T(tr("Shuffle: %1"), Music.shuffle() and tr("on") or tr("off")), Music.shuffle()))
    local chips = { self.volume_frame, self.repeat_frame, self.shuffle_frame }
    local left = Music.sleepLeft()
    self.sleep_frame = nil
    if left then
        self.sleep_frame = frame(chip(T(tr("Stops in %1 min"), left), false))
        chips[#chips + 1] = self.sleep_frame
    end
    local chip_rows = VerticalGroup:new{ align = "center" }
    local chip_row = HorizontalGroup:new{ align = "center" }
    local row_w = 0
    for _k, ch in ipairs(chips) do
        local cw = ch:getSize().w
        if row_w > 0 and row_w + u(10) + cw > w - 2 * u(24) then
            chip_rows[#chip_rows + 1] = chip_row
            chip_rows[#chip_rows + 1] = VerticalSpan:new{ width = u(10) }
            chip_row, row_w = HorizontalGroup:new{ align = "center" }, 0
        end
        if row_w > 0 then chip_row[#chip_row + 1] = HorizontalSpan:new{ width = u(10) } end
        chip_row[#chip_row + 1] = ch
        row_w = row_w + (row_w > 0 and u(10) or 0) + cw
    end
    chip_rows[#chip_rows + 1] = chip_row

    -- sin Bluetooth, una línea encima de las pestañas lo recuerda
    local pie = self:textoPie()
    local footer = pie and FrameContainer:new{ bordersize = 0, padding = u(10),
        centered(tx(pie, 13, { color = GRAY_TEXT, max = w - u(40) }), w - u(20)) }
    Music.saveDurations()

    local content = VerticalGroup:new{
        align = "center",
        VerticalSpan:new{ width = u(8) },
        self.header_frame,
        VerticalSpan:new{ width = u(22) },
        self.progress_frame,
        VerticalSpan:new{ width = u(14) },
        self.buttons_frame,
        VerticalSpan:new{ width = u(22) },
        centered(chip_rows, w),
    }
    self:assemble(content, footer)
end

--- Pie: solo si no hay un parlante o audífonos conectados.
function Player:textoPie()
    local nombre = M.dispositivoBluetooth and M.dispositivoBluetooth()
    if nombre then return nil end
    return I.bluetooth .. "  " .. tr("No Bluetooth: connect a speaker in the Kindle settings")
end

--- La carátula grande, centrada, y debajo el título y qué es.
function Player:header()
    local w = Screen:getWidth()
    local c, index = Music.current()
    local list = Music.songs()
    local st = not c and Music.station()
    local side = u(232)
    local bb = c and M.portadas() and require("kap_portada").forSong(c, side)
    local cover = bb and M.Picture:new{ bb = bb } or icon(st and "b_radio" or "cover", side, side, WHITE, function()
        return FrameContainer:new{
            background = GRAY_LINE, bordersize = 0, radius = u(28), padding = 0,
            CenterContainer:new{ dimen = Geom:new{ w = side, h = side },
                tx(st and I.wifi or I.music, 96, { color = Blitbuffer.COLOR_GRAY_5 }) },
        }
    end)
    local max = w - 2 * u(32)
    local title, sub
    if st then
        title, sub = st.name, tr("Internet radio · tap here to see the stations")
    elseif c then
        title = c.title
        sub = T(tr("%1 · song %2 of %3"), Music.playing() and tr("Playing") or tr("Paused"), index, #list)
        local donde = M.nombreFuente()
        if donde then sub = sub .. " · " .. donde end
    else
        title, sub = tr("Choose a song"), T(tr("%1 songs · tap here or the Songs tab"), #list)
    end
    return CenterContainer:new{ dimen = Geom:new{ w = w, h = side + u(18) + u(30) + u(6) + u(20) },
        VerticalGroup:new{ align = "center",
            cover,
            VerticalSpan:new{ width = u(18) },
            tx(title, 24, { bold = true, max = max }),
            VerticalSpan:new{ width = u(6) },
            tx(sub, 15, { color = GRAY_TEXT, max = max }),
        } }
end

--- Los cinco botones, repartidos a lo ancho; cada uno en su marco.
function Player:buttonRow()
    local e = Music.status()
    local row = HorizontalGroup:new{ align = "center" }
    self.button_frames = {}
    for n, id in ipairs(BUTTONS) do
        if n > 1 then row[#row + 1] = HorizontalSpan:new{ width = u(30) } end
        self.button_frames[n] = frame(self:button(id, false, e))
        row[#row + 1] = self.button_frames[n]
    end
    return centered(row, Screen:getWidth())
end

function Player:repaintButtons(which, pressed)
    local e = Music.status()
    for _k, n in ipairs(which) do
        local fr = self.button_frames and self.button_frames[n]
        if not (fr and fr.dimen and fr.dimen.x) then
            return self:repaintPart(self.buttons_frame, self:buttonRow())
        end
        if not self:repaintPart(fr, self:button(BUTTONS[n], pressed == n, e)) then return false end
    end
    return true
end

--- Otra canción: carátula y título, progreso y botones, sin la barra ni los chips.
function Player:changeTrack()
    local ok = self:repaintPart(self.header_frame, self:header())
    ok = self:repaintPart(self.progress_frame, self:progressGroup()) and ok
    ok = self:repaintButtons({ 1, 2, 3, 4, 5 }) and ok
    if not ok then self:redraw() end
end

--- El chip del volumen, siempre tan ancho como «Volumen 100 %».
function Player:volumeChip()
    local w = tx(T(tr("Volume %1 %"), 100), 13, { semi = true }):getSize().w
    return chip(T(tr("Volume %1 %"), Music.volume()), false, { w = w })
end

--- La barra de progreso (fina, redondeada) y debajo el tiempo, «EN VIVO» o la duración.
function Player:progressGroup()
    local w = Screen:getWidth()
    local width = w - 2 * u(32)
    self.bar_width = width
    local e = Music.status()
    local c = Music.current()
    local dur = (e.dur and e.dur > 0) and e.dur or (c and Music.duration(c)) or 0
    local pos = math.min(e.pos or 0, dur > 0 and dur or math.huge)
    self.shown_sec = math.floor(pos)
    local bar = ProgressWidget:new{
        width = width, height = u(8), percentage = dur > 0 and pos / dur or 0,
        radius = u(4), bordersize = 0, margin_h = 0, margin_v = 0,
        bgcolor = GRAY_SOFT, fillcolor = BLACK,
    }
    local live = not c and Music.station() and Music.playing()
    local times = ends(tx(Mp3.time(pos), 13, { semi = true }),
        tx(live and tr("LIVE") or (dur > 0 and Mp3.time(dur) or "--:--"), 13, { color = GRAY_TEXT }), width)
    return CenterContainer:new{ dimen = Geom:new{ w = w, h = u(40) },
        VerticalGroup:new{ align = "center", bar, VerticalSpan:new{ width = u(10) }, times } }
end

--- Un botón: la píldora negra de play / pausa, ⏮ y ⏭ sin borde, y −15 / +15 en un círculo gris.
-- pressed: un momento en gris al tocarlo.
function Player:button(id, pressed, e)
    local suffix = pressed and "_focus" or ""
    if id == "play" then
        local bw, bh = u(112), u(72)
        local paused_icon = e.state == "playing"
        return icon("b_" .. (paused_icon and "pause" or "play") .. suffix, bw, bh, WHITE, function()
            return FrameContainer:new{
                background = pressed and Blitbuffer.COLOR_GRAY_5 or BLACK, bordersize = 0, radius = bh / 2,
                padding = 0,
                CenterContainer:new{ dimen = Geom:new{ w = bw, h = bh },
                    tx(paused_icon and I.pause or I.play, 26, { color = WHITE }) },
            }
        end)
    end
    if id == "prev" or id == "next" then
        local side = u(60)
        return icon("b_" .. id .. suffix, side, side, WHITE, function()
            return FrameContainer:new{ background = pressed and GRAY_SOFT or WHITE, bordersize = 0,
                radius = side / 2, padding = 0,
                CenterContainer:new{ dimen = Geom:new{ w = side, h = side },
                    tx(id == "prev" and I.prev or I.next, 22) } }
        end)
    end
    local side = u(52)
    local label = tx(id == "minus" and ("−" .. SALTO) or ("+" .. SALTO), 13, { semi = true })
    local dimen = Geom:new{ w = side, h = side }
    local bg = icon("b_round" .. suffix, side, side, WHITE, function()
        return FrameContainer:new{ background = pressed and GRAY_EDGE or GRAY_LINE, bordersize = 0,
            radius = side / 2, padding = 0, Widget:new{ dimen = dimen } }
    end)
    return OverlapGroup:new{ dimen = dimen, bg, CenterContainer:new{ dimen = dimen, label } }
end

function Player:onMusicChange(change)
    if change == "pos" then
        -- el tiempo cada segundo (solo la zona del progreso)
        local e = Music.status()
        if math.floor(e.pos or 0) == self.shown_sec then return end
        self:repaintPart(self.progress_frame, self:progressGroup())
        return
    end
    if change == "volume" then
        self:repaintPart(self.volume_frame, self:volumeChip())
        return
    end
    if change == "state" then
        local state = Music.status().state
        if state == "playing" or state == "paused" then
            self:repaintButtons({ 3 })
            self:repaintPart(self.header_frame, self:header())
            return
        end
    end
    if change == "track" then return self:changeTrack() end
    self:redraw()
end

--- El botón se ve apretado un momento (gris) y luego hace lo suyo.
function Player:apretar(n)
    self:repaintButtons({ n }, n)
    UIManager:scheduleIn(0.15, function()
        if self.closed then return end
        self:activateButton(BUTTONS[n])
        self:repaintButtons({ n })
    end)
end

function Player:activateButton(id)
    if id == "prev" then Music.prev()
    elseif id == "minus" then Music.move(-SALTO)
    elseif id == "play" then Music.toggle()
    elseif id == "plus" then Music.move(SALTO)
    elseif id == "next" then Music.next(true)
    end
end

function Player:tocar(ges)
    for n, fr in ipairs(self.button_frames or {}) do
        if dentro(fr, ges) then self:apretar(n) return true end
    end
    if dentro(self.progress_frame, ges) then
        local e = Music.status()
        local w = Screen:getWidth()
        local x0 = math.floor((w - (self.bar_width or w)) / 2)
        local f = (ges.pos.x - x0) / (self.bar_width or w)
        if e.dur and e.dur > 0 and f >= -0.05 and f <= 1.05 then
            Music.seek(math.max(0, math.min(1, f)) * e.dur)
        end
        return true
    end
    if dentro(self.volume_frame, ges) then M.elegirVolumen() return true end
    if dentro(self.repeat_frame, ges) then
        local modos = Music.REPEAT_MODES
        local actual = Music.repeatMode()
        for i, m in ipairs(modos) do
            if m == actual then Music.repeatMode(modos[i % #modos + 1]) break end
        end
        return true
    end
    if dentro(self.shuffle_frame, ges) then Music.shuffle(not Music.shuffle()) return true end
    if self.sleep_frame and dentro(self.sleep_frame, ges) then M.elegirTemporizador() return true end
    if dentro(self.header_frame, ges) then
        if Music.station() then M.irA("radio", self) else M.irA("songs", self, { follow = true }) end
        return true
    end
end

function Player:deslizar(paso)
    if paso > 0 then Music.next(true) else Music.prev() end
end

---------------------------------------------------------------- biblioteca: canciones, álbumes y listas

--- La pestaña «Canciones» es la biblioteca, con tres vistas (arriba, tres chips): todas las
-- canciones, los álbumes (las carpetas con MP3) y las listas de reproducción. Tocar un álbum o una
-- lista abre su detalle, con «Reproducir» y «Aleatorio»; tocar una canción la pone a sonar dentro
-- de esa vista (kapd cambia la cola: toda la música, el álbum o la lista). Mantener el dedo sobre
-- una canción (o un álbum) la añade a una lista. Una lista se edita con «Editar»: añadir canciones,
-- subirlas, bajarlas o quitarlas, renombrarla o eliminarla.
local Songs = Screen_:extend{
    name = "kap_canciones",
    tab = "songs",
    page = 1,
}

local SETTING_VISTA = "kap_vista"
local SETTING_PORTADAS = "kap_portadas"
local VISTAS = { { id = "all", texto = "All songs" }, { id = "albums", texto = "Albums" }, { id = "lists", texto = "Playlists" } }

-- la vista se recuerda al cambiar de pestaña; la de arriba, también al volver a abrir KAP
M.vista = {}

--- ¿Se muestran las portadas (en el reproductor y los álbumes en cuadrícula)? Se activa en «Más».
function M.portadas() return G_reader_settings:isTrue(SETTING_PORTADAS) end

function M.cambiarPortadas()
    G_reader_settings:flipNilOrFalse(SETTING_PORTADAS)
    local top = UIManager:getNthTopWidget()
    if top and top.redraw then top:redraw() end
end

--- Una imagen ya decodificada (Blitbuffer), pintada tal cual.
local Picture = Widget:extend{ bb = nil }

function Picture:getSize() return Geom:new{ w = self.bb:getWidth(), h = self.bb:getHeight() } end

function Picture:paintTo(bb, x, y)
    self.dimen = Geom:new{ x = x, y = y, w = self.bb:getWidth(), h = self.bb:getHeight() }
    bb:blitFrom(self.bb, x, y, 0, 0, self.dimen.w, self.dimen.h)
end

M.Picture = Picture

--- El nombre de lo que suena: el álbum o la lista (nil con toda la música).
function M.nombreFuente()
    local kind, arg = Music.source()
    if kind == "list" then return arg:match("([^/]+)%.m3u8?$") end
    if kind == "folder" then
        if arg == Music.folder() then return tr("Songs not in a folder") end
        return arg:match("([^/]+)/*$")
    end
end

local function nombreAlbum(a)
    if a.root then return tr("Songs not in a folder") end
    return a.name
end

local function totalText(list)
    local n = #list
    local t, all = 0, true
    for _k, c in ipairs(list) do
        local d = Music.duration(c)
        if d and d > 0 then t = t + d else all = false end
    end
    local s = n == 1 and tr("1 song") or T(tr("%1 songs"), n)
    if all and t > 0 then
        local h, m = math.floor(t / 3600), math.floor(t / 60) % 60
        s = s .. " · " .. (h > 0 and T("%1 h %2 min", h, m) or T("%1 min", m))
    end
    return s
end

local function folderLabel()
    local f = Music.folder()
    return (f:match("([^/]+)/*$") or f) .. "/"
end

--- Título grande de una pestaña, con una línea debajo; a la derecha, lo que se pase.
local function tabHeader(titulo, sub, derecha, arriba)
    local w = Screen:getWidth()
    local inner = w - 2 * u(24)
    local max = inner - (derecha and derecha:getSize().w + u(12) or 0)
    local info = VerticalGroup:new{ align = "left" }
    if arriba then
        info[#info + 1] = arriba
        info[#info + 1] = VerticalSpan:new{ width = u(2) }
    end
    info[#info + 1] = tx(titulo, 30, { bold = true, max = max })
    info[#info + 1] = VerticalSpan:new{ width = u(4) }
    info[#info + 1] = tx(sub, 13, { color = GRAY_TEXT, max = max })
    return FrameContainer:new{ bordersize = 0, padding = 0,
        padding_left = u(24), padding_right = u(24), padding_top = u(8),
        derecha and ends(info, derecha, inner) or LeftContainer:new{
            dimen = Geom:new{ w = inner, h = info:getSize().h }, info } }
end

--- La píldora negra «▶ Reproducir» (o, sin_icono, solo el texto: «Listo»).
local function playChip(t, sin_icono)
    local label = sin_icono and t or (I.play .. "  " .. t)
    return FrameContainer:new{
        background = BLACK, bordersize = 0, radius = u(22), padding = 0,
        padding_left = u(16), padding_right = u(16),
        CenterContainer:new{ dimen = Geom:new{ w = tx(label, 13, { semi = true }):getSize().w, h = u(44) },
            tx(label, 13, { semi = true, color = WHITE }) },
    }
end

--- Un botón redondo pequeño (↑ ↓ ✕ de la lista en edición).
local function miniRound(t, pressed)
    local side = u(36)
    return FrameContainer:new{ background = pressed and GRAY_SOFT or GRAY_LINE, bordersize = 0,
        radius = side / 2, padding = 0,
        CenterContainer:new{ dimen = Geom:new{ w = side, h = side }, tx(t, 14, { semi = true }) } }
end

local ROW_H = 48

--- La píldora de la derecha de una fila («+ Añadir», «Quitar»…): negra o con borde.
local function accion(t, negra, pressed)
    local bg = negra and BLACK or WHITE
    if pressed then bg = negra and Blitbuffer.COLOR_GRAY_4 or GRAY_SOFT end
    local border = negra and 0 or math.max(1, u(1.5))
    return FrameContainer:new{
        background = bg, bordersize = border, color = GRAY_EDGE, radius = u(18), padding = 0,
        padding_left = u(14) - border, padding_right = u(14) - border,
        CenterContainer:new{ dimen = Geom:new{ w = tx(t, 13, { semi = true }):getSize().w, h = u(36) - 2 * border },
            tx(t, 13, { semi = true, color = negra and WHITE or BLACK }) },
    }
end

function Songs:init()
    local v = M.vista
    if self.follow then
        -- desde el reproductor: lo que suena (el álbum, la lista o todas)
        local kind, arg = Music.source()
        if kind == "folder" then
            v.view = "album"
            v.album = { path = arg, name = arg:match("([^/]+)/*$") or arg, root = arg == Music.folder() }
        elseif kind == "list" then
            v.view, v.lista = "list", arg:match("([^/]+)%.m3u8?$")
        else
            v.view = "all"
        end
    end
    if self.view then v.view = self.view end
    v.view = v.view or G_reader_settings:readSetting(SETTING_VISTA) or "all"
    if (v.view == "album" and not v.album) or (v.view == "list" and not (v.lista and Music.playlistExists(v.lista))) then
        v.view = v.view == "list" and "lists" or "albums"
    end
    Screen_.init(self)
end

--- De dónde salen las canciones de esta vista (para ponerlas a sonar).
function Songs:fuente()
    local v = M.vista
    if v.view == "album" then return "folder", v.album.path end
    if v.view == "list" then return "list", Music.playlistFile(v.lista) end
    return "all", nil
end

function Songs:esDeCanciones()
    local v = M.vista.view
    return v == "all" or v == "album" or v == "list"
end

--- Cambia de vista (y de página); las de arriba se recuerdan para la próxima vez.
function Songs:setView(view, extra)
    local v = M.vista
    v.view = view
    if extra then for k, x in pairs(extra) do v[k] = x end end
    if view == "all" or view == "albums" or view == "lists" then
        G_reader_settings:saveSetting(SETTING_VISTA, view)
    end
    self.page, self.page_set, self.editing = 1, false, false
    self:redraw()
end

--- Lo que va en la lista, en orden.
function Songs:items()
    local v = M.vista
    local items = {}
    self.songs = nil
    if v.view == "albums" then
        for _k, a in ipairs(Music.albums()) do items[#items + 1] = { kind = "album", album = a } end
        if #items == 0 then items[1] = { kind = "empty", text = T(tr("No MP3 files in %1"), Music.folder()) } end
        return items
    end
    if v.view == "lists" then
        items[1] = { kind = "new" }
        for _k, l in ipairs(Music.playlists()) do items[#items + 1] = { kind = "list", lista = l } end
        if #items == 1 then items[2] = { kind = "empty", text = tr("No playlists yet: create one to choose your songs.") } end
        return items
    end
    local songs
    if v.view == "album" then songs = Music.songsOf("folder", v.album.path)
    elseif v.view == "list" then songs = Music.playlistSongs(v.lista)
    else songs = Music.allSongs() end
    self.songs = songs
    if v.view == "list" and self.editing then items[1] = { kind = "actions" } end
    for i, c in ipairs(songs) do items[#items + 1] = { kind = "song", song = c, n = i } end
    if #songs == 0 then
        if v.view == "list" then
            items[#items + 1] = { kind = "empty", text = self.editing and tr("Tap “Add songs” to choose them.")
                or tr("This playlist is empty: tap Edit to add songs.") }
        else
            items[#items + 1] = { kind = "empty", text = T(tr("No MP3 files in %1"), v.view == "album" and v.album.path or Music.folder()) }
            items[#items + 1] = { kind = "empty", text = tr("Copy them over USB or with Songs over Wi-Fi in More.") }
        end
    end
    return items
end

--- ¿Esta canción es la que suena (o está cargada)?
local function esActual(c)
    local cur = Music.current()
    return cur and cur.path == c.path and Music.active()
end

--- Una fila de canción: número (o ♪ si suena), título y duración (o, editando, ↑ ↓ ✕).
function Songs:songRow(it, pressed, width, idx)
    local c = it.song
    local playing = esActual(c)
    local inner = width - 2 * u(12)
    local right
    if self.editing then
        local b = { up = frame(miniRound("↑", pressed == "up")), down = frame(miniRound("↓", pressed == "down")),
            del = frame(miniRound("✕", pressed == "del")) }
        self.edit_btns[idx] = b
        right = HorizontalGroup:new{ align = "center", b.up, HorizontalSpan:new{ width = u(6) }, b.down,
            HorizontalSpan:new{ width = u(6) }, b.del }
    else
        local dur = Music.duration(c)
        right = tx(dur > 0 and Mp3.time(dur) or "", 13, { color = GRAY_TEXT })
    end
    local left = HorizontalGroup:new{ align = "center",
        CenterContainer:new{ dimen = Geom:new{ w = u(24), h = u(24) },
            tx(playing and I.music or tostring(it.n), 13, { semi = playing, color = playing and BLACK or GRAY_TEXT }) },
        HorizontalSpan:new{ width = u(14) },
        tx(c.title, 16, { semi = playing or pressed == true, max = inner - u(38) - right:getSize().w - u(12) }),
    }
    local h = u(ROW_H)
    local bg = (pressed == true and GRAY_SOFT) or (playing and GRAY_LINE) or nil
    local body = FrameContainer:new{
        background = bg, bordersize = 0, radius = u(14), padding = 0,
        padding_left = u(12), padding_right = u(12),
        CenterContainer:new{ dimen = Geom:new{ w = inner, h = h - 1 }, ends(left, right, inner) },
    }
    return VerticalGroup:new{ align = "center", body,
        LineWidget:new{ background = bg and WHITE or GRAY_LINE, dimen = Geom:new{ w = width - 2 * u(12), h = 1 } } }
end

--- Una fila con icono, nombre y, a la derecha, un dato (álbum o lista).
local function filaIcono(sym, nombre, dato, width, pressed, activa)
    local inner = width - 2 * u(12)
    local right = tx(dato, 13, { color = GRAY_TEXT })
    local left = HorizontalGroup:new{ align = "center",
        CenterContainer:new{ dimen = Geom:new{ w = u(24), h = u(24) }, tx(activa and I.music or sym, 14, { color = activa and BLACK or GRAY_TEXT }) },
        HorizontalSpan:new{ width = u(14) },
        tx(nombre, 16, { semi = activa or pressed, max = inner - u(38) - right:getSize().w - u(12) }),
    }
    local bg = (pressed and GRAY_SOFT) or (activa and GRAY_LINE) or nil
    return VerticalGroup:new{ align = "center",
        FrameContainer:new{ background = bg, bordersize = 0, radius = u(14), padding = 0,
            padding_left = u(12), padding_right = u(12),
            CenterContainer:new{ dimen = Geom:new{ w = inner, h = u(ROW_H) - 1 }, ends(left, right, inner) } },
        LineWidget:new{ background = bg and WHITE or GRAY_LINE, dimen = Geom:new{ w = inner, h = 1 } } }
end

local function suena(kind, arg)
    if not Music.active() or Music.station() then return false end
    local k, a = Music.source()
    return k == kind and a == arg
end

function Songs:row(it, pressed, idx)
    local width = Screen:getWidth() - 2 * u(16)
    if it.kind == "song" then return self:songRow(it, pressed, width, idx) end
    if it.kind == "album" then
        local a = it.album
        return filaIcono(I.folder, nombreAlbum(a), a.count == 1 and tr("1 song") or T(tr("%1 songs"), a.count),
            width, pressed, suena("folder", a.path))
    end
    if it.kind == "list" then
        local l = it.lista
        return filaIcono(I.list, l.name, l.count == 1 and tr("1 song") or T(tr("%1 songs"), l.count),
            width, pressed, suena("list", l.file))
    end
    if it.kind == "new" then
        return CenterContainer:new{ dimen = Geom:new{ w = width, h = u(ROW_H) },
            FrameContainer:new{ background = pressed and GRAY_SOFT or GRAY_LINE, bordersize = 0, radius = u(20), padding = 0,
                CenterContainer:new{ dimen = Geom:new{ w = width, h = u(40) },
                    tx("+  " .. tr("New playlist…"), 14, { semi = true }) } } }
    end
    if it.kind == "actions" then
        self.action_frames = {
            add = frame(accion("+ " .. tr("Add songs"), true, pressed == "add")),
            rename = frame(accion(tr("Rename"), false, pressed == "rename")),
            delete = frame(accion(tr("Delete playlist"), false, pressed == "delete")),
        }
        local a = self.action_frames
        return CenterContainer:new{ dimen = Geom:new{ w = width, h = u(ROW_H) },
            HorizontalGroup:new{ align = "center", a.add, HorizontalSpan:new{ width = u(8) }, a.rename,
                HorizontalSpan:new{ width = u(8) }, a.delete } }
    end
    -- empty
    return FrameContainer:new{ bordersize = 0, padding = 0, padding_left = u(12),
        LeftContainer:new{ dimen = Geom:new{ w = width - u(12), h = u(ROW_H) },
            tx(it.text or "", 14, { color = GRAY_TEXT, max = width - u(12) }) } }
end

--- Una celda de la cuadrícula de álbumes: la portada (o un cuadro gris con la carpeta), el nombre
-- y cuántas canciones tiene.
function Songs:albumCell(a, cell_w, side, pressed)
    local songs = Music.songsOf("folder", a.path)
    local bb = require("kap_portada").forAlbum(a, side, songs)
    local cover
    if bb then
        cover = Picture:new{ bb = bb }
    else
        cover = FrameContainer:new{ background = GRAY_LINE, bordersize = 0, radius = u(12), padding = 0,
            CenterContainer:new{ dimen = Geom:new{ w = side, h = side },
                tx(I.folder, math.floor(side / u(1) / 3), { color = Blitbuffer.COLOR_GRAY_9 }) } }
    end
    local activa = suena("folder", a.path)
    local box = FrameContainer:new{ background = pressed and GRAY_SOFT or (activa and GRAY_LINE) or WHITE,
        bordersize = 0, radius = u(12), padding = u(4), cover }
    return CenterContainer:new{ dimen = Geom:new{ w = cell_w, h = side + u(8) + u(40) },
        VerticalGroup:new{ align = "center", box, VerticalSpan:new{ width = u(4) },
            tx((activa and (I.music .. " ") or "") .. nombreAlbum(a), 13, { semi = true, max = cell_w - u(8) }),
            tx(a.count == 1 and tr("1 song") or T(tr("%1 songs"), a.count), 11, { color = GRAY_TEXT, max = cell_w - u(8) }) } }
end

--- El reproductor pequeño de abajo: título y tiempo, ⏯ y ⏭. Tocar el título abre «Sonando».
function Songs:miniTime()
    local e = Music.status()
    local c = Music.current()
    self.mini_sec = math.floor(e.pos or 0)
    local t
    if not c and Music.station() then
        t = Music.playing() and tr("LIVE") or tr("Radio · paused")
    else
        local dur = (e.dur and e.dur > 0) and e.dur or (c and Music.duration(c)) or 0
        t = Mp3.time(e.pos or 0) .. (dur > 0 and (" / " .. Mp3.time(dur)) or "")
    end
    local label = tx(t, 12, { color = GRAY_TEXT })
    return LeftContainer:new{ dimen = Geom:new{ w = self.mini_text_w, h = label:getSize().h }, label }
end

function Songs:miniButton(id, pressed)
    local side = u(44)
    if id == "play" then
        local on = Music.playing()
        return icon("b_mini_" .. (on and "pause" or "play") .. (pressed and "_focus" or ""), side, side, GRAY_LINE,
            function()
                return FrameContainer:new{ background = pressed and Blitbuffer.COLOR_GRAY_5 or BLACK, bordersize = 0,
                    radius = side / 2, padding = 0, CenterContainer:new{ dimen = Geom:new{ w = side, h = side },
                        tx(on and I.pause or I.play, 15, { color = WHITE }) } }
            end)
    end
    return icon("b_mini_next" .. (pressed and "_focus" or ""), side, side, GRAY_LINE, function()
        return FrameContainer:new{ background = pressed and GRAY_SOFT or GRAY_LINE, bordersize = 0,
            radius = side / 2, padding = 0,
            CenterContainer:new{ dimen = Geom:new{ w = side, h = side }, tx(I.next, 17) } }
    end)
end

function Songs:mini()
    local w = Screen:getWidth()
    local c = Music.current()
    local st = not c and Music.station()
    if not (c or st) then return nil end
    local card_w = w - 2 * u(16)
    local inner = card_w - u(16) - u(8)
    local buttons_w = 2 * u(44) + u(8)
    self.mini_text_w = inner - buttons_w - u(12)
    self.mini_time_frame = frame(self:miniTime())
    self.mini_info_frame = frame(VerticalGroup:new{ align = "left",
        tx(st and st.name or c.title, 14, { semi = true, max = self.mini_text_w }),
        VerticalSpan:new{ width = u(2) },
        self.mini_time_frame })
    self.mini_play_frame = frame(self:miniButton("play"))
    self.mini_next_frame = frame(self:miniButton("next"))
    return FrameContainer:new{
        background = GRAY_LINE, bordersize = 0, radius = u(18), padding = 0,
        padding_left = u(16), padding_right = u(8),
        CenterContainer:new{ dimen = Geom:new{ w = inner, h = u(56) },
            ends(self.mini_info_frame, HorizontalGroup:new{ align = "center",
                self.mini_play_frame, HorizontalSpan:new{ width = u(8) }, self.mini_next_frame }, inner) },
    }
end

--- El encabezado de la vista: título, qué hay y, a la derecha, los chips que tocan.
function Songs:header()
    local v = M.vista
    self.play_frame, self.shuffle_btn_frame, self.edit_frame, self.back_frame = nil, nil, nil, nil
    local right = HorizontalGroup:new{ align = "center" }
    local function add(fr)
        if #right > 0 then right[#right + 1] = HorizontalSpan:new{ width = u(8) } end
        right[#right + 1] = fr
        return fr
    end
    local titulo, sub, arriba
    if v.view == "albums" then
        local n = #Music.albums()
        titulo, sub = tr("Music"), folderLabel() .. " · " .. (n == 1 and tr("1 album") or T(tr("%1 albums"), n))
    elseif v.view == "lists" then
        local n = #Music.playlists()
        titulo, sub = tr("Music"), n == 1 and tr("1 playlist") or T(tr("%1 playlists"), n)
    else
        local songs = self.songs or {}
        if v.view == "album" then
            titulo, sub = nombreAlbum(v.album), totalText(songs)
        elseif v.view == "list" then
            titulo, sub = v.lista, totalText(songs)
        else
            titulo, sub = tr("Music"), folderLabel() .. " · " .. totalText(songs)
        end
        if v.view ~= "all" then
            self.back_frame = frame(tx("‹  " .. (v.view == "album" and tr("Albums") or tr("Playlists")), 14, { semi = true }))
            arriba = self.back_frame
        end
        if self.editing then
            self.edit_frame = add(frame(playChip(tr("Done"), true)))
        else
            if #songs > 0 then
                self.play_frame = add(frame(playChip(tr("Play"))))
                self.shuffle_btn_frame = add(frame(chip(tr("Shuffle"), false)))
            end
            if v.view == "list" then self.edit_frame = add(frame(chip(tr("Edit"), false))) end
        end
    end
    return tabHeader(titulo, sub, #right > 0 and right or nil, arriba)
end

--- Los tres chips de las vistas (solo en las de arriba).
function Songs:segments()
    local v = M.vista.view
    local row = HorizontalGroup:new{ align = "center" }
    self.seg_frames = {}
    for n, s in ipairs(VISTAS) do
        if n > 1 then row[#row + 1] = HorizontalSpan:new{ width = u(8) } end
        self.seg_frames[n] = frame(chip(tr(s.texto), v == s.id))
        row[#row + 1] = self.seg_frames[n]
    end
    return FrameContainer:new{ bordersize = 0, padding = 0, padding_left = u(24), padding_top = u(12),
        LeftContainer:new{ dimen = Geom:new{ w = Screen:getWidth() - 2 * u(24), h = u(44) }, row } }
end

function Songs:build()
    local w, h = Screen:getWidth(), Screen:getHeight()
    local v = M.vista
    self.all = self:items()
    local header = self:header()
    local top = VerticalGroup:new{ align = "center", header }
    self.seg_frames = nil
    if v.view == "all" or v.view == "albums" or v.view == "lists" then top[#top + 1] = self:segments() end

    -- abajo: páginas y el reproductor pequeño
    local mini = self:mini()
    self.mini_frame = mini and frame(mini)
    local pager_h = u(44)
    local footer_h = pager_h + u(6) + (mini and (mini:getSize().h + u(10)) or 0) + u(10)
    local free = h - self:topBar(w):getSize().h - top:getSize().h - u(14) - footer_h - self:bottomHeight(nil)
    local width = w - 2 * u(16)

    -- álbumes en cuadrícula (con las portadas): 3 columnas y las filas que quepan
    self.grid = v.view == "albums" and M.portadas() and self.all[1] and self.all[1].kind == "album"
    local cols, cell_w, side, cell_h
    if self.grid then
        cols = 3
        cell_w = math.floor(width / cols)
        local filas = math.max(1, math.floor(free / (cell_w + u(40))))
        cell_h = math.floor(free / filas)
        side = math.max(u(60), math.min(cell_w - u(16), cell_h - u(8) - u(40) - u(8)))
        self.per_page = cols * filas
    else
        self.per_page = math.max(1, math.floor(free / u(ROW_H)))
    end
    self.pages = math.max(1, math.ceil(#self.all / self.per_page))
    if not self.page_set and self:esDeCanciones() then
        local cur = Music.current()
        for i, it in ipairs(self.all) do
            if cur and it.song and it.song.path == cur.path then self.page = math.floor((i - 1) / self.per_page) + 1 break end
        end
    end
    self.page_set = true
    self.page = math.max(1, math.min(self.page, self.pages))

    self.row_frames, self.edit_btns, self.action_frames = {}, {}, nil
    local rows = VerticalGroup:new{ align = "center" }
    local first = (self.page - 1) * self.per_page + 1
    local last = math.min(#self.all, first + self.per_page - 1)
    if self.grid then
        local fila
        for i = first, last do
            if (i - first) % cols == 0 then
                fila = HorizontalGroup:new{ align = "top" }
                rows[#rows + 1] = fila
            end
            self.row_frames[i] = frame(self:albumCell(self.all[i].album, cell_w, side))
            fila[#fila + 1] = self.row_frames[i]
        end
    else
        for i = first, last do
            self.row_frames[i] = frame(self:row(self.all[i], false, i))
            rows[#rows + 1] = self.row_frames[i]
        end
    end
    self.grid_cell = self.grid and { w = cell_w, side = side } or nil
    Music.saveDurations()

    local content = VerticalGroup:new{ align = "center", top, VerticalSpan:new{ width = u(14) }, rows }
    local fw = w - 2 * u(24)
    self.prev_page_frame = frame(tx(self.page > 1 and tr("‹  Previous") or " ", 13, { semi = true }))
    self.next_page_frame = frame(tx(self.page < self.pages and tr("Next  ›") or " ", 13, { semi = true }))
    local pager = OverlapGroup:new{
        dimen = Geom:new{ w = fw, h = pager_h },
        LeftContainer:new{ dimen = Geom:new{ w = fw, h = pager_h }, self.prev_page_frame },
        CenterContainer:new{ dimen = Geom:new{ w = fw, h = pager_h },
            FrameContainer:new{ background = GRAY_LINE, bordersize = 0, radius = u(14), padding = 0,
                padding_left = u(12), padding_right = u(12), padding_top = u(5), padding_bottom = u(5),
                tx(T(tr("Page %1 of %2"), self.page, self.pages), 12, { semi = true }) } },
        RightContainer:new{ dimen = Geom:new{ w = fw, h = pager_h }, self.next_page_frame },
    }
    local footer = VerticalGroup:new{ align = "center",
        pager, VerticalSpan:new{ width = u(6) } }
    if self.mini_frame then
        footer[#footer + 1] = self.mini_frame
        footer[#footer + 1] = VerticalSpan:new{ width = u(10) }
    end
    footer[#footer + 1] = VerticalSpan:new{ width = u(10) }
    self:assemble(content, footer)
end

--- Repinta las filas de esta página (cambió la que suena, o se movió una canción).
function Songs:repaintRows()
    if self.grid then
        local ok = true
        for i, fr in pairs(self.row_frames or {}) do
            local it = self.all[i]
            ok = self:repaintPart(fr, self:albumCell(it.album, self.grid_cell.w, self.grid_cell.side)) and ok
        end
        return ok
    end
    local ok = true
    for i, fr in pairs(self.row_frames or {}) do
        if self.all[i] then ok = self:repaintPart(fr, self:row(self.all[i], false, i)) and ok end
    end
    return ok
end

function Songs:onMusicChange(change)
    if change == "list" then
        if M.vista.view == "all" then Music.allSongs(true) end
        return self:redraw()
    end
    if change == "pos" then
        -- el tiempo del reproductor pequeño, una vez por segundo
        local e = Music.status()
        if self.mini_time_frame and math.floor(e.pos or 0) ~= self.mini_sec then
            self:repaintPart(self.mini_time_frame, self:miniTime(), GRAY_LINE)
        end
        return
    end
    if change ~= "track" and change ~= "state" then return end
    -- otra canción (o la primera): el reproductor pequeño cambia de alto o aparece; se rehace todo
    if change == "track" and not self.mini_frame then return self:redraw() end
    local ok = self:repaintRows()
    if self.mini_frame then ok = self:repaintPart(self.mini_frame, self:mini() or self.mini_frame[1]) and ok end
    if not ok then self:redraw() end
end

function Songs:turnPage(delta)
    local p = math.max(1, math.min(self.pages, self.page + delta))
    if p == self.page then return end
    self.page = p
    self:redraw()
end

function Songs:deslizar(paso) self:turnPage(paso) end

--- Después de elegir: a «Sonando».
function Songs:goToPlayer()
    M.irA("playing", self)
end

--- La fila apretada un momento y luego lo suyo.
function Songs:apretarFila(i, f, pressed)
    local fr = self.row_frames[i]
    local it = self.all[i]
    if self.grid then
        self:repaintPart(fr, self:albumCell(it.album, self.grid_cell.w, self.grid_cell.side, true))
    else
        self:repaintPart(fr, self:row(it, pressed == nil and true or pressed, i))
    end
    UIManager:scheduleIn(0.15, function()
        if self.closed then return end
        f()
    end)
end

function Songs:tocar(ges)
    local v = M.vista
    for n, fr in ipairs(self.seg_frames or {}) do
        if dentro(fr, ges) then
            if v.view ~= VISTAS[n].id then self:setView(VISTAS[n].id) end
            return true
        end
    end
    if self.back_frame and dentro(self.back_frame, ges) then
        self:setView(v.view == "album" and "albums" or "lists")
        return true
    end
    if self.play_frame and dentro(self.play_frame, ges) then
        if Music.playSource(self:fuente()) then self:goToPlayer() end
        return true
    end
    if self.shuffle_btn_frame and dentro(self.shuffle_btn_frame, ges) then
        local kind, arg = self:fuente()
        if Music.playSource(kind, arg, true) then self:goToPlayer() end
        return true
    end
    if self.edit_frame and dentro(self.edit_frame, ges) then
        self.editing = not self.editing
        self:redraw()
        return true
    end
    if dentro(self.prev_page_frame, ges) then self:turnPage(-1) return true end
    if dentro(self.next_page_frame, ges) then self:turnPage(1) return true end
    if self.mini_frame then
        if dentro(self.mini_play_frame, ges) then
            self:repaintPart(self.mini_play_frame, self:miniButton("play", true), GRAY_LINE)
            UIManager:scheduleIn(0.15, function() Music.toggle() end)
            return true
        end
        if dentro(self.mini_next_frame, ges) then
            self:repaintPart(self.mini_next_frame, self:miniButton("next", true), GRAY_LINE)
            UIManager:scheduleIn(0.15, function()
                Music.next(true)
                if not self.closed then self:repaintPart(self.mini_next_frame, self:miniButton("next"), GRAY_LINE) end
            end)
            return true
        end
        if dentro(self.mini_frame, ges) then
            M.irA(Music.current() and "playing" or "radio", self)
            return true
        end
    end
    if self.action_frames then
        local a = self.action_frames
        if dentro(a.add, ges) then M.elegirCanciones(v.lista, self) return true end
        if dentro(a.rename, ges) then M.renombrarLista(v.lista, function(n) v.lista = n self:redraw() end) return true end
        if dentro(a.delete, ges) then
            M.eliminarLista(v.lista, function() self:setView("lists") end)
            return true
        end
    end
    -- editando una lista: ↑ ↓ ✕
    for i, b in pairs(self.edit_btns or {}) do
        local it = self.all[i]
        for _k, id in ipairs({ "up", "down", "del" }) do
            if dentro(b[id], ges) then
                self:repaintPart(b[id], miniRound(id == "up" and "↑" or id == "down" and "↓" or "✕", true))
                UIManager:scheduleIn(0.15, function()
                    if self.closed then return end
                    if id == "del" then
                        Music.removeFromPlaylist(v.lista, it.song.path)
                        self:redraw()
                    else
                        Music.movePlaylistSong(v.lista, it.song.path, id == "up" and -1 or 1)
                        self:redraw()
                    end
                end)
                return true
            end
        end
    end
    for i, fr in pairs(self.row_frames or {}) do
        local it = self.all[i]
        if dentro(fr, ges) and it then
            if it.kind == "song" and not self.editing then
                local kind, arg = self:fuente()
                self:apretarFila(i, function()
                    Music.playIn(kind, arg, it.song.path, 0)
                    self:goToPlayer()
                end)
                return true
            elseif it.kind == "album" then
                self:apretarFila(i, function() self:setView("album", { album = it.album }) end)
                return true
            elseif it.kind == "list" then
                self:apretarFila(i, function() self:setView("list", { lista = it.lista.name }) end)
                return true
            elseif it.kind == "new" then
                self:apretarFila(i, function()
                    self:repaintPart(fr, self:row(it, false, i))
                    M.nuevaLista(function(n) self:setView("list", { lista = n }) self.editing = true self:redraw() end)
                end)
                return true
            end
        end
    end
end

--- Mantener el dedo: una canción o un álbum se añaden a una lista; una lista se renombra o elimina.
function Songs:mantener(ges)
    local v = M.vista
    for i, fr in pairs(self.row_frames or {}) do
        local it = self.all[i]
        if dentro(fr, ges) and it then
            if it.kind == "song" and not self.editing then
                local o = { { text = tr("Add to playlist…"), on_tap = function() M.anadirALista({ it.song.path }) end } }
                if v.view == "list" then
                    o[#o + 1] = { text = tr("Remove from this playlist"), on_tap = function()
                        Music.removeFromPlaylist(v.lista, it.song.path)
                        self:redraw()
                    end }
                end
                choose(it.song.title, o)
            elseif it.kind == "album" then
                choose(nombreAlbum(it.album), {
                    { text = tr("Play"), on_tap = function()
                        if Music.playSource("folder", it.album.path) then self:goToPlayer() end
                    end },
                    { text = tr("Add album to playlist…"), on_tap = function()
                        local rutas = {}
                        for _k, c in ipairs(Music.songsOf("folder", it.album.path)) do rutas[#rutas + 1] = c.path end
                        M.anadirALista(rutas)
                    end },
                })
            elseif it.kind == "list" then
                local nombre = it.lista.name
                choose(nombre, {
                    { text = tr("Rename"), on_tap = function() M.renombrarLista(nombre, function() self:redraw() end) end },
                    { text = tr("Delete playlist"), on_tap = function() M.eliminarLista(nombre, function() self:redraw() end) end },
                })
            end
            return true
        end
    end
end

---------------------------------------------------------------- listas: crear, renombrar, eliminar, añadir

local function avisar(t) UIManager:show(InfoMessage:new{ text = t, timeout = 3 }) end

local function motivo(err, nombre)
    if err == "exists" then return T(tr("There is already a playlist called “%1”."), nombre) end
    if err == "name" then return tr("Type a name for the playlist.") end
    return tr("Could not save the playlist.")
end

--- Pide un nombre (nueva lista o renombrar) y llama a hecho(nombre).
local function pedirNombre(titulo, inicial, boton, hecho)
    local dialog
    dialog = InputDialog:new{
        title = titulo,
        input = inicial or "", input_hint = tr("Name"),
        buttons = { {
            { text = tr("Cancel"), id = "close", callback = function() UIManager:close(dialog) end },
            { text = boton, is_enter_default = true, callback = function()
                local t = dialog:getInputText()
                UIManager:close(dialog)
                hecho(t)
            end },
        } },
    }
    UIManager:show(dialog)
    dialog:onShowKeyboard()
end

function M.nuevaLista(listo)
    pedirNombre(tr("New playlist"), "", tr("Create"), function(t)
        local n, err = Music.createPlaylist(t)
        if not n then return avisar(motivo(err, Music.cleanName(t) or t)) end
        if listo then listo(n) end
    end)
end

function M.renombrarLista(nombre, listo)
    pedirNombre(tr("Rename playlist"), nombre, tr("Rename"), function(t)
        local n, err = Music.renamePlaylist(nombre, t)
        if not n then return avisar(motivo(err, Music.cleanName(t) or t)) end
        if listo then listo(n) end
    end)
end

function M.eliminarLista(nombre, listo)
    local ConfirmBox = require("ui/widget/confirmbox")
    UIManager:show(ConfirmBox:new{
        text = T(tr("Delete the playlist “%1”?\n\nThe songs stay in your music folder."), nombre),
        ok_text = tr("Delete"), cancel_text = tr("Cancel"),
        ok_callback = function()
            if not Music.deletePlaylist(nombre) then return avisar(tr("Could not delete the playlist.")) end
            if listo then listo() end
        end,
    })
end

--- Añade canciones a una lista que se elige (o a una nueva).
function M.anadirALista(rutas)
    local function anadir(nombre)
        local n = Music.addToPlaylist(nombre, rutas)
        if not n then return avisar(tr("Could not save the playlist.")) end
        if n == 0 then return avisar(T(tr("Already in “%1”."), nombre)) end
        avisar(n == 1 and T(tr("Added to “%1”."), nombre) or T(tr("%1 songs added to “%2”."), n, nombre))
    end
    local o = {}
    for _k, l in ipairs(Music.playlists()) do
        o[#o + 1] = { text = I.list .. "  " .. l.name, on_tap = function() anadir(l.name) end }
    end
    o[#o + 1] = { text = "+  " .. tr("New playlist…"), on_tap = function()
        M.nuevaLista(function(n) anadir(n) end)
    end }
    choose(tr("Add to playlist"), o)
end

---------------------------------------------------------------- elegir canciones para una lista

--- Todas las canciones, por páginas, con «+ Añadir» o «✓ Añadida» a la derecha: tocar la cambia
-- en el acto (se guarda la lista). Debajo del título, la carpeta de cada una.
local SongPicker = Screen_:extend{
    name = "kap_elegir",
    title = "Add songs",
    icono_barra = "chevron.left",
    page = 1,
    lista = nil,   -- el nombre de la lista
    parent = nil,  -- la pantalla de la lista (se rehace al cerrar)
}

function SongPicker:enLista()
    local hay = {}
    for _k, r in ipairs(Music.playlistPaths(self.lista)) do hay[r] = true end
    return hay
end

function SongPicker:row(c, pressed)
    local width = Screen:getWidth() - 2 * u(16)
    local inner = width - 2 * u(12)
    local dentro_ = self.hay[c.path]
    local right = dentro_ and accion("✓ " .. tr("Added"), false, pressed) or accion("+ " .. tr("Add"), true, pressed)
    local max = inner - right:getSize().w - u(16)
    local dir = c.path:match("^(.*)/[^/]+$") or ""
    local raiz = Music.folder()
    local donde = dir == raiz and folderLabel() or ((dir:sub(#raiz + 2)) .. "/")
    local left = VerticalGroup:new{ align = "left",
        tx(c.title, 15, { semi = true, max = max }),
        VerticalSpan:new{ width = u(2) },
        tx(donde, 11, { color = GRAY_TEXT, max = max }),
    }
    return VerticalGroup:new{ align = "center",
        FrameContainer:new{ bordersize = 0, padding = 0, padding_left = u(12), padding_right = u(12),
            CenterContainer:new{ dimen = Geom:new{ w = inner, h = u(56) - 1 }, ends(left, right, inner) } },
        LineWidget:new{ background = GRAY_LINE, dimen = Geom:new{ w = inner, h = 1 } } }
end

function SongPicker:build()
    local w, h = Screen:getWidth(), Screen:getHeight()
    self.songs = Music.allSongs()
    self.hay = self:enLista()
    local n = 0
    for _k in pairs(self.hay) do n = n + 1 end
    local head = tabHeader(self.lista, T(tr("%1 in the playlist · tap a song to add or remove it"), n))
    local pager_h = u(44)
    local free = h - self:topBar(w):getSize().h - head:getSize().h - u(14) - pager_h - u(16)
    self.per_page = math.max(1, math.floor(free / u(56)))
    self.pages = math.max(1, math.ceil(#self.songs / self.per_page))
    self.page = math.max(1, math.min(self.page, self.pages))
    self.row_frames = {}
    local rows = VerticalGroup:new{ align = "center" }
    local first = (self.page - 1) * self.per_page + 1
    for i = first, math.min(#self.songs, first + self.per_page - 1) do
        self.row_frames[i] = frame(self:row(self.songs[i]))
        rows[#rows + 1] = self.row_frames[i]
    end
    if #self.songs == 0 then
        rows[#rows + 1] = tx(T(tr("No MP3 files in %1"), Music.folder()), 14, { color = GRAY_TEXT })
    end
    local fw = w - 2 * u(24)
    self.prev_page_frame = frame(tx(self.page > 1 and tr("‹  Previous") or " ", 13, { semi = true }))
    self.next_page_frame = frame(tx(self.page < self.pages and tr("Next  ›") or " ", 13, { semi = true }))
    local footer = VerticalGroup:new{ align = "center",
        OverlapGroup:new{
            dimen = Geom:new{ w = fw, h = pager_h },
            LeftContainer:new{ dimen = Geom:new{ w = fw, h = pager_h }, self.prev_page_frame },
            CenterContainer:new{ dimen = Geom:new{ w = fw, h = pager_h },
                FrameContainer:new{ background = GRAY_LINE, bordersize = 0, radius = u(14), padding = 0,
                    padding_left = u(12), padding_right = u(12), padding_top = u(5), padding_bottom = u(5),
                    tx(T(tr("Page %1 of %2"), self.page, self.pages), 12, { semi = true }) } },
            RightContainer:new{ dimen = Geom:new{ w = fw, h = pager_h }, self.next_page_frame },
        },
        VerticalSpan:new{ width = u(16) } }
    self.head_frame = frame(head)
    self:assemble(VerticalGroup:new{ align = "center", self.head_frame, VerticalSpan:new{ width = u(14) }, rows }, footer)
end

function SongPicker:onMusicChange() end

function SongPicker:turnPage(delta)
    local p = math.max(1, math.min(self.pages, self.page + delta))
    if p == self.page then return end
    self.page = p
    self:redraw()
end

function SongPicker:deslizar(paso) self:turnPage(paso) end

function SongPicker:tocar(ges)
    if dentro(self.prev_page_frame, ges) then self:turnPage(-1) return true end
    if dentro(self.next_page_frame, ges) then self:turnPage(1) return true end
    for i, fr in pairs(self.row_frames or {}) do
        local c = self.songs[i]
        if dentro(fr, ges) and c then
            self:repaintPart(fr, self:row(c, true))
            UIManager:scheduleIn(0.15, function()
                if self.closed then return end
                local ok
                if self.hay[c.path] then ok = Music.removeFromPlaylist(self.lista, c.path)
                else ok = Music.addToPlaylist(self.lista, { c.path }) end
                if not ok then avisar(tr("Could not save the playlist.")) end
                self.hay = self:enLista()
                self:repaintPart(fr, self:row(c))
                -- el número de arriba
                local n = 0
                for _k in pairs(self.hay) do n = n + 1 end
                self:repaintPart(self.head_frame, tabHeader(self.lista, T(tr("%1 in the playlist · tap a song to add or remove it"), n)))
            end)
            return true
        end
    end
end

function SongPicker:onCloseWidget()
    Screen_.onCloseWidget(self)
    if self.parent and not self.parent.closed then self.parent:redraw() end
end

function M.elegirCanciones(lista, parent)
    UIManager:show(SongPicker:new{ lista = lista, parent = parent })
end

---------------------------------------------------------------- radio por internet

--- Radio por internet: el título con el volumen, una tarjeta con la emisora puesta (icono, nombre,
-- estado), sus tres botones (anterior, play / detener, siguiente) y las emisoras por páginas.
-- Tocar una emisora la pone; deslizar cambia de página.
local Radio = Screen_:extend{
    name = "kap_radio",
    tab = "radio",
    page = 1,
}

local RADIO_BUTTONS = { "prev", "play", "next" }

local STATE_TEXT = {
    connecting = "Connecting…", playing = "LIVE", paused = "Stopped",
    error = "No connection", stopped = "Stopped",
}

function Radio:build()
    local w, h = Screen:getWidth(), Screen:getHeight()
    local _st, i = Music.station()
    self.radio_volume_frame = frame(self:volumeChip())
    local title = tabHeader(tr("Radio"), tr("Internet radio · needs Wi-Fi"), self.radio_volume_frame)
    self.header_frame = frame(self:header())
    local row = self:buttonRow()
    self.buttons_frame = FrameContainer:new{ bordersize = 0, padding = 0, width = w, height = row:getSize().h, row }

    -- cuántas emisoras caben
    local all = Music.stations()
    local row_h = u(46)
    local used = self:topBar(w):getSize().h + title:getSize().h + u(16) + self.header_frame:getSize().h
        + u(16) + row:getSize().h + u(18) + u(24) + u(10) + self:bottomHeight(nil)
    self.per_page = math.max(1, math.floor((h - used) / row_h))
    self.pages = math.max(1, math.ceil(#all / self.per_page))
    if not self.page_set and i then self.page = math.floor((i - 1) / self.per_page) + 1 end
    self.page_set = true
    self.page = math.max(1, math.min(self.page, self.pages))
    self.list_frame = frame(self:stationList())

    local content = VerticalGroup:new{
        align = "center",
        title,
        VerticalSpan:new{ width = u(16) },
        self.header_frame,
        VerticalSpan:new{ width = u(16) },
        self.buttons_frame,
        VerticalSpan:new{ width = u(18) },
        self.list_frame,
    }
    self.shown_station = i
    self:assemble(content, nil)
end

function Radio:volumeChip()
    local w = tx(T(tr("Volume %1 %"), 100), 13, { semi = true }):getSize().w
    return chip(T(tr("Volume %1 %"), Music.volume()), false, { w = w })
end

--- La tarjeta de la emisora: icono, nombre, qué es y el estado.
function Radio:header()
    local w = Screen:getWidth()
    local st = Music.station() or Music.stations()[Music.lastStation()]
        or { name = tr("No stations"), info = "" }
    local card_w = w - 2 * u(16)
    local side = u(96)
    local cover = icon("b_radio", side, side, GRAY_LINE, function()
        return FrameContainer:new{ background = WHITE, bordersize = 0, radius = u(20), padding = 0,
            CenterContainer:new{ dimen = Geom:new{ w = side, h = side },
                tx(I.wifi, 44, { color = Blitbuffer.COLOR_GRAY_3 }) } }
    end)
    self.info_w = card_w - 2 * u(18) - side - u(18)
    self.state_frame = frame(self:stateLine())
    return FrameContainer:new{
        background = GRAY_LINE, bordersize = 0, radius = u(24), padding = u(18), width = card_w,
        HorizontalGroup:new{ align = "center",
            cover, HorizontalSpan:new{ width = u(18) },
            VerticalGroup:new{ align = "left",
                tx(st.name, 21, { bold = true, max = self.info_w }),
                VerticalSpan:new{ width = u(6) },
                tx(st.info or "", 13, { color = GRAY_TEXT, max = self.info_w }),
                VerticalSpan:new{ width = u(10) },
                self.state_frame,
            },
        },
    }
end

--- «EN VIVO · 12:30 escuchados», «Conectando…», «Detenido»… (de ancho fijo: se repinta sola).
function Radio:stateLine()
    local e = Music.status()
    local on = Music.station() ~= nil
    local state = on and (e.state or "stopped") or "stopped"
    self.shown_pos = e.pos or 0
    local live = state == "playing"
    local label = FrameContainer:new{
        background = live and BLACK or WHITE, bordersize = 0, radius = u(12), padding = 0,
        padding_left = u(10), padding_right = u(10), padding_top = u(3), padding_bottom = u(3),
        tx(tr(STATE_TEXT[state] or state), 11, { bold = true, color = live and WHITE or BLACK }) }
    local listened = (on and live) and T(tr("%1 listened"), Mp3.time(e.pos or 0)) or ""
    local row = HorizontalGroup:new{ align = "center", label, HorizontalSpan:new{ width = u(10) },
        tx(listened, 12, { color = GRAY_TEXT }) }
    return LeftContainer:new{ dimen = Geom:new{ w = self.info_w or u(300), h = u(26) }, row }
end

--- ⏸ solo si suena la radio (con una canción sonando, ▶ pone la emisora).
function Radio:buttonState()
    return { state = (Music.station() and Music.playing()) and "playing" or "paused" }
end

function Radio:buttonRow()
    local e = self:buttonState()
    local row = HorizontalGroup:new{ align = "center" }
    self.button_frames = {}
    for n, id in ipairs(RADIO_BUTTONS) do
        if n > 1 then row[#row + 1] = HorizontalSpan:new{ width = u(36) } end
        self.button_frames[n] = frame(Player.button(self, id, false, e))
        row[#row + 1] = self.button_frames[n]
    end
    return centered(row, Screen:getWidth())
end

function Radio:repaintButtons(which, pressed)
    local e = self:buttonState()
    for _k, n in ipairs(which) do
        local fr = self.button_frames and self.button_frames[n]
        if not (fr and fr.dimen and fr.dimen.x) then
            return self:repaintPart(self.buttons_frame, self:buttonRow())
        end
        if not self:repaintPart(fr, Player.button(self, RADIO_BUTTONS[n], pressed == n, e)) then return false end
    end
    return true
end

--- Una emisora: en negro la que suena; gris un momento al tocarla.
function Radio:stationRow(n, pressed)
    local st = Music.stations()[n]
    local width = Screen:getWidth() - 2 * u(16)
    local _s, on = Music.station()
    local playing = on == n
    local bg = nil
    if playing then bg = pressed and Blitbuffer.COLOR_GRAY_4 or BLACK
    elseif pressed then bg = GRAY_SOFT end
    local color = playing and WHITE or BLACK
    -- a la derecha solo el formato («HE-AAC 64 kbps»), sin la cadena; el nombre usa el resto
    local fmt = ((st.info or ""):match("([^·]+)$") or ""):gsub("^%s+", ""):gsub("%s+$", "")
    local right = tx(fmt, 12, { color = playing and WHITE or GRAY_TEXT })
    local inner = width - 2 * u(12)
    local body = FrameContainer:new{
        background = bg, bordersize = 0, radius = u(14), padding = 0,
        padding_left = u(12), padding_right = u(12),
        CenterContainer:new{ dimen = Geom:new{ w = inner, h = u(46) - 1 },
            ends(tx(st.name, 15, { semi = playing or pressed, color = color,
                max = inner - right:getSize().w - u(16) }), right, inner) },
    }
    return VerticalGroup:new{ align = "center", body,
        LineWidget:new{ background = bg and WHITE or GRAY_LINE, dimen = Geom:new{ w = inner, h = 1 } } }
end

--- «Editar»: abre la lista para elegir emisoras sugeridas o añadir la propia.
function Radio:editChip(pressed)
    local t = tx(tr("Edit"), 12, { semi = true })
    return FrameContainer:new{
        background = pressed and GRAY_SOFT or GRAY_LINE, bordersize = 0, radius = u(14), padding = 0,
        padding_left = u(12), padding_right = u(12), padding_top = u(5), padding_bottom = u(5), t }
end

function Radio:stationList()
    local all = Music.stations()
    self.station_frames = {}
    local title = tr("STATIONS")
    if self.pages > 1 then title = title .. "  ·  " .. T(tr("page %1 of %2"), self.page, self.pages) end
    local width = Screen:getWidth() - 2 * u(16)
    self.edit_frame = frame(self:editChip())
    local list = VerticalGroup:new{ align = "left",
        FrameContainer:new{ bordersize = 0, padding = 0, padding_left = u(12), padding_bottom = u(6),
            ends(tx(title, 12, { bold = true, color = GRAY_TEXT }), self.edit_frame, width - u(12)) } }
    local first = (self.page - 1) * self.per_page + 1
    for n = first, math.min(#all, first + self.per_page - 1) do
        self.station_frames[n] = frame(self:stationRow(n))
        list[#list + 1] = self.station_frames[n]
    end
    return list
end

function Radio:onMusicChange(change)
    if change == "stations" then
        -- cambió la lista (desde el editor, que está encima): se rehace sin pintar; se verá al volver
        if UIManager:getNthTopWidget() == self then return self:redraw() end
        self.copy_ok = false
        self:build()
        return
    end
    if change == "pos" then
        -- cada 30 s (cada repintado gasta CPU que también usa el sonido)
        local pos = Music.status().pos or 0
        if math.floor(pos / 30) == math.floor((self.shown_pos or 0) / 30) then return end
        self:repaintPart(self.state_frame, self:stateLine(), GRAY_LINE)
        return
    end
    if change == "volume" then
        self:repaintPart(self.radio_volume_frame, self:volumeChip())
        return
    end
    if change == "state" then
        self:repaintPart(self.state_frame, self:stateLine(), GRAY_LINE)
        self:repaintButtons({ 2 })
        return
    end
    if change == "track" then
        -- otra emisora: la tarjeta, ▶ / ‖ y las dos filas que cambian (si están en esta página)
        local _s, i = Music.station()
        local ok = self:repaintPart(self.header_frame, self:header())
        ok = self:repaintButtons({ 2 }) and ok
        -- (sin ipairs: si antes no sonaba ninguna, la primera es nil y ipairs se pararía ahí)
        for _k, n in pairs({ self.shown_station or false, i or false }) do
            if n and self.station_frames and self.station_frames[n] then
                ok = self:repaintPart(self.station_frames[n], self:stationRow(n)) and ok
            end
        end
        self.shown_station = i
        if not ok then self:redraw() end
        return
    end
    self:redraw()
end

function Radio:activateButton(id)
    local total = #Music.stations()
    if total == 0 then return end
    local last = Music.lastStation()
    if id == "play" then
        if Music.station() then Music.toggle() else Music.playStation(last) end
    elseif id == "next" then
        if Music.station() then Music.next(true) else Music.playStation(last % total + 1) end
    elseif id == "prev" then
        if Music.station() then Music.prev() else Music.playStation((last - 2) % total + 1) end
    end
end

function Radio:apretar(n)
    self:repaintButtons({ n }, n)
    UIManager:scheduleIn(0.15, function()
        if self.closed then return end
        self:activateButton(RADIO_BUTTONS[n])
        self:repaintButtons({ n })
    end)
end

function Radio:turnPage(delta)
    local p = math.max(1, math.min(self.pages, self.page + delta))
    if p == self.page then return end
    self.page = p
    self:redraw()
end

function Radio:deslizar(paso) self:turnPage(paso) end

function Radio:tocar(ges)
    for n, fr in ipairs(self.button_frames or {}) do
        if dentro(fr, ges) then self:apretar(n) return true end
    end
    if dentro(self.radio_volume_frame, ges) then M.elegirVolumen() return true end
    if dentro(self.edit_frame, ges) then
        self:repaintPart(self.edit_frame, self:editChip(true))
        UIManager:scheduleIn(0.15, function()
            if self.closed then return end
            self:repaintPart(self.edit_frame, self:editChip())
            UIManager:show(M.StationsEditor:new{})
        end)
        return true
    end
    for n, fr in pairs(self.station_frames or {}) do
        if dentro(fr, ges) then
            self:repaintPart(fr, self:stationRow(n, true))
            UIManager:scheduleIn(0.15, function()
                if self.closed then return end
                local _s, on = Music.station()
                -- la que ya suena: tocarla otra vez no la corta
                if on == n and Music.playing() then
                    self:repaintPart(fr, self:stationRow(n))
                else
                    Music.playStation(n)
                end
            end)
            return true
        end
    end
end

---------------------------------------------------------------- emisoras: elegir y añadir

--- Editar la lista de emisoras: las del usuario (con «Quitar»), una fila para añadir la propia y
-- las sugeridas por grupos (con «Añadir», o «Añadida ✓» si ya está). Por páginas, como Canciones.
local StationsEditor = Screen_:extend{
    name = "kap_emisoras",
    title = "Stations",
    icono_barra = "chevron.left",
    page = 1,
}

local ED_SECTION, ED_ROW, ED_OWN = 34, 56, 60

--- Lo que va en la lista, en orden: rótulos, las del usuario, la fila «añadir la propia», sugeridas.
function StationsEditor:items()
    local items = {}
    local mine = Music.stations()
    items[#items + 1] = { kind = "section", text = T(tr("Your stations · %1"), #mine) }
    for _k, st in ipairs(mine) do items[#items + 1] = { kind = "mine", st = st } end
    if #mine == 0 then items[#items + 1] = { kind = "empty" } end
    items[#items + 1] = { kind = "own" }
    self.catalog = {}
    for _k, g in ipairs(Music.suggested()) do
        items[#items + 1] = { kind = "section", text = tr("Suggested") .. " · " .. tr(g.group) }
        for _j, st in ipairs(g.stations) do
            self.catalog[st.url] = true
            items[#items + 1] = { kind = "sug", st = st }
        end
    end
    return items
end

local function altoItem(it)
    if it.kind == "section" then return u(ED_SECTION) end
    if it.kind == "own" then return u(ED_OWN) end
    return u(ED_ROW)
end

--- Reparte los elementos en páginas que quepan en alto (un rótulo no queda solo al pie).
local function paginar(items, alto)
    local pages, actual, usado = {}, {}, 0
    for i, it in ipairs(items) do
        local h = altoItem(it)
        local siguiente = items[i + 1]
        local need = h + ((it.kind == "section" and siguiente) and altoItem(siguiente) or 0)
        if #actual > 0 and usado + need > alto then
            pages[#pages + 1] = actual
            actual, usado = {}, 0
        end
        actual[#actual + 1] = i
        usado = usado + h
    end
    if #actual > 0 then pages[#pages + 1] = actual end
    return pages
end

function StationsEditor:actionFor(it, pressed)
    if it.kind == "mine" then return accion(tr("Remove"), false, pressed) end
    if Music.stationIndex(it.st.url) then return accion("✓ " .. tr("Added"), false, pressed) end
    return accion("+ " .. tr("Add"), true, pressed)
end

function StationsEditor:row(it, pressed)
    local width = Screen:getWidth() - 2 * u(16)
    local inner = width - 2 * u(12)
    if it.kind == "section" then
        return FrameContainer:new{ bordersize = 0, padding = 0, padding_left = u(12),
            LeftContainer:new{ dimen = Geom:new{ w = width - u(12), h = u(ED_SECTION) },
                tx(it.text, 12, { bold = true, color = GRAY_TEXT, max = width - u(12) }) } }
    end
    if it.kind == "empty" then
        return FrameContainer:new{ bordersize = 0, padding = 0, padding_left = u(12),
            LeftContainer:new{ dimen = Geom:new{ w = width - u(12), h = u(ED_ROW) },
                tx(tr("Your list is empty: add stations from the suggestions below."), 13,
                    { color = GRAY_TEXT, max = width - u(12) }) } }
    end
    if it.kind == "own" then
        return CenterContainer:new{ dimen = Geom:new{ w = width, h = u(ED_OWN) },
            FrameContainer:new{
                background = pressed and GRAY_SOFT or GRAY_LINE, bordersize = 0, radius = u(22), padding = 0,
                CenterContainer:new{ dimen = Geom:new{ w = width, h = u(44) },
                    tx("+  " .. tr("Add your own station…"), 14, { semi = true }) } } }
    end
    local right = self:actionFor(it, pressed)
    local _s, on = Music.station()
    local playing = it.kind == "mine" and on and Music.stations()[on] and Music.stations()[on].url == it.st.url
    local max = inner - right:getSize().w - u(16)
    local left = VerticalGroup:new{ align = "left",
        tx((playing and (I.volume .. "  ") or "") .. it.st.name, 15, { semi = true, max = max }),
        VerticalSpan:new{ width = u(2) },
        tx(it.st.info or "", 11, { color = GRAY_TEXT, max = max }),
    }
    return VerticalGroup:new{ align = "center",
        FrameContainer:new{ bordersize = 0, padding = 0, padding_left = u(12), padding_right = u(12),
            CenterContainer:new{ dimen = Geom:new{ w = inner, h = u(ED_ROW) - 1 }, ends(left, right, inner) } },
        LineWidget:new{ background = GRAY_LINE, dimen = Geom:new{ w = inner, h = 1 } } }
end

function StationsEditor:build()
    local w, h = Screen:getWidth(), Screen:getHeight()
    self.all = self:items()
    local pager_h = u(44)
    local free = h - self:topBar(w):getSize().h - u(8) - pager_h - u(16)
    self.page_list = paginar(self.all, free)
    self.pages = #self.page_list
    self.page = math.max(1, math.min(self.page, self.pages))
    self.row_frames = {}
    local rows = VerticalGroup:new{ align = "center", VerticalSpan:new{ width = u(8) } }
    for _k, i in ipairs(self.page_list[self.page] or {}) do
        self.row_frames[i] = frame(self:row(self.all[i]))
        rows[#rows + 1] = self.row_frames[i]
    end
    local fw = w - 2 * u(24)
    self.prev_page_frame = frame(tx(self.page > 1 and tr("‹  Previous") or " ", 13, { semi = true }))
    self.next_page_frame = frame(tx(self.page < self.pages and tr("Next  ›") or " ", 13, { semi = true }))
    local footer = VerticalGroup:new{ align = "center",
        OverlapGroup:new{
            dimen = Geom:new{ w = fw, h = pager_h },
            LeftContainer:new{ dimen = Geom:new{ w = fw, h = pager_h }, self.prev_page_frame },
            CenterContainer:new{ dimen = Geom:new{ w = fw, h = pager_h },
                FrameContainer:new{ background = GRAY_LINE, bordersize = 0, radius = u(14), padding = 0,
                    padding_left = u(12), padding_right = u(12), padding_top = u(5), padding_bottom = u(5),
                    tx(T(tr("Page %1 of %2"), self.page, self.pages), 12, { semi = true }) } },
            RightContainer:new{ dimen = Geom:new{ w = fw, h = pager_h }, self.next_page_frame },
        },
        VerticalSpan:new{ width = u(16) } }
    self:assemble(rows, footer)
end

function StationsEditor:onMusicChange(change)
    if change == "stations" then self:redraw() end
end

function StationsEditor:turnPage(delta)
    local p = math.max(1, math.min(self.pages, self.page + delta))
    if p == self.page then return end
    self.page = p
    self:redraw()
end

function StationsEditor:deslizar(paso) self:turnPage(paso) end

--- Quitar: las propias (que no están en las sugeridas) piden confirmación, porque se pierde su dirección.
function StationsEditor:quitar(st)
    if self.catalog[st.url] then
        Music.removeStation(st.url)
        return
    end
    local ConfirmBox = require("ui/widget/confirmbox")
    UIManager:show(ConfirmBox:new{
        text = T(tr("Remove “%1”?\n\nTo add it again you will need its address."), st.name),
        ok_text = tr("Remove"), cancel_text = tr("Cancel"),
        ok_callback = function() Music.removeStation(st.url) end,
    })
end

function StationsEditor:tocar(ges)
    if dentro(self.prev_page_frame, ges) then self:turnPage(-1) return true end
    if dentro(self.next_page_frame, ges) then self:turnPage(1) return true end
    for i, fr in pairs(self.row_frames or {}) do
        local it = self.all[i]
        if dentro(fr, ges) and (it.kind == "mine" or it.kind == "sug" or it.kind == "own") then
            -- en una emisora del usuario, tocar el nombre la pone; la píldora de la derecha quita
            local en_accion = it.kind == "own" or ges.pos.x > fr.dimen.x + fr.dimen.w * 0.6
            if it.kind == "mine" and not en_accion then
                local n = Music.stationIndex(it.st.url)
                if n then Music.playStation(n) end
                return true
            end
            self:repaintPart(fr, self:row(it, true))
            UIManager:scheduleIn(0.15, function()
                if self.closed then return end
                self:repaintPart(fr, self:row(it))
                if it.kind == "own" then
                    M.anadirEmisora()
                elseif it.kind == "mine" then
                    self:quitar(it.st)
                elseif Music.stationIndex(it.st.url) then
                    Music.removeStation(it.st.url)
                else
                    Music.addStation(it.st)
                end
            end)
            return true
        end
    end
end

--- Añadir una emisora propia: nombre y dirección (AAC o HE-AAC). Se añade y se pone, para probarla.
function M.anadirEmisora()
    local MultiInputDialog = require("ui/widget/multiinputdialog")
    local dialog
    dialog = MultiInputDialog:new{
        title = tr("Add your own station"),
        description = tr("The stream must be AAC or HE-AAC (not MP3), over http or https."),
        fields = {
            { text = "", hint = tr("Name") },
            { text = "", hint = "http://…" },
        },
        buttons = { {
            { text = tr("Cancel"), id = "close", callback = function() UIManager:close(dialog) end },
            { text = tr("Add"), is_enter_default = true, callback = function()
                local f = dialog:getFields()
                local nombre = (f[1] or ""):gsub("^%s+", ""):gsub("%s+$", "")
                local url = (f[2] or ""):gsub("%s", "")
                if nombre == "" or not url:match("^https?://[^/]+") then
                    UIManager:show(InfoMessage:new{
                        text = tr("Type a name and an address that starts with http:// or https://"), timeout = 4 })
                    return
                end
                UIManager:close(dialog)
                if Music.stationIndex(url) then
                    UIManager:show(InfoMessage:new{ text = tr("That station is already in your list."), timeout = 3 })
                    return
                end
                if not Music.addStation({ name = nombre, info = tr("Your station") .. " · AAC", url = url, codec = "aac" }) then
                    UIManager:show(InfoMessage:new{ text = tr("Could not save the station list."), timeout = 4 })
                    return
                end
                -- ponerla: así se ve enseguida si conecta («EN VIVO») o no («Sin conexión»)
                local n = Music.stationIndex(url)
                if n then Music.playStation(n) end
                UIManager:show(InfoMessage:new{ text = T(tr("“%1” added. Playing it to test it."), nombre), timeout = 3 })
            end },
        } },
    }
    UIManager:show(dialog)
    dialog:onShowKeyboard()
end

M.StationsEditor = StationsEditor

M.Radio = Radio

M.Player = Player
M.Songs = Songs

---------------------------------------------------------------- volumen (control deslizable)

--- Una tarjeta encima de la pantalla: el valor, una barra que se toca o se arrastra, − y + (de 5
-- en 5) y «Listo». El volumen cambia mientras se arrastra; solo se repintan la barra y el número
-- («ui», sin destello). Tocar fuera de la tarjeta también la cierra.
local PASO_VOLUMEN = 5

local VolumeSlider = InputContainer:extend{
    name = "kap_volumen",
    modal = true,
}

function VolumeSlider:init()
    local w, h = Screen:getWidth(), Screen:getHeight()
    self.dimen = Geom:new{ x = 0, y = 0, w = w, h = h }
    local todo = self.dimen
    self.ges_events = {
        Tap = { GestureRange:new{ ges = "tap", range = todo } },
        Touch = { GestureRange:new{ ges = "touch", range = todo } },
        Pan = { GestureRange:new{ ges = "pan", range = todo } },
        PanRelease = { GestureRange:new{ ges = "pan_release", range = todo } },
        Swipe = { GestureRange:new{ ges = "swipe", range = todo } },
    }
    self.value = Music.volume()
    self.card_w = w - 2 * px(36)
    self.knob = px(44)
    self.bar_w = self.card_w - 2 * px(26) - 2 * px(76) - 2 * px(18)
    self.bar_h = px(72)
    self:build()
end

--- La barra: el carril (gris, negro hasta el valor) y el botón redondo encima.
function VolumeSlider:bar()
    local k = self.knob
    local track = ProgressWidget:new{
        width = self.bar_w - k, height = px(16), percentage = self.value / 100,
        radius = px(8), bordersize = 0, margin_h = 0, margin_v = 0,
        bgcolor = PILL, fillcolor = BLACK,
    }
    track.overlap_offset = { math.floor(k / 2), math.floor((self.bar_h - px(16)) / 2) }
    local knob = FrameContainer:new{
        background = BLACK, bordersize = px(4), color = WHITE, radius = k / 2, padding = 0,
        Widget:new{ dimen = Geom:new{ w = k - 2 * px(4), h = k - 2 * px(4) } },
    }
    knob.overlap_offset = { math.floor((self.bar_w - k) * self.value / 100), math.floor((self.bar_h - k) / 2) }
    return OverlapGroup:new{ dimen = Geom:new{ w = self.bar_w, h = self.bar_h }, track, knob }
end

function VolumeSlider:valueText()
    local ancho = text("100 %", 34, { bold = true }):getSize()
    return CenterContainer:new{ dimen = Geom:new{ w = ancho.w + px(8), h = ancho.h },
        text(self.value .. " %", 34, { bold = true }) }
end

local function roundButton(t, size)
    return FrameContainer:new{
        background = WHITE, bordersize = px(2), color = BLACK, radius = size / 2, padding = 0,
        CenterContainer:new{ dimen = Geom:new{ w = size, h = size }, text(t, 30, { bold = true }) },
    }
end

function VolumeSlider:build()
    self.value_frame = frame(self:valueText())
    self.bar_frame = frame(self:bar())
    self.minus_frame = frame(roundButton("−", px(72)))
    self.plus_frame = frame(roundButton("+", px(72)))
    self.done_frame = frame(pill(tr("Done"), { bg = BLACK, color = WHITE, size = 18 }))
    local inner = self.card_w - 2 * px(26)
    self.card = FrameContainer:new{
        background = WHITE, bordersize = px(3), color = BLACK, radius = px(28),
        padding = px(26), padding_top = px(20), padding_bottom = px(22),
        VerticalGroup:new{ align = "center",
            ends(text(I.volume .. "  " .. tr("VOLUME"), 16, { bold = true, color = DIM }), self.value_frame, inner),
            VerticalSpan:new{ width = px(14) },
            HorizontalGroup:new{ align = "center",
                self.minus_frame, HorizontalSpan:new{ width = px(18) },
                self.bar_frame, HorizontalSpan:new{ width = px(18) },
                self.plus_frame },
            VerticalSpan:new{ width = px(18) },
            centered(self.done_frame, inner),
        },
    }
    self[1] = CenterContainer:new{ dimen = self.dimen, self.card }
end

--- Repinta solo un marco (ya pintado) y refresca esa zona.
function VolumeSlider:repaint(fr, new)
    fr[1] = new
    local d = fr.dimen
    if not (d and d.x and Screen.bb) then return UIManager:setDirty(self, "ui") end
    local area = Geom:new{ x = d.x, y = d.y, w = d.w, h = d.h }
    Screen.bb:paintRect(area.x, area.y, area.w, area.h, WHITE)
    fr:paintTo(Screen.bb, area.x, area.y)
    UIManager:setDirty(nil, function() return "ui", area end)
end

function VolumeSlider:setValue(v)
    v = math.max(0, math.min(100, math.floor(v + 0.5)))
    if v == self.value then return end
    self.value = v
    Music.volume(v)
    self:repaint(self.bar_frame, self:bar())
    self:repaint(self.value_frame, self:valueText())
end

--- El valor que corresponde a una x de la pantalla (el centro del botón sigue al dedo).
function VolumeSlider:valueAt(x)
    local d = self.bar_frame.dimen
    if not (d and d.x) then return self.value end
    local f = (x - d.x - self.knob / 2) / (self.bar_w - self.knob)
    return math.max(0, math.min(1, f)) * 100
end

--- ¿El dedo está en la barra? (con margen arriba y abajo, que es fina)
function VolumeSlider:onBar(pos)
    local d = self.bar_frame.dimen
    return d and d.x and pos.x >= d.x - px(20) and pos.x <= d.x + d.w + px(20)
        and pos.y >= d.y - px(24) and pos.y <= d.y + d.h + px(24)
end

function VolumeSlider:onTouch(_, ges)
    if self:onBar(ges.pos) then
        self.dragging = true
        self:setValue(self:valueAt(ges.pos.x))
    end
    return true
end

function VolumeSlider:onPan(_, ges)
    if self.dragging or self:onBar(ges.pos) then
        self.dragging = true
        -- en un arrastre, ges.pos es el punto actual
        self:setValue(self:valueAt(ges.pos.x))
    end
    return true
end

function VolumeSlider:onPanRelease(_, ges)
    if self.dragging and ges and ges.pos then self:setValue(self:valueAt(ges.pos.x)) end
    self.dragging = false
    return true
end

function VolumeSlider:onSwipe(_, ges)
    -- un arrastre rápido llega como deslizamiento: ges.pos es donde empezó
    if self:onBar(ges.pos) and (ges.direction == "east" or ges.direction == "west") then
        local dx = (ges.direction == "east" and 1 or -1) * (ges.distance or 0)
        self:setValue(self:valueAt(ges.pos.x + dx))
    end
    self.dragging = false
    return true
end

function VolumeSlider:onTap(_, ges)
    self.dragging = false
    if dentro(self.minus_frame, ges) then
        self:setValue((math.ceil(self.value / PASO_VOLUMEN) - 1) * PASO_VOLUMEN)
    elseif dentro(self.plus_frame, ges) then
        self:setValue((math.floor(self.value / PASO_VOLUMEN) + 1) * PASO_VOLUMEN)
    elseif self:onBar(ges.pos) then
        self:setValue(self:valueAt(ges.pos.x))
    elseif dentro(self.done_frame, ges) or not dentro(self.card, ges) then
        self:onClose()
    end
    return true
end

function VolumeSlider:onClose()
    local d = self.card.dimen
    UIManager:close(self, "ui", d and d.x and Geom:new{ x = d.x, y = d.y, w = d.w, h = d.h } or nil)
    return true
end

function VolumeSlider:onShow()
    UIManager:setDirty(self, function()
        local d = self.card.dimen
        return "ui", d and d.x and Geom:new{ x = d.x, y = d.y, w = d.w, h = d.h } or self.dimen
    end)
    return true
end

M.VolumeSlider = VolumeSlider

---------------------------------------------------------------- canciones por Wi-Fi

--- Enciende el servidor de kap_wifi y muestra la dirección, el código y lo que va pasando. Mientras
-- está abierta, desde el navegador se suben y se eliminan canciones; la música sigue sonando y la
-- lista de KAP se pone al día sola. ‹ apaga el servidor.
local WifiScreen = Screen_:extend{
    name = "kap_wifi",
    title = "Songs over Wi-Fi",
    icono_barra = "chevron.left",
}

local MAX_ACTIVIDAD = 6

function WifiScreen:init()
    local Wifi = require("kap_wifi")
    self.actividad = {}
    self.servidor = Wifi.nuevo{
        carpeta = function() return Music.folder() end,
        -- la canción del reproductor no se puede eliminar ni reemplazar
        en_uso = function()
            local c = Music.active() and Music.current()
            return c and c.path or nil
        end,
        al_cambio = function(tipo, nombre) self:evento(tipo, nombre) end,
    }
    local ok, err = self.servidor:iniciar()
    self.error = not ok and (err or tr("Could not start the server")) or nil
    self.ip = Wifi.ip()
    -- que el Kindle no se duerma mientras el servidor está encendido
    os.execute("lipc-set-prop com.lab126.powerd preventScreenSaver 1 >/dev/null 2>&1")
    Screen_.init(self)
end

function WifiScreen:evento(tipo, nombre)
    local t
    if tipo == "conectado" then t = tr("A browser connected")
    elseif tipo == "subida" then t = tr("Received: ") .. nombre
    elseif tipo == "eliminada" then t = tr("Deleted: ") .. nombre
    else return end
    table.insert(self.actividad, 1, os.date("%H:%M") .. "  " .. t)
    while #self.actividad > MAX_ACTIVIDAD do table.remove(self.actividad) end
    if tipo ~= "conectado" then Music.refresh() end
    if self.activity_frame then self:repaintPart(self.activity_frame, self:activityCard()) end
end

function WifiScreen:activityCard()
    local w = Screen:getWidth()
    local inner = w - 2 * px(24) - 2 * px(20)
    local g = VerticalGroup:new{ align = "left",
        text(tr("ACTIVITY"), 15, { bold = true, color = DIM }), VerticalSpan:new{ width = px(8) } }
    if #self.actividad == 0 then
        g[#g + 1] = text(tr("Nothing yet"), 17, { color = DIM })
    end
    for _k, l in ipairs(self.actividad) do
        g[#g + 1] = text(l, 17, { max = inner })
        g[#g + 1] = VerticalSpan:new{ width = px(6) }
    end
    -- alto fijo (el de 6 líneas): la tarjeta se repinta sin mover nada
    local alto = text("A", 15):getSize().h + px(8) + MAX_ACTIVIDAD * (text("Ag", 17):getSize().h + px(6))
    -- tamaño fijo del contenido: FrameContainer mide por su contenido (no por width) al centrar, y la
    -- tarjeta quedaba corrida (centrada como si fuera angosta) y cortada al llegar líneas largas
    return FrameContainer:new{
        background = CARD, bordersize = 0, radius = px(24), padding = px(20),
        OverlapGroup:new{ dimen = Geom:new{ w = inner, h = alto }, g },
    }
end

function WifiScreen:build()
    local w = Screen:getWidth()
    local width = w - 2 * px(48)
    local content = VerticalGroup:new{ align = "center" }
    local function add(x) content[#content + 1] = x end
    local function gap(n) add(VerticalSpan:new{ width = px(n) }) end
    local function box(t, size, o)
        o = o or {}
        return TextBoxWidget:new{ text = t, face = Font:getFace("cfont", math.floor(size * DENS + 0.5)),
            width = width, alignment = "center", bold = o.bold, fgcolor = o.color or BLACK }
    end
    gap(40)
    if self.error or not self.ip then
        add(text(I.wifi, 80, { color = DIM }))
        gap(20)
        add(box(self.error and (tr("Could not start the server") .. ": " .. self.error)
            or tr("No Wi-Fi connection. Connect to a network in the Kindle settings and open this screen again."), 20))
    else
        add(box(tr("In the browser of a phone or computer on the same Wi-Fi network, open:"), 19))
        gap(16)
        add(pill(T("http://%1:%2", self.ip, self.servidor.puerto), { bg = BLACK, color = WHITE, size = 28 }))
        gap(30)
        add(text(tr("ACCESS CODE"), 15, { bold = true, color = DIM }))
        gap(6)
        add(text(self.servidor.pin:gsub("(%d)", "%1 "):sub(1, -2), 56, { bold = true }))
        gap(24)
        add(box(tr("There you can upload MP3 songs and delete the ones you don't need (possible duplicates are marked)."), 17,
            { color = DIM }))
        gap(30)
        self.activity_frame = frame(self:activityCard())
        add(self.activity_frame)
    end
    local footer = FrameContainer:new{ bordersize = 0, padding = px(12),
        centered(text(tr("The music keeps playing · ‹ turns the server off"), 14, { color = DIM }), w - px(24)) }
    self:assemble(content, footer)
end

function WifiScreen:onMusicChange() end

function WifiScreen:onMenu()
    UIManager:close(self)
    return true
end

function WifiScreen:onCloseWidget()
    if self.servidor then self.servidor:detener() end
    -- el Kindle puede volver a dormirse. Siempre: con preventScreenSaver puesto, powerd no hace
    -- caso del botón de encendido, y la música no lo necesita (kapd aplaza la suspensión)
    M.soltarReposo()
    Screen_.onCloseWidget(self)
end

--- Abre la pantalla; si el Wi-Fi está apagado, KOReader ofrece encenderlo primero.
function M.abrirWifi()
    local ok, NetworkMgr = pcall(require, "ui/network/manager")
    if ok and NetworkMgr and NetworkMgr.runWhenOnline then
        NetworkMgr:runWhenOnline(function() UIManager:show(WifiScreen:new{}) end)
    else
        UIManager:show(WifiScreen:new{})
    end
end

M.WifiScreen = WifiScreen

---------------------------------------------------------------- acerca de

--- El logo, el nombre, qué es, el parlante conectado y los créditos (con la nota de FAAD2 que pide
-- su licencia). ‹ vuelve.
local About = Screen_:extend{
    name = "kap_acerca",
    title = "About KAP",
    icono_barra = "chevron.left",
}

function About:build()
    local w = Screen:getWidth()
    local width = w - 2 * px(48)
    local content = VerticalGroup:new{ align = "center" }
    local function add(x) content[#content + 1] = x end
    local function gap(n) add(VerticalSpan:new{ width = px(n) }) end
    local function box(t, size, o)
        o = o or {}
        return TextBoxWidget:new{ text = t, face = Font:getFace("cfont", math.floor(size * DENS + 0.5)),
            width = width, alignment = o.align or "center", bold = o.bold, fgcolor = o.color or BLACK,
            bgcolor = o.bg or WHITE }
    end

    gap(40)
    local side = px(190)
    add(icon("app", side, side, WHITE, function()
        return FrameContainer:new{ background = BLACK, bordersize = 0, radius = px(40), padding = 0,
            CenterContainer:new{ dimen = Geom:new{ w = side, h = side }, text(I.music, 90, { color = WHITE }) } }
    end))
    gap(22)
    add(text("KAP", 40, { bold = true }))
    gap(8)
    add(box(tr("Music and internet radio on the Kindle, through Bluetooth speakers or headphones."), 19))
    gap(26)
    local nombre = M.dispositivoBluetooth and M.dispositivoBluetooth()
    add(box(I.bluetooth .. "  " .. (nombre or tr("No Bluetooth connected")), 17, { color = DIM }))
    gap(6)
    add(box(T("%1  %2 · %3", I.folder, Music.folder(), totalText(Music.allSongs())), 17, { color = DIM }))
    gap(40)
    add(FrameContainer:new{
        background = CARD, bordersize = 0, radius = px(24), padding = px(20), width = w - 2 * px(24),
        VerticalGroup:new{ align = "left",
            text(tr("CREDITS"), 15, { bold = true, color = DIM }),
            VerticalSpan:new{ width = px(10) },
            box(tr("Runs on KOReader (AGPL-3.0)."), 16, { align = "left", bg = CARD }),
            VerticalSpan:new{ width = px(8) },
            box(tr("MP3: minimp3, by lieff (CC0)."), 16, { align = "left", bg = CARD }),
            VerticalSpan:new{ width = px(8) },
            box(tr("AAC radio: FAAD2 2.11.4 (GPL v2 or later). Code from FAAD2 is copyright (c) Nero AG, www.nero.com"), 16, { align = "left", bg = CARD }),
        },
    })
    local footer = FrameContainer:new{ bordersize = 0, padding = px(12),
        centered(text(tr("‹ back"), 14, { color = DIM }), w - px(24)) }
    self:assemble(content, footer)
end

function About:onMusicChange() end

function About:onMenu()
    UIManager:close(self)
    return true
end

M.About = About

---------------------------------------------------------------- opciones

function M.elegirVolumen()
    UIManager:show(VolumeSlider:new{})
end

--- El nombre de un ajuste de idioma, para mostrarlo.
function M.nombreIdioma(v)
    if v == "en" then return "English" end
    if v == "es" then return "Español" end
    return T(tr("Automatic (%1)"), Idioma.kindle() == "es" and "Español" or "English")
end

--- Elegir el idioma: automático (el del Kindle), inglés o español. Cambia en el acto: la pantalla
-- se rehace; el menú desplegable lo toma la próxima vez que se abra.
function M.elegirIdioma()
    local actual = Idioma.setting()
    local o = {}
    for _k, v in ipairs(Idioma.SETTINGS) do
        o[#o + 1] = { text = M.nombreIdioma(v), current = actual == v, on_tap = function()
            Idioma.set(v)
            local top = UIManager:getNthTopWidget()
            if top and top.redraw then top:redraw() end
        end }
    end
    choose(tr("Language"), o)
end

function M.elegirTemporizador()
    local left = Music.sleepLeft()
    local o = {}
    for _k, m in ipairs({ 15, 30, 45, 60, 90 }) do
        o[#o + 1] = { text = T(tr("%1 minutes"), m), on_tap = function() Music.sleepIn(m) end }
    end
    o[#o + 1] = { text = tr("No timer"), current = not left, on_tap = function() Music.sleepIn(nil) end }
    choose(tr("Stop the music in…"), o)
end

function M.elegirCarpeta()
    local PathChooser = require("ui/widget/pathchooser")
    local actual = Music.folder()
    -- PathChooser toma su «ui» del gestor de archivos o del lector de KOReader, que en KAP no existen
    -- (y sin ui.folder_shortcuts se cae al abrir): mientras se crea, uno mínimo sin atajos de carpeta
    local FileManager = require("apps/filemanager/filemanager")
    local antes = FileManager.instance
    if not antes and not require("apps/reader/readerui").instance then
        FileManager.instance = {
            folder_shortcuts = {
                getShortcutFullName = function() return nil end,
                hasFolderShortcut = function() return false end,
            },
            handleEvent = function() end,
        }
    end
    local ok_chooser, chooser = pcall(PathChooser.new, PathChooser, {
        title = tr("Music folder"),
        select_directory = true,
        select_file = false,
        show_files = true,
        file_filter = function(f) return f:lower():match("%.mp3$") ~= nil end,
        path = actual,
        onConfirm = function(ruta)
            Music.folder(ruta)
            local top = UIManager:getNthTopWidget()
            if top and top.redraw then top:redraw() end
        end,
    })
    FileManager.instance = antes
    if not ok_chooser then
        require("logger").warn("[KAP] carpeta:", chooser)
        UIManager:show(InfoMessage:new{ text = tr("Could not open the folder chooser."), timeout = 4 })
        return
    end
    UIManager:show(chooser)
end

function M.irAMinuto()
    local dialog
    dialog = InputDialog:new{
        title = tr("Go to minute"),
        description = tr("Type minutes:seconds (for example 1:30) or just the minutes."),
        input = "", input_hint = "1:30",
        input_type = "string",
        buttons = { {
            { text = tr("Cancel"), id = "close", callback = function() UIManager:close(dialog) end },
            { text = tr("Go"), is_enter_default = true, callback = function()
                local t = dialog:getInputText()
                UIManager:close(dialog)
                local m, s = t:match("^%s*(%d+)%s*[:%.]%s*(%d+)%s*$")
                local sec = m and (tonumber(m) * 60 + tonumber(s))
                    or (t:match("^%s*(%d+)%s*$") and tonumber(t) * 60)
                if sec then Music.seek(sec) end
            end },
        } },
    }
    UIManager:show(dialog)
    dialog:onShowKeyboard()
end

--- Conectividad (provisional): el Wi-Fi (encender o apagar, elegir otra red con la lista de
-- KOReader, ver la conexión, reconectar al despertar) y el Bluetooth (el aparato conectado). Usa el
-- NetworkMgr de KOReader, que en el Kindle maneja wifid / wpa_supplicant; el Bluetooth, btfd (lipc).
function M.conectividad()
    local ok, NetworkMgr = pcall(require, "ui/network/manager")
    if not ok or not NetworkMgr then
        UIManager:show(InfoMessage:new{ text = tr("Network options are not available."), timeout = 3 })
        return
    end
    local function alCambiar()
        local top = UIManager:getNthTopWidget()
        if top and top.updateStatus then top.status_text = nil top:updateStatus() end
    end
    pcall(NetworkMgr.queryNetworkState, NetworkMgr)
    local encendido = NetworkMgr:isWifiOn()
    local conectado = encendido and NetworkMgr:isConnected()
    local red = conectado and NetworkMgr.getCurrentNetwork and NetworkMgr:getCurrentNetwork()
    local o = {}
    o[#o + 1] = { section = "WI-FI · " .. (conectado and (red and red.ssid and T(tr("connected to %1"), red.ssid) or tr("connected"))
        or (encendido and tr("on, not connected") or tr("turned off"))) }
    o[#o + 1] = { text = encendido and tr("Turn Wi-Fi off") or tr("Turn Wi-Fi on"), on_tap = function()
        if encendido then
            NetworkMgr:toggleWifiOff(alCambiar, true)
        else
            NetworkMgr:toggleWifiOn(alCambiar, false, true)
        end
    end }
    o[#o + 1] = { text = tr("Choose a Wi-Fi network…"), on_tap = function()
        local function lista() NetworkMgr:reconnectOrShowNetworkMenu(alCambiar, true) end
        if NetworkMgr:isWifiOn() then lista()
        else NetworkMgr:turnOnWifi(lista, true) end
    end }
    o[#o + 1] = { text = tr("Connection info"), on_tap = function()
        local Wifi = require("kap_wifi")
        local lineas = {
            "Wi-Fi: " .. (encendido and tr("turned on") or tr("turned off")),
            tr("Network: ") .. ((red and red.ssid) or (conectado and tr("connected")) or tr("not connected")),
            tr("IP address: ") .. ((conectado and Wifi.ip()) or "—"),
        }
        if conectado and Device.retrieveNetworkInfo then
            local ok2, info = pcall(Device.retrieveNetworkInfo, Device)
            if ok2 and info and info ~= "" then lineas[#lineas + 1] = "\n" .. info end
        end
        UIManager:show(InfoMessage:new{ text = table.concat(lineas, "\n"),
            face = Font:getFace("x_smallinfofont") })
    end }
    o[#o + 1] = { text = tr("Reconnect Wi-Fi on wake"),
        current = G_reader_settings:isTrue("auto_restore_wifi"),
        on_tap = function() G_reader_settings:flipNilOrFalse("auto_restore_wifi") end }
    local bt = M.dispositivoBluetooth and M.dispositivoBluetooth()
    o[#o + 1] = { section = "BLUETOOTH · " .. (bt and T(tr("connected to %1"), bt) or tr("no device connected")) }
    -- los aparatos emparejados: tocar uno lo conecta (o lo desconecta, si es el conectado)
    local aparatos = M.bluetoothEmparejados and M.bluetoothEmparejados() or {}
    for _k, a in ipairs(aparatos) do
        o[#o + 1] = { text = I.bluetooth .. "  " .. a.nombre .. (a.conectado and ("  ·  " .. tr("connected")) or ""),
            on_tap = function()
                if a.conectado then M.desconectarBluetooth(a) else M.conectarBluetooth(a) end
            end }
    end
    if #aparatos == 0 then
        o[#o + 1] = { text = tr("No paired devices"), on_tap = function() end }
    end
    o[#o + 1] = { text = tr("Pair a new device"), on_tap = function()
        UIManager:show(InfoMessage:new{ text = tr("To pair new speakers or headphones: leave KAP, find Bluetooth in the Kindle "
            .. "settings and pair the device. Then it shows up here, in Connectivity, to connect or "
            .. "disconnect it.") })
    end }
    choose(tr("Connectivity"), o)
end

--- Conecta un aparato emparejado y espera (hasta 20 s) a que btfd lo dé por conectado.
function M.conectarBluetooth(a)
    if not (M.bluetoothOrden and M.bluetoothOrden("Connect", a.direccion)) then
        UIManager:show(InfoMessage:new{ text = T(tr("Could not request the connection to “%1”."), a.nombre), timeout = 4 })
        return
    end
    local aviso = InfoMessage:new{ text = T(tr("Connecting to “%1”…"), a.nombre) }
    UIManager:show(aviso)
    local intentos = 0
    local function mirar()
        intentos = intentos + 1
        local ahora = M.dispositivoBluetooth and M.dispositivoBluetooth()
        if ahora == a.nombre or intentos >= 20 then
            UIManager:close(aviso)
            UIManager:show(InfoMessage:new{ timeout = 3, text = ahora == a.nombre
                and T(tr("Connected to “%1”."), a.nombre)
                or T(tr("“%1” did not connect. Check that it is on and nearby."), a.nombre) })
            local top = UIManager:getNthTopWidget()
            if top and top.redraw and top.textoPie then top:redraw() end -- el pie del reproductor
            return
        end
        UIManager:scheduleIn(1, mirar)
    end
    UIManager:scheduleIn(1, mirar)
end

--- Desconecta el aparato (antes pausa la música, que si no seguiría sin salir por ningún lado).
function M.desconectarBluetooth(a)
    local ConfirmBox = require("ui/widget/confirmbox")
    UIManager:show(ConfirmBox:new{
        text = T(tr("Disconnect “%1”?"), a.nombre) .. (Music.playing() and ("\n\n" .. tr("The music will pause.")) or ""),
        ok_text = tr("Disconnect"), cancel_text = tr("Cancel"),
        ok_callback = function()
            if Music.playing() then Music.toggle() end
            if not (M.bluetoothOrden and M.bluetoothOrden("Disconnect", a.direccion)) then
                UIManager:show(InfoMessage:new{ text = T(tr("Could not disconnect “%1”."), a.nombre), timeout = 4 })
            end
        end,
    })
end

---------------------------------------------------------------- «Más»: ventana flotante

--- Una tarjeta flotante sobre la barra de pestañas con las opciones en píldoras, de dos en dos y
-- por secciones (Reproducción, Biblioteca, Kindle); «Salir de KAP» va en negro. Cada píldora se ve
-- apretada un momento, cierra la ventana y hace lo suyo; tocar fuera o ✕ la cierra. Abrir y cerrar
-- repinta solo la zona de la tarjeta.
local MoreSheet = InputContainer:extend{
    name = "kap_mas",
    modal = true,
    sections = nil, -- { { titulo, { { icono, texto, acción, oscura }, … } }, … }
}

local PILL_H = 46

function MoreSheet:init()
    local w, h = Screen:getWidth(), Screen:getHeight()
    self.dimen = Geom:new{ x = 0, y = 0, w = w, h = h }
    self.ges_events = {
        Tap = { GestureRange:new{ ges = "tap", range = self.dimen } },
        Swipe = { GestureRange:new{ ges = "swipe", range = self.dimen } },
    }
    self.card_w = w - 2 * u(16)
    self.inner = self.card_w - 2 * u(20)
    self.col = math.floor((self.inner - u(8)) / 2)
    self:build()
end

function MoreSheet:pill(o, width, pressed)
    local dark = o[4]
    local color = dark and WHITE or BLACK
    local bg = dark and (pressed and Blitbuffer.COLOR_GRAY_5 or BLACK) or (pressed and GRAY_SOFT or GRAY_LINE)
    local label = HorizontalGroup:new{ align = "center",
        tx(o[1], 15, { color = color }), HorizontalSpan:new{ width = u(10) },
        tx(o[2], 14, { semi = true, color = color, max = width - u(18) - u(40) }) }
    return FrameContainer:new{
        background = bg, bordersize = 0, radius = u(PILL_H / 2), padding = 0, padding_left = u(18),
        LeftContainer:new{ dimen = Geom:new{ w = width - u(18), h = u(PILL_H) }, label },
    }
end

function MoreSheet:build()
    local w, h = Screen:getWidth(), Screen:getHeight()
    self.frames, self.items = {}, {}
    self.close_frame = frame(CenterContainer:new{ dimen = Geom:new{ w = u(44), h = u(44) }, tx("✕", 18, { semi = true }) })
    local body = VerticalGroup:new{ align = "left",
        ends(tx(tr("More"), 22, { bold = true }), self.close_frame, self.inner) }
    for _k, sec in ipairs(self.sections) do
        body[#body + 1] = LeftContainer:new{ dimen = Geom:new{ w = self.inner, h = u(26) },
            tx(sec[1]:upper(), 11, { bold = true, color = GRAY_TEXT }) }
        local opts = sec[2]
        for i = 1, #opts, 2 do
            local row = HorizontalGroup:new{ align = "center" }
            for j = i, math.min(i + 1, #opts) do
                local n = #self.items + 1
                self.items[n] = opts[j]
                self.frames[n] = frame(self:pill(opts[j], self.col))
                if j > i then row[#row + 1] = HorizontalSpan:new{ width = u(8) } end
                row[#row + 1] = self.frames[n]
            end
            body[#body + 1] = row
            body[#body + 1] = VerticalSpan:new{ width = u(8) }
        end
    end
    self.card = FrameContainer:new{
        background = WHITE, bordersize = math.max(2, u(1.5)), color = BLACK, radius = u(28),
        padding = u(20), padding_top = u(10), padding_bottom = u(12), width = self.card_w,
        body,
    }
    -- abajo, sobre la barra de pestañas
    local bottom = u(72) + math.max(1, u(1)) + u(12)
    local ch = self.card:getSize().h
    self[1] = OverlapGroup:new{ dimen = Geom:new{ w = w, h = h },
        CenterContainer:new{ dimen = Geom:new{ w = w, h = math.max(ch, 2 * (h - bottom) - ch) }, self.card } }
end

function MoreSheet:area()
    local d = self.card.dimen
    return d and d.x and Geom:new{ x = d.x, y = d.y, w = d.w, h = d.h } or self.dimen
end

function MoreSheet:apretar(n)
    local fr, o = self.frames[n], self.items[n]
    fr[1] = self:pill(o, self.col, true)
    local d = fr.dimen
    if d and d.x and Screen.bb then
        fr:paintTo(Screen.bb, d.x, d.y)
        UIManager:setDirty(nil, function() return "ui", Geom:new{ x = d.x, y = d.y, w = d.w, h = d.h } end)
    end
    UIManager:scheduleIn(0.15, function()
        self:onClose()
        o[3]()
    end)
end

function MoreSheet:onTap(_, ges)
    for n, fr in ipairs(self.frames) do
        if dentro(fr, ges) then self:apretar(n) return true end
    end
    if dentro(self.close_frame, ges) or not dentro(self.card, ges) then self:onClose() end
    return true
end

function MoreSheet:onSwipe(_, ges)
    if ges.direction == "south" then self:onClose() end
    return true
end

function MoreSheet:onClose()
    if self.closed then return true end
    self.closed = true
    UIManager:close(self, "ui", self:area())
    return true
end

function MoreSheet:onShow()
    UIManager:setDirty(self, function() return "ui", self:area() end)
    return true
end

function M.menu(desde)
    local left = Music.sleepLeft()
    local reproduccion = {
        { I.clock, T(tr("Sleep timer · %1"), left and T("%1 min", left) or tr("off")), M.elegirTemporizador },
        { I.volume, T(tr("Volume · %1 %"), Music.volume()), M.elegirVolumen },
        { I["repeat"], T(tr("Repeat · %1"), tr(REPEAT_TEXT[Music.repeatMode()])), function()
            local o = {}
            for _k, m in ipairs(Music.REPEAT_MODES) do
                o[#o + 1] = { text = T(tr("Repeat: %1"), tr(REPEAT_TEXT[m])), current = Music.repeatMode() == m,
                    on_tap = function() Music.repeatMode(m) end }
            end
            choose(tr("Repeat"), o)
        end },
        { I.shuffle, T(tr("Shuffle · %1"), Music.shuffle() and tr("on") or tr("off")), function()
            Music.shuffle(not Music.shuffle())
        end },
        { I.go, tr("Go to minute…"), M.irAMinuto },
        { I.stop, tr("Stop the music"), function() Music.stop() end },
    }
    local biblioteca = {
        { I.list, tr("Playlists"), function()
            local top = UIManager:getNthTopWidget()
            M.irA("songs", top and top.tab and top or desde, { view = "lists" })
        end },
        { I.music, T(tr("Album covers · %1"), M.portadas() and tr("on") or tr("off")), M.cambiarPortadas },
        { I.folder, tr("Music folder…"), M.elegirCarpeta },
        { I.upload, tr("Songs over Wi-Fi"), M.abrirWifi },
    }
    local kindle = {
        { I.network, tr("Connectivity"), M.conectividad },
        { I.language, T(tr("Language · %1"), Idioma.setting() == "auto" and tr("Auto") or M.nombreIdioma(Idioma.setting())), M.elegirIdioma },
        { I.info, tr("About KAP"), function() UIManager:show(M.About:new{}) end },
        { I.exit, tr("Exit KAP"), function() M.salir() end, true },
    }
    UIManager:show(MoreSheet:new{ sections = {
        { tr("Playback"), reproduccion }, { tr("Library"), biblioteca }, { tr("Kindle"), kindle } } })
end

--- Quita el «no dormir» (preventScreenSaver) que deja la pantalla de Wi-Fi: con él puesto, el
-- botón de encendido no apaga la pantalla. Se llama al cerrar esa pantalla, al abrir y al salir.
function M.soltarReposo()
    os.execute("lipc-set-prop com.lab126.powerd preventScreenSaver 0 >/dev/null 2>&1")
end

--- Abre KAP: el reproductor si hay una canción cargada (o la última que sonó); si no, la lista.
function M.open()
    M.soltarReposo()
    Music.songs(true)
    Music.loadLast()
    if Music.current() then
        UIManager:show(Player:new{})
    else
        UIManager:show(Songs:new{})
    end
end

--- Sale de KAP: detiene la música, guarda y cierra todas sus pantallas (UIManager termina).
function M.salir()
    M.soltarReposo()
    Music.shutdown()
    G_reader_settings:flush()
    for _k = 1, 10 do
        local top = UIManager:getNthTopWidget()
        if not top then break end
        UIManager:close(top)
    end
end

return M
