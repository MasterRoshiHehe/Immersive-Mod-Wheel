-- Example: an entry of your own in the MODS tab. Copy this into your script and change the names.
local ITEMS = {
	owner = "my_mod",
	items = {
		{ id = "my_mod_lights", label = "Switch the lights", mod = "My Mod", icon = "" },
	},
}

-- Offer it for as long as it makes sense. The wheel forgets it after 15 seconds of silence.
local waited = math.huge
vise.on_tick(function(dt)
	waited += dt
	if waited >= 5 then
		waited = 0
		vise.events.emit("mod_wheel.extra", ITEMS)
	end
end)

-- It was picked.
vise.events.on("mod_wheel.extra_pick", function(pick)
	if type(pick) == "table" and pick.id == "my_mod_lights" then
		vise.log("my_mod: the player picked it in the wheel")
	end
end)

-- To take it away at once, send the same owner with an empty list:
-- vise.events.emit("mod_wheel.extra", { owner = "my_mod", items = {} })
