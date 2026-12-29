-- ==== driver: MODS tab ====
local fails = 0
local function check(cond, what)
	if cond then print("ok   " .. what) else print("FAIL " .. what); fails += 1 end
end
local function step(dt)
	T.now += dt
	T.tick(dt)
	T.prev = table.clone(T.pad)
end
local function last(name)
	local r = nil
	for _, e in ipairs(T.emitted) do if e.name == name then r = e.payload end end
	return r
end
local function count(name)
	local n = 0
	for _, e in ipairs(T.emitted) do if e.name == name then n += 1 end end
	return n
end
local function labels(p)
	local t = {}
	for _, it in ipairs(p.items) do table.insert(t, it.label) end
	return table.concat(t, ",")
end
for i = 1, 4 do step(0.1) end
local tab = last("mod_wheel.tab")
check(tab ~= nil, "sends the tab entries (mod_wheel.tab)")
check(labels(tab) == "Homestead,Street Scene settings,Bank Heist keys,OStimGTA menu",
	"away from home on foot: 4 entries, no Edit home (" .. labels(tab) .. ")")
check(tab.items[1].id == "homestead_homestead" and tab.items[1].mod == "Homestead", "entry has id and mod name")
check(type(tab.items[1].icon) == "string" and string.sub(tab.items[1].icon, 1, 2) == "0x", "icon is a picture key")
local n = count("mod_wheel.tab")
for i = 1, 8 do step(0.25) end
check(count("mod_wheel.tab") == n, "no resend while nothing changes (under 5 s)")
for i = 1, 16 do step(0.25) end
check(count("mod_wheel.tab") > n, "resent every 5 s")
-- in the owned home
T.listeners["mod_wheel.homes"]({ owned = 1, homes = { { name = "10th Ave Apartment", p = { -1001.5, 1070.5, 6.1 } } } })
T.ped_pos = { -998.4, 1075.3, 6.1 }
for i = 1, 2 do step(0.25) end
tab = last("mod_wheel.tab")
check(tab.items[1].label == "Edit home", "in the owned home: Edit home first")
-- in a vehicle
T.in_car = true
for i = 1, 2 do step(0.25) end
tab = last("mod_wheel.tab")
check(labels(tab) == "Street Scene settings", "in a vehicle: only the 'any' entries")
T.in_car = false
-- faded screen: empty
T.faded = true
for i = 1, 2 do step(0.25) end
check(#last("mod_wheel.tab").items == 0, "faded screen: no entries (tab hidden)")
T.faded = false
for i = 1, 2 do step(0.25) end
-- stick events while L1 held
T.pad.LB = true; T.axes.RX = 0.9; step(0.02)
check(last("mod_wheel.stick") and last("mod_wheel.stick").on == true, "stick pushed with L1 held -> stick on")
T.axes.RX = 0; step(0.02)
check(last("mod_wheel.stick").on == false, "stick back -> stick off")
T.axes.LY = -0.8; step(0.02)
check(last("mod_wheel.stick").on == true, "left stick counts too")
T.axes.LY = 0; T.pad.LB = nil; step(0.02)
-- pick from the plugin presses the key a moment later
local before = count("mod_wheel.press")
T.listeners["mod_wheel.tab_pick"]({ slot = 1, id = "homestead_edit_home", label = "Edit home" })
step(0.05)
check(count("mod_wheel.press") == before, "no key before the wheel has closed")
step(0.1)
local p = last("mod_wheel.press")
check(count("mod_wheel.press") == before + 1 and p.vk[1] == 0x48 and p.hold == 120, "tab pick presses H for 120 ms")
T.listeners["mod_wheel.tab_pick"]({ slot = 2, id = "nope" })
step(0.2)
check(count("mod_wheel.press") == before + 1, "unknown entry presses nothing")
-- old overlay wheel is off: L1 + R3 opens nothing
T.pad.LB = true; step(0.02); T.pad.R3 = true; step(0.02); T.pad.R3 = nil; step(0.02)
T.last_text = ""; T.hud()
check((T.last_text or "") == "", "old L1 + R3 wheel stays off")
T.pad.LB = nil; step(0.02)
print(fails == 0 and "ALL PASSED" or ("FAILED " .. fails))
