-- Fake VISE for offline tests of mod_wheel.luau
local T = { now = 0, pad = {}, prev = {}, axes = { RX = 0, RY = 0, LX = 0, LY = 0 }, ped_pos = { 0, 0, 0 }, in_car = false,
	emitted = {}, listeners = {}, tick = nil, hud = nil, logs = {}, disabled = 0, draws = 0 }
getfenv().T = T
vise = {
	log = function(s) table.insert(T.logs, s) end,
	on_tick = function(f) T.tick = f end,
	on_unload = function(f) end,
	time = { clock = function() return T.now end },
	native = {
		available = function() return true end,
		handle_valid = function(h) return h ~= nil and h ~= 0 end,
		call = function(name, sig, ...)
			if name == "PLAYER::PLAYER_PED_ID" then return 77
			elseif name == "ENTITY::IS_ENTITY_DEAD" then return false
			elseif name == "PLAYER::PLAYER_ID" then return 0
			elseif name == "PLAYER::IS_PLAYER_CONTROL_ON" then return false -- as the live game answers
			elseif name == "CAM::IS_SCREEN_FADED_OUT" then return T.faded == true
			elseif name == "PED::IS_PED_IN_ANY_VEHICLE" then return T.in_car
			elseif name == "ENTITY::GET_ENTITY_COORDS" then return T.ped_pos[1], T.ped_pos[2], T.ped_pos[3]
			elseif name == "PAD::DISABLE_CONTROL_ACTION" then T.disabled += 1; return nil
			end
			error("unexpected native " .. name)
		end,
	},
	input = {
		pad_is_down = function(b) return T.pad[b] == true end,
		pad_just_pressed = function(b) return T.pad[b] == true and not T.prev[b] end,
		pad_axis = function(a) return T.axes[a] or 0 end,
	},
	events = {
		on = function(name, f) T.listeners[name] = f; return 1 end,
		emit = function(name, payload) table.insert(T.emitted, { name = name, payload = payload }); return 0 end,
	},
	gameui = { picture_load = function(path, name) T.pics = (T.pics or 0) + 1; if string.find(path, "vault") then return false, "not_found" end; return string.format("0x%016X", T.pics) end },
	ui = {
		on_hud = function(f) T.hud = f end,
		viewport_size = function() return 1920, 1080 end,
		draw_rect = function(...) T.draws += 1 end,
		draw_rect_outline = function(...) T.draws += 1 end,
		draw_text_px = function(x, y, s, ...) T.draws += 1; T.last_text = (T.last_text or "") .. "|" .. s; return true end,
		measure_text = function(s) return #s * 8 end,
		draw_text = function(...) end,
	},
}
-- ==== script below ====
