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
    info = "\u{F05A}", upload = "\u{F093}", network = "\u{F0E8}",
}

-- Densidad: las medidas vienen del diseño del K3 (600 px, 167 ppp) y KOReader las agranda ~1,8×
-- en las pantallas de 300 ppp (PW3, PW4…), donde todo quedaba grueso y cabía poco. Ahí se dibuja
-- más fino (80 %): los botones siguen grandes para el dedo y caben más filas.
local DENS = (Screen:getDPI() or 167) >= 250 and 0.8 or 1

local function px(n) return Screen:scaleBySize(n * DENS) end

local function text(t, size, o)
    o = o or {}
    return TextWidget:new{ text = t, face = Font:getFace("cfont", math.floor(size * DENS + 0.5)), bold = o.bold,
        fgcolor = o.color or BLACK, max_width = o.max }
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
    rows[#rows + 1] = { { text = "Cancelar", callback = function() UIManager:close(dialog) end } }
    dialog = ButtonDialog:new{ title = title, title_align = "center", buttons = rows }
    UIManager:show(dialog)
end

local REPEAT_TEXT = { all = "todas", one = "una", off = "no" }

local M = {}

---------------------------------------------------------------- base de las dos pantallas

local Screen_ = InputContainer:extend{
    covers_fullscreen = true,
    title = "Música",
    icono_barra = "appbar.menu", -- ☰ en el reproductor; flecha atrás en la lista
}

function Screen_:init()
    self.dimen = Geom:new{ x = 0, y = 0, w = Screen:getWidth(), h = Screen:getHeight() }
    self.ges_events = {
        Tap = { GestureRange:new{ ges = "tap", range = self.dimen } },
        Swipe = { GestureRange:new{ ges = "swipe", range = self.dimen } },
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
    local face = Font:getFace("smallinfofont")
    local gap = HorizontalSpan:new{ width = 2 * Size.padding.default }
    local group = HorizontalGroup:new{ align = "center" }
    local badge = Music.badge()
    if badge then
        group[#group + 1] = FrameContainer:new{
            background = BLACK, bordersize = 0, radius = px(10),
            padding = 0, padding_left = Size.padding.default, padding_right = Size.padding.default,
            TextWidget:new{ text = badge, face = face, bold = true, fgcolor = WHITE },
        }
        group[#group + 1] = gap
    end
    group[#group + 1] = TextWidget:new{ text = e.time, face = face, bold = true }
    group[#group + 1] = gap
    group[#group + 1] = TextWidget:new{ text = I.wifi, face = face, bold = true,
        fgcolor = e.wifi and BLACK or Blitbuffer.COLOR_GRAY }
    if e.battery then
        group[#group + 1] = gap
        group[#group + 1] = TextWidget:new{ text = e.battery, face = face, bold = true }
    end
    self.status_text = (badge or "") .. "|" .. e.time .. "|" .. tostring(e.wifi) .. "|" .. (e.battery or "")
    return group
end

--- Barra de arriba: ☰ (o la flecha), el título en una caja y la hora, Wi-Fi y batería.
function Screen_:topBar(screen_w)
    local pad = Size.padding.large
    local size = px(36)
    self.menu_frame = frame(IconWidget:new{ icon = self.icono_barra, width = size, height = size })
    local group = self:statusGroup()
    local reserve = 0
    if self.status_text:sub(1, 1) == "|" then
        local w = FrameContainer:new{ bordersize = 0, padding = 0,
            padding_left = Size.padding.default, padding_right = Size.padding.default,
            TextWidget:new{ text = "\u{F001} \u{F04B}", face = Font:getFace("smallinfofont"), bold = true } }
        reserve = w:getSize().w + 2 * Size.padding.default
    end
    self.status_widget = RightContainer:new{
        dimen = Geom:new{ w = group:getSize().w + reserve + px(24), h = group:getSize().h },
        group,
    }
    local free = screen_w - 4 * pad - size - self.status_widget:getSize().w
    local inner = free - 2 * Size.padding.default - 2 * Size.border.button
    local title = TextWidget:new{ text = self.title or "", face = Font:getFace("cfont", 20), bold = true,
        max_width = inner }
    self.title_frame = FrameContainer:new{
        bordersize = Size.border.button, radius = Size.radius.button,
        padding = Size.padding.default, padding_top = Size.padding.small, padding_bottom = Size.padding.small,
        CenterContainer:new{ dimen = Geom:new{ w = inner, h = title:getSize().h }, title },
    }
    local height = math.max(self.title_frame:getSize().h, size) + 2 * Size.padding.default
    local d = self.status_widget.dimen
    self.status_area = Geom:new{ x = screen_w - pad - d.w, y = math.floor((height - d.h) / 2),
        w = d.w, h = d.h }
    -- zona de toque generosa para ☰: toda la esquina izquierda de la barra
    self.menu_area = Geom:new{ x = 0, y = 0, w = 2 * pad + size + pad, h = height }
    return VerticalGroup:new{
        align = "left",
        HorizontalGroup:new{
            align = "center",
            HorizontalSpan:new{ width = pad },
            self.menu_frame,
            HorizontalSpan:new{ width = pad },
            CenterContainer:new{ dimen = Geom:new{ w = free, h = height }, self.title_frame },
            HorizontalSpan:new{ width = pad },
            self.status_widget,
            HorizontalSpan:new{ width = pad },
        },
        LineWidget:new{ dimen = Geom:new{ w = screen_w, h = Size.line.thick * 2 } },
    }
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

function Screen_:assemble(content, footer)
    local w, h = Screen:getWidth(), Screen:getHeight()
    local bar = self:topBar(w)
    self.bar_height = bar:getSize().h
    self.footer_frame = frame(footer)
    self[1] = FrameContainer:new{
        width = w, height = h, background = WHITE, bordersize = 0, padding = 0, margin = 0,
        OverlapGroup:new{
            dimen = Geom:new{ w = w, h = h },
            VerticalGroup:new{ align = "center", bar, content },
            BottomContainer:new{ dimen = Geom:new{ w = w, h = h }, self.footer_frame },
        },
    }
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
    local top = UIManager:getNthTopWidget()
    if self.menu_area and ges.pos:intersectWith(self.menu_area) then
        self:onMenu()
        return true
    end
    return self:tocar(ges) or true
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
    title = "KAP",
}

local BUTTONS = { "prev", "minus", "play", "plus", "next" }
local SALTO = 15 -- segundos de −15 / +15

function Player:build()
    local w = Screen:getWidth()
    self.header_frame = frame(self:header())

    self.progress_frame = FrameContainer:new{
        bordersize = 0, padding = 0, width = w, height = px(64),
        self:progressGroup(),
    }

    local row = self:buttonRow()
    self.buttons_frame = FrameContainer:new{
        bordersize = 0, padding = 0, width = w, height = row:getSize().h,
        row,
    }

    -- píldoras de estado; la del volumen tiene ancho fijo y su marco (cambia al tocarla)
    self.volume_frame = frame(self:volumePill())
    self.repeat_frame = frame(pill(T("Repetir: %1", REPEAT_TEXT[Music.repeatMode()])))
    self.shuffle_frame = frame(pill(T("Aleatorio: %1", Music.shuffle() and "sí" or "no")))
    local chips = { self.volume_frame, self.repeat_frame, self.shuffle_frame }
    local left = Music.sleepLeft()
    self.sleep_frame = nil
    if left then
        self.sleep_frame = frame(pill(T("Se detiene en %1 min", left), { bg = WHITE, border = px(2) }))
        chips[#chips + 1] = self.sleep_frame
    end
    local chip_rows = VerticalGroup:new{ align = "center" }
    local chip_row = HorizontalGroup:new{ align = "center" }
    local row_w = 0
    for _k, ch in ipairs(chips) do
        local cw = ch:getSize().w
        if row_w > 0 and row_w + px(12) + cw > w - 2 * px(24) then
            chip_rows[#chip_rows + 1] = chip_row
            chip_rows[#chip_rows + 1] = VerticalSpan:new{ width = px(10) }
            chip_row, row_w = HorizontalGroup:new{ align = "center" }, 0
        end
        if row_w > 0 then chip_row[#chip_row + 1] = HorizontalSpan:new{ width = px(12) } end
        chip_row[#chip_row + 1] = ch
        row_w = row_w + (row_w > 0 and px(12) or 0) + cw
    end
    chip_rows[#chip_rows + 1] = chip_row

    local footer = FrameContainer:new{ bordersize = 0, padding = px(12),
        centered(text(self:textoPie(), 14, { color = DIM }), w - px(24)) }

    -- cuántas filas caben en «A continuación» (3 como mínimo)
    local h = Screen:getHeight()
    local bar_h = self:topBar(w):getSize().h
    local used = bar_h + px(28) + self.header_frame:getSize().h + px(26) + px(64) + px(18)
        + row:getSize().h + px(26) + chip_rows:getSize().h + px(26) + footer:getSize().h + px(16)
    local row_h = text("Ag", 19):getSize().h + px(20)
    local overhead = 2 * px(16) + text("A", 15):getSize().h + px(6)
    self.n_next = math.max(3, math.min(8, math.floor((h - used - overhead) / row_h)))
    self.card_frame = frame(self:card())

    local content = VerticalGroup:new{
        align = "center",
        VerticalSpan:new{ width = px(28) },
        self.header_frame,
        VerticalSpan:new{ width = px(26) },
        self.progress_frame,
        VerticalSpan:new{ width = px(18) },
        self.buttons_frame,
        VerticalSpan:new{ width = px(26) },
        centered(chip_rows, w),
        VerticalSpan:new{ width = px(26) },
        self.card_frame,
    }
    self:assemble(content, footer)
end

--- Pie: el parlante o audífonos conectados (o que falta conectarlos).
function Player:textoPie()
    local nombre = M.dispositivoBluetooth and M.dispositivoBluetooth()
    if nombre then return I.bluetooth .. "  " .. nombre .. "   ·   desliza para cambiar de canción" end
    return I.bluetooth .. "  Sin Bluetooth: conecta un parlante en los ajustes del Kindle"
end

--- Portada y título, a todo el ancho.
function Player:header()
    local w = Screen:getWidth()
    local margin = px(36)
    local c, index = Music.current()
    local list = Music.songs()
    local side = px(170)
    local cover = icon("cover", side, side, WHITE, function()
        return FrameContainer:new{
            background = CARD, bordersize = 0, radius = px(30), padding = 0,
            CenterContainer:new{ dimen = Geom:new{ w = side, h = side },
                text(I.music, 72, { color = Blitbuffer.COLOR_GRAY_3 }) },
        }
    end)
    local title_w = w - 2 * margin - side - px(26)
    local st = not c and Music.station()
    local info = st and VerticalGroup:new{
        align = "left",
        text("RADIO POR INTERNET", 15, { bold = true, color = DIM }),
        VerticalSpan:new{ width = px(8) },
        text(st.name, 28, { bold = true, max = title_w }),
        VerticalSpan:new{ width = px(8) },
        text("Toca aquí para ver las emisoras", 16, { color = DIM, max = title_w }),
    } or VerticalGroup:new{
        align = "left",
        text(c and (Music.playing() and "SONANDO" or "EN PAUSA") or "NADA SONANDO", 15, { bold = true, color = DIM }),
        VerticalSpan:new{ width = px(8) },
        text(c and c.title or "Elige una canción", 28, { bold = true, max = title_w }),
        VerticalSpan:new{ width = px(8) },
        text(c and c.name or "Toca aquí o ☰ → Lista de canciones", 16, { color = DIM, max = title_w }),
        VerticalSpan:new{ width = px(12) },
        pill(c and T("Canción %1 de %2", index, #list) or T("%1 canciones", #list)),
    }
    local header = HorizontalGroup:new{
        align = "center",
        HorizontalSpan:new{ width = margin }, cover, HorizontalSpan:new{ width = px(26) }, info,
    }
    return LeftContainer:new{ dimen = Geom:new{ w = w, h = header:getSize().h }, header }
end

--- Una fila de «A continuación» (n = 1…3).
function Player:nextRow(n, pressed)
    local p = self.up_next[n]
    local inner = Screen:getWidth() - 2 * px(24) - 2 * px(18)
    local dur = Music.duration(p.song)
    return FrameContainer:new{
        background = pressed and FOCUS or nil, bordersize = 0, radius = px(12),
        padding = 0, padding_left = px(8), padding_right = px(8), padding_top = px(10), padding_bottom = px(10),
        ends(text(p.song.title, 19, { bold = pressed, max = inner - px(90) }),
            text(dur > 0 and Mp3.time(dur) or "", 17, { color = DIM }), inner - px(16)),
    }
end

--- La tarjeta «A continuación»: las 3 siguientes.
function Player:card()
    local w = Screen:getWidth()
    local c = Music.current()
    self.up_next = Music.upNext(self.n_next or 3)
    self.next_frames = {}
    local card = VerticalGroup:new{ align = "left",
        text("A CONTINUACIÓN", 15, { bold = true, color = DIM }), VerticalSpan:new{ width = px(6) } }
    if #self.up_next == 0 then
        card[#card + 1] = text(c and "Es la última de la lista" or "—", 18, { color = DIM })
    end
    for n in ipairs(self.up_next) do
        self.next_frames[n] = frame(self:nextRow(n))
        card[#card + 1] = self.next_frames[n]
    end
    Music.saveDurations()
    return FrameContainer:new{
        background = CARD, bordersize = 0, radius = px(24), padding = px(16),
        padding_left = px(20), padding_right = px(20), width = w - 2 * px(24),
        card,
    }
end

--- Los cinco botones, centrados; cada uno en su marco.
function Player:buttonRow()
    local e = Music.status()
    local row = HorizontalGroup:new{ align = "center" }
    self.button_frames = {}
    for n, id in ipairs(BUTTONS) do
        if n > 1 then row[#row + 1] = HorizontalSpan:new{ width = px(18) } end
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

--- Otra canción: título, progreso, botones y «A continuación», sin la barra ni las píldoras.
function Player:changeTrack()
    if #Music.upNext(self.n_next or 3) ~= #(self.up_next or {}) then return self:redraw() end
    local ok = self:repaintPart(self.header_frame, self:header())
    ok = self:repaintPart(self.progress_frame, self:progressGroup()) and ok
    ok = self:repaintButtons({ 1, 2, 3, 4, 5 }) and ok
    ok = self:repaintPart(self.card_frame, self:card()) and ok
    if not ok then self:redraw() end
end

--- La píldora del volumen, siempre tan ancha como «Volumen 100 %».
function Player:volumePill()
    local p = pill(I.volume .. "  " .. T("Volumen %1 %", Music.volume()))
    local width = pill(I.volume .. "  " .. T("Volumen %1 %", 100)):getSize().w
    return CenterContainer:new{ dimen = Geom:new{ w = width, h = p:getSize().h }, p }
end

function Player:progressGroup()
    local w = Screen:getWidth()
    local width = w - 2 * px(36)
    self.bar_width = width
    local e = Music.status()
    local c = Music.current()
    local dur = (e.dur and e.dur > 0) and e.dur or (c and Music.duration(c)) or 0
    local pos = math.min(e.pos or 0, dur > 0 and dur or math.huge)
    self.shown_sec = math.floor(pos)
    local bar = ProgressWidget:new{
        width = width, height = px(14), percentage = dur > 0 and pos / dur or 0,
        radius = px(7), bordersize = 0, margin_h = 0, margin_v = 0,
        bgcolor = PILL, fillcolor = BLACK,
    }
    local times = ends(text(Mp3.time(pos), 19, { bold = true }),
        text(dur > 0 and Mp3.time(dur) or "--:--", 19, { color = DIM }), width)
    return CenterContainer:new{ dimen = Geom:new{ w = w, h = px(64) },
        VerticalGroup:new{ align = "center", bar, VerticalSpan:new{ width = px(10) }, times } }
end

--- Un botón: círculo (anterior, siguiente), píldora (−15, +15) o el círculo negro de play.
-- pressed: el anillo gris un momento al tocarlo.
function Player:button(id, pressed, e)
    local suffix = pressed and "_focus" or ""
    if id == "play" then
        local size = px(120)
        local side = size + 2 * px(4) + 2 * px(5)
        local paused_icon = e.state == "playing"
        return icon((paused_icon and "pause" or "play") .. suffix, side, side, WHITE, function()
            local circle = FrameContainer:new{
                background = BLACK, bordersize = 0, radius = size / 2, padding = 0,
                CenterContainer:new{ dimen = Geom:new{ w = size, h = size },
                    text(paused_icon and I.pause or I.play, 44, { color = WHITE }) },
            }
            return FrameContainer:new{
                bordersize = px(5), color = pressed and FOCUS or WHITE, background = WHITE,
                radius = size / 2 + px(9), padding = px(4), circle,
            }
        end)
    end
    local width, height, content
    local is_pill = id == "minus" or id == "plus"
    if is_pill then
        width, height = px(92), px(62)
        content = text(id == "minus" and ("−" .. SALTO) or ("+" .. SALTO), 22, { bold = true })
    else
        width, height = px(80), px(80)
        content = text(id == "prev" and I.prev or I.next, 28)
    end
    local drawn = function()
        return FrameContainer:new{
            background = pressed and FOCUS or WHITE, bordersize = px(2), color = BLACK,
            radius = height / 2, padding = 0,
            CenterContainer:new{ dimen = Geom:new{ w = width, h = height }, content },
        }
    end
    local W, H = width + 2 * px(2), height + 2 * px(2)
    if not is_pill then return icon(id .. suffix, W, H, WHITE, drawn) end
    local bg = icon("pill" .. suffix, W, H, WHITE, function() return nil end)
    if not bg then return drawn() end
    local dimen = Geom:new{ w = W, h = H }
    return OverlapGroup:new{ dimen = dimen, bg, CenterContainer:new{ dimen = dimen, content } }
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
        self:repaintPart(self.volume_frame, self:volumePill())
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

--- El botón se ve apretado un momento (anillo gris) y luego hace lo suyo.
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
    for n, fr in ipairs(self.next_frames or {}) do
        if dentro(fr, ges) then
            local p = self.up_next and self.up_next[n]
            if p then
                self:repaintPart(fr, self:nextRow(n, true), CARD)
                UIManager:scheduleIn(0.15, function() Music.play(p.index, 0) end)
            end
            return true
        end
    end
    if dentro(self.header_frame, ges) or dentro(self.title_frame, ges) then
        if Music.station() then
            UIManager:show(M.Radio:new{ from_player = true })
        else
            UIManager:show(M.Songs:new{ from_player = true })
        end
        return true
    end
end

function Player:deslizar(paso)
    if paso > 0 then Music.next(true) else Music.prev() end
end

function Player:onMenu()
    M.menu(self)
    return true
end

---------------------------------------------------------------- lista de canciones

local Songs = Screen_:extend{
    name = "kap_canciones",
    title = "Canciones",
    icono_barra = "chevron.left",
    page = 1,
    from_player = false,
}

local function totalText()
    local n = #Music.songs()
    local t, all = Music.total()
    local s = n == 1 and "1 canción" or T("%1 canciones", n)
    if all and t > 0 then
        local h, m = math.floor(t / 3600), math.floor(t / 60) % 60
        s = s .. " · " .. (h > 0 and T("%1 h %2 min", h, m) or T("%1 min", m))
    end
    return s
end

--- Una fila: número (o ♪ si suena), título y duración. La que suena va en negro.
function Songs:row(i, c, pressed, width)
    local playing = (select(2, Music.current())) == i and Music.active()
    local color = playing and WHITE or BLACK
    local dur = Music.duration(c)
    local left = HorizontalGroup:new{ align = "center",
        CenterContainer:new{ dimen = Geom:new{ w = px(34), h = px(26) },
            text(playing and I.music or tostring(i), 16, { bold = playing, color = playing and WHITE or DIM }) },
        HorizontalSpan:new{ width = px(14) },
        text(c.title, 20, { bold = pressed or playing, color = color, max = width - px(150) }),
    }
    local right = text(dur > 0 and Mp3.time(dur) or "", 16, { color = playing and WHITE or DIM })
    local bg = nil
    if playing then bg = pressed and Blitbuffer.COLOR_GRAY_4 or BLACK
    elseif pressed then bg = FOCUS end
    return FrameContainer:new{
        background = bg, bordersize = 0, radius = px(20), padding = 0,
        padding_left = px(16), padding_right = px(16), padding_top = px(14), padding_bottom = px(14),
        ends(left, right, width - px(32)),
    }
end

local function folderLabel()
    local f = Music.folder()
    return (f:match("([^/]+)/*$") or f) .. "/"
end

function Songs:build()
    local w, h = Screen:getWidth(), Screen:getHeight()
    local list = Music.songs()
    local width = w - 2 * px(18)
    if not self.page_set then
        local _k, i = Music.current()
        self.first_focus = i
    end

    local row_h = px(56)
    if list[1] then row_h = self:row(1, list[1], false, width):getSize().h + px(4) end
    local bar_h = self:topBar(w):getSize().h
    local free = h - bar_h - px(96) - px(64) - px(16)
    self.per_page = math.max(1, math.floor(free / row_h))
    self.pages = math.max(1, math.ceil(#list / self.per_page))
    if not self.page_set and self.first_focus then
        self.page = math.floor((self.first_focus - 1) / self.per_page) + 1
    end
    self.page_set = true
    self.page = math.max(1, math.min(self.page, self.pages))

    self.all_frame = frame(FrameContainer:new{
        background = BLACK, bordersize = 0, radius = px(22),
        padding = 0, padding_left = px(18), padding_right = px(18), padding_top = px(10), padding_bottom = px(10),
        text(I.play .. "  Todas", 17, { bold = true, color = WHITE }),
    })
    self.shuffle_btn_frame = frame(FrameContainer:new{
        background = WHITE, bordersize = px(2), color = BLACK, radius = px(22),
        padding = 0, padding_left = px(16), padding_right = px(16), padding_top = px(8), padding_bottom = px(8),
        text(I.shuffle .. "  Aleatorio", 17, { bold = true }),
    })
    local head_buttons = HorizontalGroup:new{ align = "center",
        self.all_frame, HorizontalSpan:new{ width = px(12) }, self.shuffle_btn_frame }
    local info = VerticalGroup:new{ align = "left",
        text(folderLabel(), 24, { bold = true, max = w / 2 }),
        text(totalText(), 16, { color = DIM }) }
    local header = FrameContainer:new{ bordersize = 0, padding = 0,
        padding_left = px(26), padding_right = px(26), padding_top = px(18), padding_bottom = px(14),
        ends(info, head_buttons, w - 2 * px(26)) }

    self.row_frames = {}
    local rows = VerticalGroup:new{ align = "center" }
    if #list == 0 then
        rows[#rows + 1] = VerticalSpan:new{ width = px(30) }
        rows[#rows + 1] = text(T("No hay archivos MP3 en %1", Music.folder()), 18, { color = DIM, max = width })
        rows[#rows + 1] = VerticalSpan:new{ width = px(10) }
        rows[#rows + 1] = text("Cópialos por USB o elige otra carpeta en ☰ del reproductor.", 16, { color = DIM, max = width })
    end
    local first = (self.page - 1) * self.per_page + 1
    for i = first, math.min(#list, first + self.per_page - 1) do
        self.row_frames[i] = frame(self:row(i, list[i], false, width))
        rows[#rows + 1] = self.row_frames[i]
        rows[#rows + 1] = VerticalSpan:new{ width = px(4) }
    end
    Music.saveDurations()

    local content = VerticalGroup:new{ align = "center", header, rows }
    local fw = w - px(40)
    self.prev_page_frame = frame(text(self.page > 1 and "‹  Anterior" or " ", 17, { bold = true }))
    self.next_page_frame = frame(text(self.page < self.pages and "Siguiente  ›" or " ", 17, { bold = true }))
    local footer = FrameContainer:new{ bordersize = 0, padding = 0,
        padding_left = px(20), padding_right = px(20), padding_bottom = px(14), padding_top = px(10),
        OverlapGroup:new{
            dimen = Geom:new{ w = fw, h = px(40) },
            LeftContainer:new{ dimen = Geom:new{ w = fw, h = px(40) }, self.prev_page_frame },
            CenterContainer:new{ dimen = Geom:new{ w = fw, h = px(40) },
                pill(T("Página %1 de %2", self.page, self.pages), { size = 15 }) },
            RightContainer:new{ dimen = Geom:new{ w = fw, h = px(40) }, self.next_page_frame },
        } }
    self:assemble(content, footer)
end

function Songs:onMusicChange(change)
    if change == "list" then return self:redraw() end
    if change ~= "track" and change ~= "state" then return end
    local list = Music.songs()
    local width = Screen:getWidth() - 2 * px(18)
    local ok = next(self.row_frames or {}) ~= nil
    for i, fr in pairs(self.row_frames or {}) do
        if list[i] then
            ok = self:repaintPart(fr, self:row(i, list[i], false, width)) and ok
        end
    end
    if not ok then self:redraw() end
end

function Songs:turnPage(delta)
    local p = math.max(1, math.min(self.pages, self.page + delta))
    if p == self.page then return end
    self.page = p
    self:redraw()
end

function Songs:deslizar(paso) self:turnPage(paso) end

--- Después de elegir: al reproductor (si venía de él, vuelve).
function Songs:goToPlayer()
    UIManager:close(self)
    if not self.from_player then
        UIManager:show(Player:new{})
    end
end

function Songs:tocar(ges)
    if dentro(self.all_frame, ges) then
        if #Music.songs() > 0 then
            Music.playAll(false)
            self:goToPlayer()
        end
        return true
    end
    if dentro(self.shuffle_btn_frame, ges) then
        if #Music.songs() > 0 then
            Music.playAll(true)
            self:goToPlayer()
        end
        return true
    end
    if dentro(self.prev_page_frame, ges) then self:turnPage(-1) return true end
    if dentro(self.next_page_frame, ges) then self:turnPage(1) return true end
    local list = Music.songs()
    local width = Screen:getWidth() - 2 * px(18)
    for i, fr in pairs(self.row_frames or {}) do
        if dentro(fr, ges) and list[i] then
            self:repaintPart(fr, self:row(i, list[i], true, width))
            UIManager:scheduleIn(0.15, function()
                Music.play(i, 0)
                self:goToPlayer()
            end)
            return true
        end
    end
end

--- La flecha de la barra: volver.
function Songs:onMenu()
    if self.from_player then
        UIManager:close(self)
    else
        self:goToPlayer()
    end
    return true
end

---------------------------------------------------------------- radio por internet

--- Radio por internet (la misma disposición que la del K3aPlayer, con toques): la emisora puesta
-- (icono, nombre, estado), sus tres botones (anterior, play / detener, siguiente) y las emisoras
-- por páginas. Tocar una emisora la pone; deslizar cambia de página; ‹ vuelve y la radio sigue.
local Radio = Screen_:extend{
    name = "kap_radio",
    title = "Radio por internet",
    icono_barra = "chevron.left",
    page = 1,
}

local RADIO_BUTTONS = { "prev", "play", "next" }

local STATE_TEXT = {
    connecting = "Conectando…", playing = "EN VIVO", paused = "Detenido",
    error = "Sin conexión", stopped = "Detenido",
}

function Radio:build()
    local w, h = Screen:getWidth(), Screen:getHeight()
    local _st, i = Music.station()
    self.header_frame = frame(self:header())
    self.state_frame = FrameContainer:new{ bordersize = 0, padding = 0, width = w, height = px(48),
        self:stateLine() }
    local row = self:buttonRow()
    self.buttons_frame = FrameContainer:new{ bordersize = 0, padding = 0, width = w, height = row:getSize().h, row }

    -- cuántas emisoras caben en la tarjeta
    local all = Music.stations()
    local footer = FrameContainer:new{ bordersize = 0, padding = px(12),
        centered(text("Toca una emisora · desliza para cambiar de página · ‹ vuelve y la radio sigue", 14,
            { color = DIM }), w - px(24)) }
    local row_h = all[1] and (self:stationRow(1, false):getSize().h + px(2)) or px(60)
    local used = self:topBar(w):getSize().h + px(20) + self.header_frame:getSize().h + px(12)
        + px(48) + px(10) + row:getSize().h + px(18) + footer:getSize().h + px(8)
    -- la tarjeta: márgenes, título y, si hace falta, el rótulo de página
    local overhead = 2 * px(14) + text("A", 15):getSize().h + px(6)
    self.per_page = math.max(1, math.floor((h - used - overhead) / row_h))
    self.pages = math.max(1, math.ceil(#all / self.per_page))
    if not self.page_set and i then self.page = math.floor((i - 1) / self.per_page) + 1 end
    self.page_set = true
    self.page = math.max(1, math.min(self.page, self.pages))
    self.list_frame = frame(self:stationList())
    if self.pages == 1 then
        -- una sola página: sin la indicación de deslizar (la misma altura)
        footer = FrameContainer:new{ bordersize = 0, padding = px(12),
            centered(text("Toca una emisora · ‹ vuelve y la radio sigue", 14, { color = DIM }), w - px(24)) }
    end

    local content = VerticalGroup:new{
        align = "center",
        VerticalSpan:new{ width = px(20) },
        self.header_frame,
        VerticalSpan:new{ width = px(12) },
        self.state_frame,
        VerticalSpan:new{ width = px(10) },
        self.buttons_frame,
        VerticalSpan:new{ width = px(18) },
        self.list_frame,
    }
    self.shown_station = i
    self:assemble(content, footer)
end

--- Icono de radio, nombre de la emisora y qué es.
function Radio:header()
    local w = Screen:getWidth()
    local margin = px(36)
    local st = Music.station() or Music.stations()[Music.lastStation()]
        or { name = "No hay emisoras", info = "" }
    local size = px(140)
    local cover = icon("radio", size, size, WHITE, function()
        return FrameContainer:new{
            background = CARD, bordersize = 0, radius = px(26), padding = 0,
            CenterContainer:new{ dimen = Geom:new{ w = size, h = size },
                text(I.wifi, 60, { color = Blitbuffer.COLOR_GRAY_3 }) },
        }
    end)
    local title_w = w - 2 * margin - size - px(26)
    local info = VerticalGroup:new{
        align = "left",
        text(Music.station() and "AL AIRE" or "RADIO POR INTERNET", 15, { bold = true, color = DIM }),
        VerticalSpan:new{ width = px(8) },
        text(st.name, 26, { bold = true, max = title_w }),
        VerticalSpan:new{ width = px(8) },
        text(st.info or "", 16, { color = DIM, max = title_w }),
    }
    local header = HorizontalGroup:new{ align = "center",
        HorizontalSpan:new{ width = margin }, cover, HorizontalSpan:new{ width = px(26) }, info }
    return LeftContainer:new{ dimen = Geom:new{ w = w, h = header:getSize().h }, header }
end

--- «EN VIVO · 12:30 escuchados», «Conectando…», «Detenido»… y el volumen (tocarlo lo cambia).
function Radio:stateLine()
    local w = Screen:getWidth()
    local e = Music.status()
    local on = Music.station() ~= nil
    local state = on and (e.state or "stopped") or "stopped"
    self.shown_pos = e.pos or 0
    local left = pill(STATE_TEXT[state] or state, (state == "playing") and { bg = BLACK, color = WHITE } or nil)
    local listened = (on and state == "playing") and T("%1 escuchados", Mp3.time(e.pos or 0)) or ""
    local row = HorizontalGroup:new{ align = "center", left, HorizontalSpan:new{ width = px(12) },
        text(listened, 17, { color = DIM }) }
    self.radio_volume_frame = frame(pill(I.volume .. "  " .. T("Volumen %1 %", Music.volume()), { size = 15 }))
    return CenterContainer:new{ dimen = Geom:new{ w = w, h = px(48) },
        ends(row, self.radio_volume_frame, w - 2 * px(36)) }
end

function Radio:buttonState()
    return { state = Music.playing() and "playing" or "paused" }
end

function Radio:buttonRow()
    local e = self:buttonState()
    local row = HorizontalGroup:new{ align = "center" }
    self.button_frames = {}
    for n, id in ipairs(RADIO_BUTTONS) do
        if n > 1 then row[#row + 1] = HorizontalSpan:new{ width = px(36) } end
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

--- Una emisora: ♪ y en negro la que suena; gris un momento al tocarla.
function Radio:stationRow(n, pressed)
    local st = Music.stations()[n]
    local width = Screen:getWidth() - 2 * px(24) - 2 * px(16)
    local _s, on = Music.station()
    local playing = on == n
    local bg = nil
    if playing then bg = pressed and Blitbuffer.COLOR_GRAY_4 or BLACK
    elseif pressed then bg = FOCUS end
    local color = playing and WHITE or BLACK
    -- a la derecha solo el formato («HE-AAC 64 kbps»), sin la cadena; el nombre usa el resto
    local fmt = ((st.info or ""):match("([^·]+)$") or ""):gsub("^%s+", ""):gsub("%s+$", "")
    local right = text(fmt, 15, { color = playing and WHITE or DIM })
    local inner = width - px(24)
    local name_max = inner - px(30) - px(12) - right:getSize().w - px(16)
    return FrameContainer:new{
        background = bg, bordersize = 0, radius = px(18), padding = 0,
        padding_left = px(12), padding_right = px(12), padding_top = px(9), padding_bottom = px(9),
        ends(HorizontalGroup:new{ align = "center",
                CenterContainer:new{ dimen = Geom:new{ w = px(30), h = px(26) },
                    text(playing and I.music or tostring(n), 16, { bold = true, color = playing and WHITE or DIM }) },
                HorizontalSpan:new{ width = px(12) },
                text(st.name, 20, { bold = pressed or playing, color = color, max = name_max }) },
            right, inner),
    }
end

function Radio:stationList()
    local w = Screen:getWidth()
    local all = Music.stations()
    self.station_frames = {}
    local title = "EMISORAS"
    if self.pages > 1 then title = title .. "  ·  " .. T("página %1 de %2", self.page, self.pages) end
    local card = VerticalGroup:new{ align = "left", text(title, 15, { bold = true, color = DIM }),
        VerticalSpan:new{ width = px(6) } }
    local first = (self.page - 1) * self.per_page + 1
    for n = first, math.min(#all, first + self.per_page - 1) do
        self.station_frames[n] = frame(self:stationRow(n))
        card[#card + 1] = self.station_frames[n]
        card[#card + 1] = VerticalSpan:new{ width = px(2) }
    end
    return FrameContainer:new{
        background = CARD, bordersize = 0, radius = px(24), padding = px(14),
        padding_left = px(16), padding_right = px(16), width = w - 2 * px(24),
        card,
    }
end

function Radio:onMusicChange(change)
    if change == "pos" then
        -- cada 30 s (cada repintado gasta CPU que también usa el sonido)
        local pos = Music.status().pos or 0
        if math.floor(pos / 30) == math.floor((self.shown_pos or 0) / 30) then return end
        self:repaintPart(self.state_frame, self:stateLine())
        return
    end
    if change == "state" or change == "volume" then
        self:repaintPart(self.state_frame, self:stateLine())
        if change == "state" then self:repaintButtons({ 2 }) end
        return
    end
    if change == "track" then
        -- otra emisora: cabecera, estado, ▶ / ‖ y las dos filas que cambian (si están en esta página)
        local _s, i = Music.station()
        local ok = self:repaintPart(self.header_frame, self:header())
        ok = self:repaintPart(self.state_frame, self:stateLine()) and ok
        ok = self:repaintButtons({ 2 }) and ok
        -- (sin ipairs: si antes no sonaba ninguna, la primera es nil y ipairs se pararía ahí)
        for _k, n in pairs({ self.shown_station or false, i or false }) do
            if n and self.station_frames and self.station_frames[n] then
                ok = self:repaintPart(self.station_frames[n], self:stationRow(n), CARD) and ok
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
    for n, fr in pairs(self.station_frames or {}) do
        if dentro(fr, ges) then
            self:repaintPart(fr, self:stationRow(n, true), CARD)
            UIManager:scheduleIn(0.15, function()
                if self.closed then return end
                local _s, on = Music.station()
                -- la que ya suena: tocarla otra vez no la corta
                if on == n and Music.playing() then
                    self:repaintPart(fr, self:stationRow(n), CARD)
                else
                    Music.playStation(n)
                end
            end)
            return true
        end
    end
end

--- La flecha de la barra: volver (la radio sigue sonando).
function Radio:onMenu()
    UIManager:close(self)
    if not self.from_player then UIManager:show(Player:new{}) end
    return true
end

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
    self.done_frame = frame(pill("Listo", { bg = BLACK, color = WHITE, size = 18 }))
    local inner = self.card_w - 2 * px(26)
    self.card = FrameContainer:new{
        background = WHITE, bordersize = px(3), color = BLACK, radius = px(28),
        padding = px(26), padding_top = px(20), padding_bottom = px(22),
        VerticalGroup:new{ align = "center",
            ends(text(I.volume .. "  VOLUMEN", 16, { bold = true, color = DIM }), self.value_frame, inner),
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
    title = "Canciones por Wi-Fi",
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
    self.error = not ok and (err or "No se pudo encender el servidor") or nil
    self.ip = Wifi.ip()
    -- que el Kindle no se duerma mientras el servidor está encendido
    os.execute("lipc-set-prop com.lab126.powerd preventScreenSaver 1 >/dev/null 2>&1")
    Screen_.init(self)
end

function WifiScreen:evento(tipo, nombre)
    local t
    if tipo == "conectado" then t = "Se conectó un navegador"
    elseif tipo == "subida" then t = "Recibida: " .. nombre
    elseif tipo == "eliminada" then t = "Eliminada: " .. nombre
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
        text("ACTIVIDAD", 15, { bold = true, color = DIM }), VerticalSpan:new{ width = px(8) } }
    if #self.actividad == 0 then
        g[#g + 1] = text("Todavía nada", 17, { color = DIM })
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
        add(box(self.error and ("No se pudo encender el servidor: " .. self.error)
            or "No hay conexión Wi-Fi. Conéctate a una red en los ajustes del Kindle y vuelve a abrir esta pantalla.", 20))
    else
        add(box("En el navegador de un celular o un PC conectado a la misma red Wi-Fi, abre:", 19))
        gap(16)
        add(pill(T("http://%1:%2", self.ip, self.servidor.puerto), { bg = BLACK, color = WHITE, size = 28 }))
        gap(30)
        add(text("CÓDIGO PARA ENTRAR", 15, { bold = true, color = DIM }))
        gap(6)
        add(text(self.servidor.pin:gsub("(%d)", "%1 "):sub(1, -2), 56, { bold = true }))
        gap(24)
        add(box("Ahí puedes subir canciones MP3 y eliminar las que sobran (marca los posibles duplicados).", 17,
            { color = DIM }))
        gap(30)
        self.activity_frame = frame(self:activityCard())
        add(self.activity_frame)
    end
    local footer = FrameContainer:new{ bordersize = 0, padding = px(12),
        centered(text("La música sigue sonando · ‹ apaga el servidor", 14, { color = DIM }), w - px(24)) }
    self:assemble(content, footer)
end

function WifiScreen:onMusicChange() end

function WifiScreen:onMenu()
    UIManager:close(self)
    return true
end

function WifiScreen:onCloseWidget()
    if self.servidor then self.servidor:detener() end
    -- el Kindle puede volver a dormirse, salvo que siga sonando algo
    if not Music.playing() then
        os.execute("lipc-set-prop com.lab126.powerd preventScreenSaver 0 >/dev/null 2>&1")
    end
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
    title = "Acerca de KAP",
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
    add(box("Música y radio por internet en el Kindle, por parlantes o audífonos Bluetooth.", 19))
    gap(26)
    local nombre = M.dispositivoBluetooth and M.dispositivoBluetooth()
    add(box(I.bluetooth .. "  " .. (nombre or "Sin Bluetooth conectado"), 17, { color = DIM }))
    gap(6)
    add(box(T("%1  %2 · %3", I.folder, Music.folder(), totalText()), 17, { color = DIM }))
    gap(40)
    add(FrameContainer:new{
        background = CARD, bordersize = 0, radius = px(24), padding = px(20), width = w - 2 * px(24),
        VerticalGroup:new{ align = "left",
            text("CRÉDITOS", 15, { bold = true, color = DIM }),
            VerticalSpan:new{ width = px(10) },
            box("Funciona sobre KOReader (AGPL-3.0).", 16, { align = "left", bg = CARD }),
            VerticalSpan:new{ width = px(8) },
            box("MP3: minimp3, de lieff (CC0).", 16, { align = "left", bg = CARD }),
            VerticalSpan:new{ width = px(8) },
            box("Radio AAC: FAAD2 2.11.4 (GPL v2 o posterior). Code from FAAD2 is copyright (c) Nero AG, www.nero.com", 16, { align = "left", bg = CARD }),
        },
    })
    local footer = FrameContainer:new{ bordersize = 0, padding = px(12),
        centered(text("‹ vuelve", 14, { color = DIM }), w - px(24)) }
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

function M.elegirTemporizador()
    local left = Music.sleepLeft()
    local o = {}
    for _k, m in ipairs({ 15, 30, 45, 60, 90 }) do
        o[#o + 1] = { text = T("%1 minutos", m), on_tap = function() Music.sleepIn(m) end }
    end
    o[#o + 1] = { text = "Sin temporizador", current = not left, on_tap = function() Music.sleepIn(nil) end }
    choose("Detener la música en…", o)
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
        title = "Carpeta de música",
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
        UIManager:show(InfoMessage:new{ text = "No se pudo abrir el selector de carpetas.", timeout = 4 })
        return
    end
    UIManager:show(chooser)
end

function M.irAMinuto()
    local dialog
    dialog = InputDialog:new{
        title = "Ir al minuto",
        description = "Escribe minutos:segundos (por ejemplo 1:30) o solo los minutos.",
        input = "", input_hint = "1:30",
        input_type = "string",
        buttons = { {
            { text = "Cancelar", id = "close", callback = function() UIManager:close(dialog) end },
            { text = "Ir", is_enter_default = true, callback = function()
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
        UIManager:show(InfoMessage:new{ text = "Las opciones de red no están disponibles.", timeout = 3 })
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
    o[#o + 1] = { section = "WI-FI · " .. (conectado and ("conectado" .. (red and red.ssid and (" a " .. red.ssid) or ""))
        or (encendido and "encendido, sin conexión" or "apagado")) }
    o[#o + 1] = { text = encendido and "Apagar el Wi-Fi" or "Encender el Wi-Fi", on_tap = function()
        if encendido then
            NetworkMgr:toggleWifiOff(alCambiar, true)
        else
            NetworkMgr:toggleWifiOn(alCambiar, false, true)
        end
    end }
    o[#o + 1] = { text = "Elegir una red Wi-Fi…", on_tap = function()
        local function lista() NetworkMgr:reconnectOrShowNetworkMenu(alCambiar, true) end
        if NetworkMgr:isWifiOn() then lista()
        else NetworkMgr:turnOnWifi(lista, true) end
    end }
    o[#o + 1] = { text = "Información de la conexión", on_tap = function()
        local Wifi = require("kap_wifi")
        local lineas = {
            "Wi-Fi: " .. (encendido and "encendido" or "apagado"),
            "Red: " .. ((red and red.ssid) or (conectado and "conectada") or "sin conexión"),
            "Dirección IP: " .. ((conectado and Wifi.ip()) or "—"),
        }
        if conectado and Device.retrieveNetworkInfo then
            local ok2, info = pcall(Device.retrieveNetworkInfo, Device)
            if ok2 and info and info ~= "" then lineas[#lineas + 1] = "\n" .. info end
        end
        UIManager:show(InfoMessage:new{ text = table.concat(lineas, "\n"),
            face = Font:getFace("x_smallinfofont") })
    end }
    o[#o + 1] = { text = "Reconectar el Wi-Fi al despertar",
        current = G_reader_settings:isTrue("auto_restore_wifi"),
        on_tap = function() G_reader_settings:flipNilOrFalse("auto_restore_wifi") end }
    local bt = M.dispositivoBluetooth and M.dispositivoBluetooth()
    o[#o + 1] = { section = "BLUETOOTH · " .. (bt and ("conectado a " .. bt) or "sin aparato conectado") }
    -- los aparatos emparejados: tocar uno lo conecta (o lo desconecta, si es el conectado)
    local aparatos = M.bluetoothEmparejados and M.bluetoothEmparejados() or {}
    for _k, a in ipairs(aparatos) do
        o[#o + 1] = { text = I.bluetooth .. "  " .. a.nombre .. (a.conectado and "  ·  conectado" or ""),
            on_tap = function()
                if a.conectado then M.desconectarBluetooth(a) else M.conectarBluetooth(a) end
            end }
    end
    if #aparatos == 0 then
        o[#o + 1] = { text = "No hay aparatos emparejados", on_tap = function() end }
    end
    o[#o + 1] = { text = "Emparejar un aparato nuevo", on_tap = function()
        UIManager:show(InfoMessage:new{ text = "Para emparejar un parlante o audífonos nuevos: sal de KAP, "
            .. "busca Bluetooth en los ajustes del Kindle y empareja el aparato. Luego aparece aquí, en "
            .. "Conectividad, para conectarlo o desconectarlo." })
    end }
    choose("Conectividad", o)
end

--- Conecta un aparato emparejado y espera (hasta 20 s) a que btfd lo dé por conectado.
function M.conectarBluetooth(a)
    if not (M.bluetoothOrden and M.bluetoothOrden("Connect", a.direccion)) then
        UIManager:show(InfoMessage:new{ text = "No se pudo pedir la conexión con «" .. a.nombre .. "».", timeout = 4 })
        return
    end
    local aviso = InfoMessage:new{ text = "Conectando con «" .. a.nombre .. "»…" }
    UIManager:show(aviso)
    local intentos = 0
    local function mirar()
        intentos = intentos + 1
        local ahora = M.dispositivoBluetooth and M.dispositivoBluetooth()
        if ahora == a.nombre or intentos >= 20 then
            UIManager:close(aviso)
            UIManager:show(InfoMessage:new{ timeout = 3, text = ahora == a.nombre
                and ("Conectado a «" .. a.nombre .. "».")
                or ("No se conectó «" .. a.nombre .. "». Revisa que esté encendido y cerca.") })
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
        text = "¿Desconectar «" .. a.nombre .. "»?" .. (Music.playing() and "\n\nLa música se pausa." or ""),
        ok_text = "Desconectar", cancel_text = "Cancelar",
        ok_callback = function()
            if Music.playing() then Music.toggle() end
            if not (M.bluetoothOrden and M.bluetoothOrden("Disconnect", a.direccion)) then
                UIManager:show(InfoMessage:new{ text = "No se pudo desconectar «" .. a.nombre .. "».", timeout = 4 })
            end
        end,
    })
end

function M.menu(player)
    local options = {}
    local function option(sym, t, action) options[#options + 1] = { sym .. "   " .. t, action } end
    local left = Music.sleepLeft()
    option(I.clock, T("Temporizador · %1", left and T("%1 min", left) or "no"), M.elegirTemporizador)
    option(I.volume, T("Volumen · %1 %", Music.volume()), M.elegirVolumen)
    option(I["repeat"], T("Repetir · %1", REPEAT_TEXT[Music.repeatMode()]), function()
        local o = {}
        for _k, m in ipairs(Music.REPEAT_MODES) do
            o[#o + 1] = { text = T("Repetir: %1", REPEAT_TEXT[m]), current = Music.repeatMode() == m,
                on_tap = function() Music.repeatMode(m) end }
        end
        choose("Repetir", o)
    end)
    option(I.shuffle, T("Aleatorio · %1", Music.shuffle() and "sí" or "no"), function()
        Music.shuffle(not Music.shuffle())
    end)
    option(I.go, "Ir al minuto…", M.irAMinuto)
    option(I.list, "Lista de canciones", function()
        UIManager:show(Songs:new{ from_player = true })
    end)
    option(I.wifi, "Radio por internet", function()
        UIManager:show(M.Radio:new{ from_player = true })
    end)
    option(I.upload, "Canciones por Wi-Fi", M.abrirWifi)
    option(I.network, "Conectividad", M.conectividad)
    option(I.folder, "Carpeta de música…", M.elegirCarpeta)
    option(I.stop, "Detener la música", function() Music.stop() end)
    option(I.info, "Acerca de KAP", function() UIManager:show(M.About:new{}) end)
    option(I.exit, "Salir de KAP", function() M.salir() end)
    local Panel = require("kap_panel")
    local panel = Panel:new{ title = "Opciones", options = options, top = player.bar_height }
    UIManager:show(panel, nil, nil, 0, player.bar_height)
end

--- Abre KAP: el reproductor si hay una canción cargada (o la última que sonó); si no, la lista.
function M.open()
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
    Music.shutdown()
    G_reader_settings:flush()
    for _k = 1, 10 do
        local top = UIManager:getNthTopWidget()
        if not top then break end
        UIManager:close(top)
    end
end

return M
