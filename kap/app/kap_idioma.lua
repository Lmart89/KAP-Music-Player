--[[--
KAP: the language of the app. English by default; Spanish when KAP_DIR/lang says «es», or when it
says «auto» (or does not exist) and the Kindle is in Spanish (/var/local/system/locale). kap-menu
reads the same file each time the dropdown menu opens.

    local Idioma = require("kap_idioma")
    local tr = Idioma.tr
    tr("Songs")            --> "Canciones" in Spanish
    Idioma.setting()       --> "auto", "en" or "es"
    Idioma.set("es")       -- writes the file and switches now

Texts are written in English in the code; kap_es.lua has the Spanish ones (English → Spanish).
--]]--

local Idioma = { lang = "en", SETTINGS = { "auto", "en", "es" } }

local DIR = os.getenv("BSH_DIR") or "."
local FILE = DIR .. "/lang"
local LOCALE = "/var/local/system/locale"
local ES = nil

--- The Kindle's language: «es» if its locale is Spanish, otherwise «en».
function Idioma.kindle(path)
    local f = io.open(path or LOCALE, "r")
    if not f then return "en" end
    local lang = "en"
    for line in f:lines() do
        local v = line:match("^LANG=(%a%a)")
        if v then lang = v:lower() == "es" and "es" or "en" end
    end
    f:close()
    return lang
end

--- What the user chose: «auto», «en» or «es».
function Idioma.setting()
    local f = io.open(FILE, "r")
    if not f then return "auto" end
    local v = (f:read("*l") or ""):match("^%s*(%a+)") or ""
    f:close()
    v = v:lower()
    if v == "en" or v == "es" then return v end
    return "auto"
end

function Idioma.load()
    local s = Idioma.setting()
    Idioma.lang = s == "auto" and Idioma.kindle() or s
    ES = Idioma.lang == "es" and require("kap_es") or nil
end

function Idioma.set(v)
    if v ~= "en" and v ~= "es" then v = "auto" end
    local f = io.open(FILE, "w")
    if f then
        f:write(v, "\n")
        f:close()
    end
    Idioma.load()
end

--- The text in the current language (the English one if there is no translation).
function Idioma.tr(s)
    if ES and s then return ES[s] or s end
    return s
end

Idioma.load()

return Idioma
