--!strict
-- Mod Wheel 0.3.1: mod actions that only have keyboard keys, as a MODS tab in GTA's own L1 wheel.
--
-- Hold L1, go to ITEMS, press R1 once more: the MODS tab (between ITEMS and PETS) shows what you
-- can use where you are ("Edit home" only in or right next to a Homestead home you own,
-- "Homestead" elsewhere on foot, and so on). Point at one and let go of L1 to use it.
-- Needs plugins\mods-tab.asi (the tab itself) and plugins\mod-wheel.asi (presses the keys:
-- a Luau script cannot).
--
-- Change a setting and save the file: VISE reloads the script at once.

local SETTINGS = {
	-- Show the icons from scripts\mod_wheel\icons on the tab's tiles.
	icons = true,
	-- How near (metres, flat distance) to a point of an owned home counts as "in the home".
	home_radius = 25,
	-- How far above or below that point still counts (apartments, upper floors).
	home_height = 12,
	-- How long the key is held down (ms). Scripts that check keys a few times a second need ~120.
	hold_ms = 120,
	-- The old separate wheel (hold L1, press R3). Off: the MODS tab replaces it.
	overlay_wheel = false,
	-- Button for the old wheel, if overlay_wheel is on.
	open_button = "R3",
	use_button = "A",
	close_button = "B",
	size = 1.0,
}

-- The actions. One line each:
--   label: shown on the wheel.   mod: the mod's name, shown under it.
--   keys:  the keyboard key(s), pressed together in this order (names below).
--   when:  "foot" (on foot), "home" (on foot in an owned Homestead home),
--          "away" (on foot, not in an owned home), "vehicle", "any".
--   icon:  picture in scripts\mod_wheel\icons (without .png).
--   on:    false hides it everywhere.
-- The MODS tab has 8 slots: the first 8 actions that fit where you are are shown.
-- Key names: A-Z, 0-9, F1-F24, HOME END PAGEUP PAGEDOWN INSERT DELETE PAUSE,
-- UP DOWN LEFT RIGHT, SHIFT CTRL ALT, ENTER SPACE TAB BACKSPACE, SEMICOLON, NUM0-NUM9, NUM*.
-- F13-F24 exist in Windows but not on most keyboards: a mod set to one of those
-- can only be reached from this wheel, so it never clashes with anything else.
local ACTIONS = {
	{ label = "Edit home", mod = "Homestead", keys = { "H" }, when = "home", icon = "home", on = true },
	{ label = "Homestead", mod = "Homestead", keys = { "H" }, when = "away", icon = "home", on = true },
	-- (Tie Up Hair is already in the game's outfit wheel.)
	{ label = "Street Scene settings", mod = "Street Scene", keys = { "HOME" }, when = "any", icon = "scene", on = true },
	-- Off: set on = true if you use this mod.
	{ label = "Hunger & thirst gauges", mod = "Faim et soif", keys = { "END" }, when = "any", icon = "food", on = false },
	{ label = "Bank Heist keys", mod = "Bank Heist", keys = { "F9" }, when = "foot", icon = "vault", on = true },
	-- Sent to the skateboard weapon script, which does what its NUMPAD 7 does: gives and draws the board, pressed again takes it away.
	{ label = "Skateboard", mod = "Skate", keys = {}, event = "skateboard.toggle", when = "foot", icon = "skateboard", on = true },
	-- OStimGTA: a tap of Numpad * opens its menu in Immersive OStim. The original OStimGTA has it on SEMICOLON, the key right of L. In its menu and scenes the controller works directly.
	{ label = "OStimGTA menu", mod = "OStimGTA", keys = { "NUM*" }, when = "foot", icon = "ostim", on = true },
	-- Off: G is only for a pickup the game put out of reach during a rampage.
	{ label = "Move pickup here", mod = "Rampages", keys = { "G" }, when = "foot", icon = "pickup", on = false },
	-- Off: F1 also opens Agii's Euphoria's menu, F3 is Skate's editor key.
	{ label = "FPS readout", mod = "Dynamic FPS", keys = { "F1" }, when = "any", icon = "fps", on = false },
	{ label = "FPS menu", mod = "Dynamic FPS", keys = { "F3" }, when = "any", icon = "fps", on = false },
}

----------------------------------------------------------------------------

local VK: { [string]: number } = {
	HOME = 0x24, END = 0x23, PAGEUP = 0x21, PAGEDOWN = 0x22, INSERT = 0x2D, DELETE = 0x2E,
	PAUSE = 0x13, UP = 0x26, DOWN = 0x28, LEFT = 0x25, RIGHT = 0x27,
	SHIFT = 0x10, CTRL = 0x11, ALT = 0x12, ENTER = 0x0D, SPACE = 0x20, TAB = 0x09, BACKSPACE = 0x08,
	-- 0x100 + scan code = a place on the keyboard: the key right of L (; on US, Æ on Danish).
	SEMICOLON = 0x127, ["NUM*"] = 0x6A,
}
for i = 0, 25 do
	VK[string.char(65 + i)] = 65 + i
end
for i = 0, 9 do
	VK[tostring(i)] = 0x30 + i
	VK["NUM" .. i] = 0x60 + i
end
for i = 1, 24 do
	VK["F" .. i] = 0x6F + i
end

-- The game's actions switched off while the MODS wheel is open (and briefly
-- after), the same list VISE's own menu kit blocks, plus the game's wheel.
local BLOCK: { number } = {
	0xAC4BD4F1, -- wheel menu
	0x4CF871D0, -- phone
	0x0F39B3D4, -- radar mode
	0x972F8D1E, -- character wheel
	0x580C4473, -- HUD special
	0xD9D0E1C0, -- jump
	0x8FFC75D6, -- sprint
	0xCEFD9220, -- enter vehicle
	0x07CE1E61, -- attack
	0xF84FA74F, -- aim
	0xB2F377E8, -- melee
	0xE30CD707, -- reload
	0xDE794E3E, -- cover
	0xDB096B85, -- duck
	0x06052D11, -- dive
	0x7DCA9C75, -- talk
	0xB73BCA77, -- context
	0xF19BE385, -- context secondary
	0x9469BE68, -- draw weapon
	0xCEE12B50, -- special ability
	0xD0842EDF, -- next weapon
	0xF78D7337, -- previous weapon
	0x7F8D09B8, -- next camera
	0x9959A6F0, -- look behind
	0xF6BB7378, 0x424BD2D2, -- interact
	0xFEFAB9B4, -- vehicle exit
	0x63A0D258, -- horn
	0x65D24C98, -- handbrake
	0x22E0F7E7, 0x9785CE13, -- radio
	0x889A626F, -- vehicle weapon
}
-- While L1 is held the open button must not also do its own job in the game.
local BLOCK_WITH_L1: { number } = { 0x9959A6F0, 0x7F8D09B8 } -- look behind, next camera

local function call(name: string, sig: string, ...: any): (boolean, any, any, any)
	return pcall(vise.native.call :: any, name, sig, ...)
end

local function valid(h: any): boolean
	return h ~= nil and vise.native.handle_valid(h)
end

local function log(text: string)
	vise.log("mod_wheel: " .. text)
end

-- Checked keys for each action, once; bad names are logged and the action dropped.
type Action = { id: string, label: string, mod: string, vks: { number }, when: string, icon: string, event: string? }
local actions: { Action } = {}
do
	local whens = { foot = true, home = true, away = true, vehicle = true, any = true }
	for _, a in ipairs(ACTIONS) do
		local raw = a :: any
		if raw.on ~= false then
			local vks = {}
			local ok = type(raw.keys) == "table" and (#raw.keys >= 1 or type(raw.event) == "string") and #raw.keys <= 4
			if ok then
				for _, k in ipairs(raw.keys) do
					local code = VK[string.upper(tostring(k))]
					if code == nil then
						ok = false
						break
					end
					table.insert(vks, code)
				end
			end
			local when = if type(raw.when) == "string" then raw.when else "any"
			if not ok or not whens[when] then
				log("skipped '" .. tostring(raw.label) .. "': unknown key or 'when'")
			else
				local id = string.lower((string.gsub(tostring(raw.mod or "") .. "_" .. tostring(raw.label), "[^%w]+", "_")))
				table.insert(actions, {
					id = id, label = tostring(raw.label), mod = tostring(raw.mod or ""), vks = vks, when = when,
					icon = if type(raw.icon) == "string" then raw.icon else "",
					event = if type(raw.event) == "string" then raw.event else nil,
				})
			end
		end
	end
end

-- Owned Homestead homes, from mod-wheel.asi: { {x,y,z, x,y,z, ...}, ... }
local homes: { { number } } = {}
local homes_known = false
local helper_seen = false

vise.events.on("mod_wheel.homes", function(payload: any)
	helper_seen = true
	homes_known = true
	local list = {}
	if type(payload) == "table" and type(payload.homes) == "table" then
		for _, h in ipairs(payload.homes) do
			if type(h) == "table" and type(h.p) == "table" and #h.p >= 3 then
				local pts = {}
				for _, v in ipairs(h.p) do
					if type(v) == "number" then
						table.insert(pts, v)
					end
				end
				table.insert(list, pts)
			end
		end
	end
	homes = list
	log(string.format("%d owned Homestead home(s) known", #list))
end)

local function in_owned_home(x: number, y: number, z: number): boolean
	local r2 = SETTINGS.home_radius * SETTINGS.home_radius
	for _, pts in ipairs(homes) do
		for i = 1, #pts - 2, 3 do
			local dx, dy, dz = pts[i] - x, pts[i + 1] - y, pts[i + 2] - z
			if dx * dx + dy * dy <= r2 and math.abs(dz) <= SETTINGS.home_height then
				return true
			end
		end
	end
	return false
end

-- vise-skate says when the board is out ("skate.state" {on = true/false}): it then
-- draws its own wheel on L1, so this one stays shut.
local skating = false
vise.events.on("skate.state", function(payload: any)
	skating = type(payload) == "table" and payload.on == true
end)

-- Where the player is, refreshed 4 times a second.
local where = { ok = false, foot = false, vehicle = false, home = false }
local function look_around()
	where.ok = false
	local ok_me, me = call("PLAYER::PLAYER_PED_ID", "->h")
	if not ok_me or not valid(me) then
		return
	end
	local ok_dead, dead = call("ENTITY::IS_ENTITY_DEAD", "h->b", me)
	if ok_dead and dead == true then
		return
	end
	-- (Not PLAYER::IS_PLAYER_CONTROL_ON: on 1.0.2.1 it answers "is this interaction valid"
	-- and is always false for the player id, which kept 0.1.0 from ever opening.)
	local ok_f, faded = call("CAM::IS_SCREEN_FADED_OUT", "->b")
	if ok_f and faded == true then
		return
	end
	local ok_v, in_car = call("PED::IS_PED_IN_ANY_VEHICLE", "h,b->b", me, false)
	where.vehicle = ok_v and in_car == true
	where.foot = not where.vehicle
	where.home = false
	if where.foot and #homes > 0 then
		local ok_p, x, y, z = call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", me, true)
		if ok_p and type(x) == "number" then
			where.home = in_owned_home(x, y, z)
		end
	end
	where.ok = true
end

local function fits(a: Action): boolean
	if a.when == "any" then
		return true
	elseif a.when == "foot" then
		return where.foot
	elseif a.when == "home" then
		return where.foot and where.home
	elseif a.when == "away" then
		return where.foot and not where.home
	elseif a.when == "vehicle" then
		return where.vehicle
	end
	return false
end

-- Wheel state (written on tick, read when drawing).
local open = false
local shown: { Action } = {}
local pick = 0 -- index into shown, 0 = none
local block_until = 0.0
local since_look = 1.0
local since_hello = 100.0
local hellos = 0

local function close()
	open = false
	pick = 0
	block_until = vise.time.clock() + 0.4
end

local function use(a: Action)
	if a.event ~= nil then
		vise.events.emit(a.event :: string, {})
		log(string.format("use '%s' (%s), event %s", a.label, a.mod, a.event :: string))
		return
	end
	vise.events.emit("mod_wheel.press", { vk = a.vks, hold = SETTINGS.hold_ms })
	log(string.format("use '%s' (%s), %d key(s)%s", a.label, a.mod, #a.vks,
		if helper_seen then "" else "; mod-wheel.asi has not answered yet"))
end

-- MODS tab (mods-tab.asi) -----------------------------------------------

-- Icon picture keys by icon name ("0x..." strings from vise.gameui.picture_load).
local icon_keys: { [string]: string } = {}
local icons_tried = false
local function load_icons()
	icons_tried = true
	if not SETTINGS.icons then
		return
	end
	local g = (vise :: any).gameui
	if type(g) ~= "table" or type(g.picture_load) ~= "function" then
		log("icons: vise.gameui.picture_load is not in this VISE; the tab uses a stock icon")
		return
	end
	local loaded, failed = 0, 0
	for _, a in ipairs(actions) do
		if a.icon ~= "" and icon_keys[a.icon] == nil then
			local ok, key, why = pcall(g.picture_load, "mod_wheel/icons/" .. a.icon .. ".png", "mod_wheel_" .. a.icon)
			if ok and type(key) == "string" then
				icon_keys[a.icon] = key
				loaded += 1
			else
				icon_keys[a.icon] = ""
				failed += 1
				log("icons: " .. a.icon .. ".png not loaded: " .. tostring(if ok then why else key))
			end
		end
	end
	log(string.format("icons: %d loaded, %d failed", loaded, failed))
end

-- Entries other plugins offer while they make sense (the Skate mod's markers while you ride):
-- event "mod_wheel.extra" {owner, items = {{id, label, mod, icon}, ...}}, sent again every few
-- seconds and empty when over. They come first; a pick goes back as "mod_wheel.extra_pick" {id}.
type Extra = { id: string, label: string, mod: string, icon: string }
local extras: { [string]: { items: { Extra }, at: number } } = {}
vise.events.on("mod_wheel.extra", function(payload: any)
	if type(payload) ~= "table" or type(payload.owner) ~= "string" then
		return
	end
	local items: { Extra } = {}
	if type(payload.items) == "table" then
		for _, it in ipairs(payload.items) do
			if type(it) == "table" and type(it.id) == "string" and type(it.label) == "string" and #items < 8 then
				table.insert(items, { id = it.id, label = it.label, mod = tostring(it.mod or ""), icon = tostring(it.icon or "") })
			end
		end
	end
	extras[payload.owner] = if #items > 0 then { items = items, at = vise.time.clock() } else (nil :: any)
end)

local function extra_items(): { Extra }
	local owners = {}
	for owner, e in pairs(extras) do
		if vise.time.clock() - e.at > 15 then
			extras[owner] = nil :: any -- its plugin is gone
		else
			table.insert(owners, owner)
		end
	end
	table.sort(owners)
	local out: { Extra } = {}
	for _, owner in ipairs(owners) do
		for _, it in ipairs(extras[owner].items) do
			table.insert(out, it)
		end
	end
	return out
end

local tab_sent = ""
local since_tab = 100.0
local function feed_tab(dt: number)
	since_tab += dt
	local list: { Extra } = {}
	if where.ok then
		for _, it in ipairs(extra_items()) do
			if #list < 8 then
				table.insert(list, it)
			end
		end
		for _, a in ipairs(actions) do
			if fits(a) and #list < 8 then
				table.insert(list, { id = a.id, label = a.label, mod = a.mod, icon = icon_keys[a.icon] or "" })
			end
		end
	end
	local sig = ""
	for _, a in ipairs(list) do
		sig ..= a.id .. ";"
	end
	-- Send on change, and every 5 s in case mods-tab.asi started after this script.
	if sig == tab_sent and since_tab < 5 then
		return
	end
	local items = {}
	for _, a in ipairs(list) do
		table.insert(items, { id = a.id, label = a.label, mod = a.mod, icon = a.icon })
	end
	vise.events.emit("mod_wheel.tab", { items = items })
	if sig ~= tab_sent then
		log(string.format("tab: %d entr%s (%s%s)", #list, if #list == 1 then "y" else "ies",
			if not where.ok then "not playable" elseif where.vehicle then "in a vehicle" else "on foot",
			if where.home then ", in an owned home" else ""))
	end
	tab_sent = sig
	since_tab = 0
end

-- Tell mods-tab.asi when a stick is pushed while L1 is held: then closing the wheel on the
-- entry that was focused by default counts as a real pick.
local stick_on = false
local function feed_stick(l1: boolean)
	local on = false
	if l1 then
		local lx, ly = vise.input.pad_axis("LX"), vise.input.pad_axis("LY")
		local rx, ry = vise.input.pad_axis("RX"), vise.input.pad_axis("RY")
		on = lx * lx + ly * ly > 0.25 or rx * rx + ry * ry > 0.25
	end
	if on ~= stick_on then
		stick_on = on
		vise.events.emit("mod_wheel.stick", { on = on })
	end
end

local pending: Action? = nil
local pending_at = 0.0
vise.events.on("mod_wheel.tab_pick", function(payload: any)
	if type(payload) ~= "table" then
		return
	end
	local id = tostring(payload.id or "")
	for _, a in ipairs(actions) do
		if a.id == id then
			-- Press a moment later, once the game's wheel has closed.
			pending = a
			pending_at = vise.time.clock() + 0.12
			log(string.format("tab pick: '%s' (slot %s)", a.label, tostring(payload.slot)))
			return
		end
	end
	for _, it in ipairs(extra_items()) do
		if it.id == id then
			vise.events.emit("mod_wheel.extra_pick", { id = id })
			log(string.format("tab pick: '%s' (%s)", it.label, it.mod))
			return
		end
	end
	log("tab pick for an unknown entry: " .. id)
end)

local function block(list: { number })
	for _, h in ipairs(list) do
		call("PAD::DISABLE_CONTROL_ACTION", "i32,u32,b->", 0, h, false)
	end
end

vise.on_tick(function(dt: number)
	if not vise.native.available() then
		return
	end

	-- Ask the helper for the homes until it answers (every 5 s, 12 tries), then hourly.
	since_hello += dt
	if (not homes_known and since_hello > 5 and hellos < 12) or since_hello > 3600 then
		since_hello = 0
		hellos += 1
		vise.events.emit("mod_wheel.hello", { v = 1 })
		if hellos == 12 and not homes_known then
			log("mod-wheel.asi did not answer: is it in plugins? The wheel opens, but picks do nothing")
		end
	end

	since_look += dt
	if since_look >= 0.25 or open then
		since_look = 0
		look_around()
		if not icons_tried then
			load_icons()
		end
		feed_tab(0.25)
	end

	local l1 = vise.input.pad_is_down("LB")
	feed_stick(l1)

	if pending ~= nil and vise.time.clock() >= pending_at then
		local a = pending :: Action
		pending = nil
		use(a)
	end

	if not SETTINGS.overlay_wheel then
		return
	end
	if l1 then
		block(BLOCK_WITH_L1)
	end

	if not open then
		if l1 and where.ok and not skating and vise.input.pad_just_pressed(SETTINGS.open_button :: any) then
			shown = {}
			for _, a in ipairs(actions) do
				if fits(a) then
					table.insert(shown, a)
				end
			end
			open = true
			pick = 0
			log(string.format("open: %d action(s) here (%s%s)", #shown,
				if where.vehicle then "in a vehicle" else "on foot", if where.home then ", in an owned home" else ""))
		end
		if vise.time.clock() < block_until then
			block(BLOCK)
		end
		return
	end

	block(BLOCK)
	if not where.ok or skating then
		close()
		return
	end

	local rx, ry = vise.input.pad_axis("RX"), vise.input.pad_axis("RY")
	local n = #shown
	if n > 0 and rx * rx + ry * ry > 0.45 * 0.45 then
		-- 0 = straight up, clockwise, slot 1 at the top.
		local angle = math.atan2(rx, ry)
		if angle < 0 then
			angle += 2 * math.pi
		end
		local step = 2 * math.pi / n
		pick = (math.floor((angle + step / 2) / step) % n) + 1
	end

	if vise.input.pad_just_pressed(SETTINGS.close_button :: any) then
		close()
		return
	end
	if vise.input.pad_just_pressed(SETTINGS.use_button :: any) or not l1 then
		local a = if pick > 0 then shown[pick] else nil
		close()
		if a then
			use(a)
		end
		return
	end
end)

-- Drawing ------------------------------------------------------------------

local function text(x: number, y: number, s: string, px: number, a: number, weight: number)
	local ui = vise.ui :: any
	if type(ui.draw_text_px) == "function" then
		ui.draw_text_px(x + px * 0.06, y + px * 0.06, s, px, 0, 0, 0, 0.7 * a, weight, 1)
		if ui.draw_text_px(x, y, s, px, 1, 1, 1, a, weight, 1) ~= false then
			return
		end
	end
	-- Older overlay: default font, centred by measuring.
	local w = vise.ui.measure_text(s)
	vise.ui.draw_text(x - w / 2, y, s, 1, 1, 1, a)
end

vise.ui.on_hud(function()
	if not open or not SETTINGS.overlay_wheel then
		return
	end
	local sw, sh = vise.ui.viewport_size()
	if sw <= 0 or sh <= 0 then
		return
	end
	local k = sh / 1080 * SETTINGS.size
	local cx, cy = sw / 2, sh / 2
	local ring = 250 * k
	local tile = 132 * k

	-- Shade over the game, and the wheel's disc.
	vise.ui.draw_rect(0, 0, sw, sh, 0, 0, 0, 0.35)
	vise.ui.draw_rect(cx - ring - tile * 0.75, cy - ring - tile * 0.75, 2 * (ring + tile * 0.75), 2 * (ring + tile * 0.75),
		0.04, 0.04, 0.06, 0.72, ring + tile * 0.75)
	vise.ui.draw_rect_outline(cx - ring - tile * 0.75, cy - ring - tile * 0.75, 2 * (ring + tile * 0.75), 2 * (ring + tile * 0.75),
		1, 1, 1, 0.18, ring + tile * 0.75, 2 * k)

	local n = #shown
	if n == 0 then
		text(cx, cy - 34 * k, "MODS", 40 * k, 1, 2)
		text(cx, cy + 16 * k, "Nothing to do here", 24 * k, 0.8, 0)
		return
	end

	for i, a in ipairs(shown) do
		local ang = (i - 1) * 2 * math.pi / n
		local x = cx + math.sin(ang) * ring
		local y = cy - math.cos(ang) * ring
		local hot = i == pick
		local half = tile / 2 * (if hot then 1.12 else 1)
		if hot then
			vise.ui.draw_rect(x - half, y - half, 2 * half, 2 * half, 0.93, 0.29, 0.54, 0.95, half)
		else
			vise.ui.draw_rect(x - half, y - half, 2 * half, 2 * half, 0.13, 0.13, 0.17, 0.92, half)
		end
		vise.ui.draw_rect_outline(x - half, y - half, 2 * half, 2 * half, 1, 1, 1, if hot then 0.9 else 0.35, half, 2 * k)
		-- First letters of the mod as the tile's mark.
		local mark = string.upper(string.sub(a.mod, 1, 1))
		local second = string.match(a.mod, "%s(%a)")
		if second then
			mark ..= string.upper(second)
		end
		text(x, y - 22 * k, mark, 40 * k, 1, 2)
	end

	-- The highlighted action's name in the middle, like the game's wheel.
	local a = if pick > 0 then shown[pick] else nil
	text(cx, cy - 58 * k, "MODS", 26 * k, 0.75, 2)
	if a then
		text(cx, cy - 18 * k, a.label, 32 * k, 1, 2)
		text(cx, cy + 22 * k, a.mod, 22 * k, 0.75, 0)
	else
		text(cx, cy - 10 * k, "Point with the right stick", 22 * k, 0.8, 0)
	end
	text(cx, cy + 62 * k, "Release L1 to use  ·  Circle to close", 18 * k, 0.65, 0)
end)

vise.on_unload(function()
	open = false
end)

log(string.format("0.3.1 loaded: %d action(s) on; MODS tab in the L1 wheel%s", #actions,
	if SETTINGS.overlay_wheel then "; old wheel on L1 + " .. SETTINGS.open_button else ""))
