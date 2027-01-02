# Immersive Mod Wheel

A **MODS** tab in the game's own L1 wheel, for the story mode of **Leonida**. Things that other mods only have on a keyboard key can be picked
with the controller, and each one only shows up where it makes sense.

> **This is vibecoded.** All of the code was written by Claude (Anthropic's AI). MasterRoshiHehe decided what it should do
> and tried it in the game. No human has reviewed it line by line.

> **Not affiliated with the rightful copyright owners.** Unofficial, free fan project. The names and content of Leonida belong
> to their owners, who reserve all rights to them. No game files are included. Offline story mode only.

## How to use it

Hold **L1**, go to ITEMS and press **R1** once more. The MODS tab sits between ITEMS and PETS. Point at an entry and let go of L1.

It comes with entries for these mods. You don't need any of them, so switch off what you don't have (see Settings):

| Entry | Mod | Shows |
|---|---|---|
| Edit home / Homestead | Homestead | in a home you own / elsewhere on foot |
| Street Scene settings | Street Scene | always |
| Bank Heist keys | Bank Heist | on foot |
| Skateboard | [Immersive Skate](https://github.com/MasterRoshiHehe/Immersive-Skate): draws or puts away the board | on foot |
| OStimGTA menu | [Immersive OStim](https://github.com/MasterRoshiHehe/Immersive-OStimLeonida) | on foot |
| Hunger & thirst gauges, Move pickup here, FPS readout, FPS menu | Faim et soif, Rampages, Dynamic FPS | off, you can switch them on |

[Immersive Skate](https://github.com/MasterRoshiHehe/Immersive-Skate) adds its own entries while you ride.

## You need

| What | Version |
|---|---|
| Leonida, Xbox Series version, running on PC through a runtime | **1.0.2.1** |
| [VISE](https://github.com/letilav0/VISE) | made for **1.2.6** (earlier versions played on 1.2.1) |
| A controller | |

It works beside TAMED and its PETS tab.

## Install

1. Close the game.
2. Download the zip from this page's **Releases** and copy its `plugins` and `scripts` folders into your VISE folder (the folder with
   `vise_core.dll` in it).

To remove it, delete `mods-tab.asi`, `mods-tab.ini` and `mod-wheel.asi` from `plugins`, and `mod_wheel.luau` and the `mod_wheel` folder from `scripts`.

## Settings

The entries are a list at the top of `scripts\mod_wheel.luau`, one line each: the text, the mod's name, the key to press, where it shows, and
`on = true` or `false`. Save the file and it reloads at once. You can add lines for other mods the same way. The tab has room for 8 entries at a time.

`plugins\mods-tab.ini` has the tab's name and a few switches.

## For other mods

Your mod can put its own entries in the tab without changing any file of this one. Send an event every few seconds while the entry makes
sense, and listen for the pick:

```lua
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
```

- `id` must be unique, so start it with your mod's name. `label` is the text and `mod` is shown under it.
- `icon` is a picture key from `vise.gameui.picture_load`, or `""` for a standard icon.
- Entries from other mods come first. At most 8 are shown together.
- The same file is in [examples/my_entry.luau](examples/my_entry.luau).

A native plugin can also take over the whole wheel for a while, with tabs of its own. Immersive OStim does that. The events are
`mod_wheel.guest`, `guest_turn`, `guest_focus` and `guest_pick`, described in `mods-tab/src/lib.rs`.

## Good to know

- 0.3.1 is not confirmed in play.
- **State:** the MODS tab, the PETS tab beside it and picking entries work in game. Native plugins adding their own entries is not confirmed yet.
- It looks for fixed places in the game's code, for version 1.0.2.1 only. With another version the tab stays away.
- `logs\mods-tab.log` says what the tab does, `vise.log` has lines with `mod_wheel:`.

## Build and tests

- `mods-tab/`: `cargo build --release --target x86_64-pc-windows-gnu`, then rename `mods_tab.dll` to `mods-tab.asi`.
- `src/mod_wheel_keys.c`: a 64-bit DLL with VISE's `sdk/include`, named `mod-wheel.asi`.
- `tests/luau/run.sh` runs the script against a stand-in for the game. It needs [luau](https://github.com/luau-lang/luau/releases). `tests/rig` and `tests/keys` do the same for the two plugins, under Wine.

## Settings for mods by others

The version is the one it is played with. Others may work too. Close the game before you change an `.ini`.

| Mod | What happens | Settings |
|---|---|---|
| TAMED (0.7.44) | Its PETS tab stays, next to the MODS tab. | `wait_for_tamed_s=150` in `plugins\mods-tab.ini` (as it comes): the tab waits for TAMED at the start |
| Homestead (0.5.3) | Edit home and Homestead in the wheel. | Homestead's menu key must be **H**, or change `keys` in the list |
| Street Scene (1.3.0) | Its settings in the wheel. | Its key must be **Home** |
| Bank Heist (1.1.0) | Its keys in the wheel. | Its key must be **F9** |
| [OStimGTA](https://github.com/charleskleinman/OStimGTA) (6.0.1.2) | Its menu in the wheel. | `NUM*` for Immersive OStim. With the original OStimGTA, change it to `SEMICOLON`. In `OStimGTA.ini`: `gamepadMenuChord=LB+BACK`, so L1 + R1 stays free for the wheel |

## Works together with

- **[Immersive Skate](https://github.com/MasterRoshiHehe/Immersive-Skate)**: The marker buttons and **Skateboard as weapon** are in the MODS tab. Optional.
- **[Immersive OStim](https://github.com/MasterRoshiHehe/Immersive-OStimLeonida)**: OStim mode starts from the MODS tab, and the wheel then shows people, positions and clothes.

## My other Leonida mods

- [Immersive Bodies](https://github.com/MasterRoshiHehe/Immersive-Bodies): CBBE bodies with physics, soft breasts, muscles that grow and body presets
- [Immersive Clothing](https://github.com/MasterRoshiHehe/Immersive-Clothing): keeps clothes out of her body and out of each other
- [Open RaceMenu Port](https://github.com/MasterRoshiHehe/Open-RaceMenu-Port): a character editor and outfit menu
- [More Outfit Slots](https://github.com/MasterRoshiHehe/More-Outfit-Slots): more places to save outfits, on the phone
- [Immersive Keep Outfit](https://github.com/MasterRoshiHehe/Immersive-Keep-Outfit): she keeps her outfit after loading and after missions
- [Immersive Hair Growth](https://github.com/MasterRoshiHehe/Immersive-Hair-Growth): hair that grows with time
- [Immersive Gym Training](https://github.com/MasterRoshiHehe/Immersive-Gym-Training): each exercise trains its own muscles
- [Immersive Needs](https://github.com/MasterRoshiHehe/Immersive-Needs): hunger and thirst
- [Immersive Showers](https://github.com/MasterRoshiHehe/Immersive-Showers): a free camera in the shower, her own spoken lines, and a towel afterwards
- [Immersive Undress](https://github.com/MasterRoshiHehe/Immersive-Undress): clothes off and on in layers from the wheel, with animations
- [Immersive Shop Hours](https://github.com/MasterRoshiHehe/Immersive-Shop-Hours): shops close at night
- [Immersive Skate](https://github.com/MasterRoshiHehe/Immersive-Skate): Skate 3 skateboarding, with the board as a weapon too
- [Immersive OStim](https://github.com/MasterRoshiHehe/Immersive-OStimLeonida): OStimGTA with the game's own look and controls (adults only)

## Credits

- **fxceless**: Lucia Emotes from [bbc-mods](https://github.com/fxceless/bbc-mods) (GPL-3.0). `mods-tab` is a changed version of it.
- **letilav0**: [VISE](https://github.com/letilav0/VISE).
- **MasterRoshiHehe**: idea, decisions and playtesting. **Claude**: code and text.

## Licence

GPL-3.0 or later, see [LICENSE](LICENSE), as Lucia Emotes requires. It covers this mod, not the game.
