-- Runs mod/scripts/audiobooks.luau against a stand-in for VISE. tools/check.ps1 puts the script where the marker line is.
-- Must end "N passed, 0 failed".
local passed, failed = 0, 0
local function check(what: string, ok: boolean)
	if ok then passed += 1 else failed += 1; print("FAILED " .. what) end
end

local OURS = 0x5ABB00C5
local world = { loading = true, faded = false, ped = nil :: string?, wheel = { 1, 2, 3 }, tuned = 0, paused = false, radio = false, car = false, phones = false, far = 0, car_station = 0 }
local on, sent, lines, names = {} :: any, {} :: any, {} :: any, {} :: any
local tick: any = nil
local unload: any = nil
local answers: any = {
	["DLC::GET_IS_LOADING_SCREEN_ACTIVE"] = function() return world.loading end,
	["CAMERA::IS_SCREEN_FADED_OUT"] = function() return world.faded end,
	["PLAYER::PLAYER_PED_ID"] = function() return world.ped end,
	["ENTITY::DOES_ENTITY_EXIST"] = function(h) return h == "me" or h == "car" end,
	["AUDIO::GET_NUM_UNLOCKED_RADIO_STATIONS"] = function() return #world.wheel end,
	["AUDIO::GET_RADIO_STATION_NAME"] = function(i) return world.wheel[i + 1] end,
	["MISC::_GET_PAUSE_STATE_FLAGS"] = function() return world.paused end,
	["PED::GET_VEHICLE_PED_IS_USING"] = function() return if world.car then "car" else nil end,
	["AUDIO::_GET_ENTITY_RADIO_IS_ON"] = function(h) return h == "car" and world.radio end,
	["PED::IS_PED_IN_ANY_VEHICLE"] = function(h) return h == "me" and world.car end,
	["AUDIO::_GET_LOCAL_PLAYER_RADIO_IS_ON"] = function() return world.phones end,
	["AUDIO::_GET_ENTITY_RADIO_STATION"] = function(h) return if h == "car" then world.car_station else 0 end,
	["ENTITY::GET_ENTITY_COORDS"] = function(h) return if h == "car" then 100 + world.far else 100, 50, 7 end,
	["AUDIO::_GET_PLAYER_RADIO_STATION_HASH"] = function() return world.tuned end,
}
local gain = -1
local asked_for: any = nil
local held, pressed, blocked = {} :: any, {} :: any, 0
answers["PAD::DISABLE_CONTROL_ACTION"] = function() blocked += 1 end
local shown, hud, hints_right = nil :: any, nil :: any, 0 -- the hints of the last tick
local shapes, pad_type = {} :: any, "none" -- what was drawn round them then, and the controller VISE sees
local backend = "game"
local function shape(what: string) return function(...) table.insert(shapes, { what, ... }) end end
local keys, focused, drawn, scale = {} :: any, nil :: any, {} :: any, 1 -- the list: the kit's buttons, what has them, the rows of the last tick, the game's time
answers["MISC::SET_TIME_SCALE"] = function(s) scale = s end
local kit_text: any = nil
local require: any = function() return { focus = function(f) focused = f; f:_opened() end, unfocus = function(f) focused = nil; f:_closed() end, world_dim = function() return false end,
	input = { pressed = function(a) return keys[a] == true end },
	parts = { pause_row = function(r, _, chosen) table.insert(drawn, (if chosen then ">" else "") .. r.label .. "|" .. (r.badge or "")) end, highlight = function() end, scrollbar = function() end, hints = function(l) shown = l end },
	hud = function(f) hud = f end, hints = function(l, right) shown, hints_right = l, right end,
	look = { u = function(n) return n end, colors = {}, pause = { panel_w = 600, title_x = 40, title_cap = 20, bar_w = 500, bar_h = 40, bar_x = 30, max_rows = function() return 10 end, row_mid = function(n) return n * 50 end, bar_y = function(n) return n * 50 - 20 end },
		hints = { cap = 17, button = 30, button_top = 985, right = 39, word_gap = 10, pair_gap = 20, tracking = 1 } },
	draw = { backend = function() return backend end, height = function() return 1080 end, rect = function() end, text = function(t, ...) kit_text = t; table.insert(shapes, { "text", t, ... }) end, shape = shape("shape"), frame = shape("frame"), width = function() return 1920 end, cap_size = function() return 24 end, button_size = function() return 30, 30 end, measure = function(s) return 10 * #s end },
	 tick = function()
		shown = nil
		table.clear(shapes)
		hud()
		if focused then
			if not focused:update(0.05) then local f = focused; focused = nil; f:_closed(); return end
			table.clear(drawn)
			focused:draw(true)
		end
	end } end
local vise: any = {
	joaat = function(s) return #s end,
	input = { pad_type = function() return pad_type end, pad_is_down = function(b) return held[b] == true end, is_key_down = function(k) return held[k] == true end },
	log = function(s) table.insert(lines, s) end,
	on_tick = function(f) tick = f end,
	on_unload = function(f) unload = f end,
	events = { on = function(name, f) on[name] = f end, emit = function(name, p) if name == "abvi.play" then gain = p.gain end if string.find(name, "abvi.button.", 1, true) then table.insert(pressed, string.sub(name, 13)) end if name == "abvi.list" or name == "abvi.pick" then asked_for = p end sent[name] = (sent[name] or 0) + 1 end },
	native = { call = function(name, _, ...) return answers[name](...) end, handle_valid = function(h) return h ~= nil end },
	gameui = { text_set = function(hash, text) names[hash] = text; return true end },
}
local function run(seconds: number) for _ = 1, seconds * 20 do tick(0.05) end end
local function logged(what: string): boolean
	for _, l in lines do if string.find(l, what, 1, true) then return true end end
	return false
end

do
--SCRIPT--
end

run(1)
check("says hello", sent["abvi.hello"] == 1)
on["abvi.ready"]({ version = "0.1.0", station = OURS })
run(20)
check("not while loading", sent["abvi.station"] == nil)
world.loading, world.ped = false, "me"
run(3)
world.faded = true -- a black screen starts the count again
run(1)
world.faded = false
run(3)
check("not before it has settled", sent["abvi.station"] == nil)
run(4)
check("then once, by itself", sent["abvi.station"] == 1 and names[OURS] == "Audiobooks VI")
run(20)
check("and only once", sent["abvi.station"] == 1)

local function plays(): boolean -- in the next second
	local before = sent["abvi.play"] or 0
	run(1)
	return (sent["abvi.play"] or 0) - before >= 3
end
world.radio, world.car, world.tuned = true, true, 1
check("another station: nothing plays", not plays())
world.tuned = OURS
check("tuned in: plays", plays() and logged("tuned in"))
check("without a hold before it", sent["abvi.hold"] == nil)
world.radio = false -- the radio drops out for one look
tick(0.25)
world.radio = true
run(1)
check("a short gap doesn't stop it", sent["abvi.hold"] == nil and plays())
for _, case in { { "paused", "paused", true }, { "out of the car", "car", false }, { "radio off", "radio", false }, { "tuned away", "tuned", 1 }, { "loading", "loading", true } } :: { any } do
	local was, holds = (world :: any)[case[2]], sent["abvi.hold"] or 0;
	(world :: any)[case[2]] = case[3]
	run(1)
	check(case[1] .. ": holds, once", sent["abvi.hold"] == holds + 1 and not plays() and sent["abvi.hold"] == holds + 1);
	(world :: any)[case[2]] = was
	check(case[1] .. " over: plays again", plays())
end
-- Out of the car: by itself it goes silent; left running it plays on, quieter with distance; headphones play anywhere
check("in the car: full", gain == 1)
world.car, world.radio = false, false
run(1)
check("got out, the car went off: waits", not plays())
world.radio, world.car_station, world.far = true, OURS, 2
check("left running: plays on, quieter", plays() and gain == 0.7)
world.far = 16.5
check("further away: quieter still", plays() and gain > 0.1 and gain < 0.25)
world.far = 31
run(1)
check("out of earshot: waits", not plays() and logged("too far from the car"))
world.far, world.tuned = 2, 0 -- the player's own radio says nothing then
check("the car's own station counts", plays())
world.car_station = 1
run(1)
check("the car on another station: waits", not plays())
world.phones, world.tuned, world.far = true, OURS, 500
check("headphones: plays, full", plays() and gain == 1)
world.tuned = 1
run(1)
check("headphones on another station: waits", not plays())
world.phones, world.tuned, world.car = false, OURS, true
check("back in the car: full", plays() and gain == 1)
on["abvi.lines"]({ song = "Chapter 1", artist = "", song_key = 77, artist_key = 78 })
check("the wheel's lines wait for a tick", names[77] == nil)
run(1)
check("then are set, and said once", names[77] == "Chapter 1" and names[78] == " " and sent["abvi.lines_set"] == 1)
local function hold(b: any, seconds: number): string -- what came of it
	pressed = {}
	held[b] = true
	run(seconds)
	held[b] = nil
	run(0.1)
	return table.concat(pressed, " ")
end
check("no buttons without the wheel", hold("Y", 0.1) == "" and hold("DPAD_UP", 1) == "" and blocked == 0)
held.Y = true -- held when the wheel opens
on["abvi.wheel"]({ open = true })
run(1)
held.Y = nil
run(0.1)
check("held before the wheel: not a press", #pressed == 0 and blocked > 0)
check("taps", hold("X", 0.1) == "left" and hold("B", 0.1) == "right" and hold("DPAD_UP", 0.1) == "up" and hold("DPAD_DOWN", 0.1) == "down")
check("keys", hold(0x26, 0.1) == "up" and hold(0xBC, 0.1) == "left")
check("long ones, on and on", hold("X", 0.6) == "left_long" and hold("B", 2) == "right_long right_long right_long")
local function hinted(what: string): boolean
	run(0.1)
	for _, h in shown or {} do if string.find(h[2], what, 1, true) then return true end end
	return false
end
check("hints on the wheel", hinted("Speed") and hinted("5 min") and hinted("Books") and not hinted("Author"))
on["abvi.lines"]({ song = "A", artist = "B", song_key = 79, artist_key = 80, browsing = true, chapters = true })
run(0.1)
check("in the middle", hints_right == 960 + (5 * 40 + 4 * 20 + 10 * #"BOOKAUTHORPLAY") / 2)
check("others in browsing", hinted("Author") and hinted("Play") and not hinted("Speed"))
on["abvi.lines"]({ song = "A", artist = "B", song_key = 79, artist_key = 80, browsing = false, chapters = true })
check("a book with chapters", hinted("chapter") and not hinted("5 min"))
local function names_shown(): string -- the buttons in the hints
	run(0.1)
	local t = {}
	for _, h in shown or {} do table.insert(t, h[1]) end
	return table.concat(t, " ")
end
local function drawn_as(what: string): any -- the first of that kind
	for _, s in shapes do if s[1] == what then return s end end
	return nil
end
local function marks(): string -- everything drawn, in turn
	local t = {}
	for _, s in shapes do table.insert(t, if s[1] == "shape" or s[1] == "text" then s[2] else s[1]) end
	return table.concat(t, " ")
end
local XBOX, PLAYSTATION = "btn_dpad_up btn_dpad_down btn_x btn_b btn_y", "btn_dpad_up btn_dpad_down ps_square ps_circle ps_triangle"
check("an Xbox's buttons, and nothing of ours", names_shown() == XBOX and #shapes == 0)
for _, case in { { "dualsense", PLAYSTATION }, { "dualshock", PLAYSTATION }, { "xbox", XBOX }, { "nintendo", XBOX }, { "generic", XBOX }, { "none", XBOX } } do
	pad_type = case[1]
	check("by itself: " .. case[1], names_shown() == case[2])
end
on["abvi.ready"]({ version = "0.1.0", station = OURS, buttons = "playstation" })
check("PlayStation as set, whatever VISE sees", names_shown() == PLAYSTATION and hints_right == 960 + (5 * 40 + 4 * 20 + 10 * #"SPEED30 SEC / HOLD: CHAPTERBOOKS") / 2)
check("a triangle, a circle and a square", marks() == "circle circle tri_down tri_down circle circle circle circle circle circle frame")
do -- each in the room the kit kept for it: the last one ends at the right edge, the one before is a word and the gaps further left
	local first, square = shapes[1], drawn_as("frame")
	check("the triangle points up", drawn_as("shape") ~= nil and shapes[3][2] == "tri_down" and shapes[3][8] == 180 and shapes[4][8] == 180)
	check("the triangle at the right end", first[2] == "circle" and first[3] == hints_right - 30 and first[4] == 985 and first[5] == 30)
	check("the square in its place", math.abs(square[2] + square[4] / 2 - (hints_right - 15 - (30 + 10 + 10 * #"BOOKS" + 20) - (30 + 10 + 20))) < 0.01 and math.abs(square[3] + square[5] / 2 - 1000) < 0.01)
end
backend = "overlay"
check("not on the overlay, which has no shapes", names_shown() == XBOX and #shapes == 0)
backend = "game"
pad_type = "dualsense"
on["abvi.ready"]({ version = "0.1.0", station = OURS, buttons = "xbox" })
check("Xbox as set, too", names_shown() == XBOX and #shapes == 0)
check("up repeats", #string.split(hold("DPAD_UP", 1), " ") >= 5)
do -- the list
	local function key(name: string) keys[name] = true; run(0.05); keys[name] = nil; run(0.05) end
	local function rows(from: number, to: number): string
		local t = {}
		for i = from, to do table.insert(t, "Book " .. i .. "\t" .. (if i == 3 then "Current" else "")) end
		return table.concat(t, "\n") .. "\n"
	end
	check("Y opens the list, and isn't a press", hold("Y", 0.1) == "" and focused ~= nil and asked_for.author == -1)
	check("time is slow", scale == 0.1)
	on["abvi.wheel"]({ open = false }) -- D-pad left let go
	run(1)
	check("and stays, without the wheel", focused ~= nil and scale == 0.1)
	check("the wheel's buttons are off, and kept from the game", hold("DPAD_UP", 1) == "" and blocked > 0)
	on["abvi.page"]({ asked = asked_for.asked - 1, author = -1, at = 0, title = "Old", part = 1, of = 1, rows = "Old\t1\n" })
	run(0.1)
	check("an old answer doesn't count", #drawn == 0)
	on["abvi.page"]({ asked = asked_for.asked, author = -1, at = 1, title = "Audiobooks", part = 1, of = 1, rows = "Ada\t2\nBoris\t40\n" })
	run(0.1)
	check("the authors, at the current one", drawn[1] == "Ada|2" and drawn[2] == ">Boris|40")
	key("accept")
	check("into an author", asked_for.author == 1)
	on["abvi.page"]({ asked = asked_for.asked, author = 1, at = 2, title = "Boris", part = 1, of = 2, rows = rows(1, 25) })
	on["abvi.page"]({ asked = asked_for.asked, author = 1, at = 2, title = "Boris", part = 2, of = 2, rows = rows(26, 40) })
	run(0.1)
	check("the books, only those in view", #drawn == 10 and drawn[3] == ">Book 3|Current" and kit_text == "BORIS")
	on["abvi.ready"]({ version = "0.1.0", station = OURS, buttons = "playstation" })
	check("its hints: PlayStation's too, at the kit's own place", names_shown() == "ps_l1 ps_r1 ps_cross ps_circle" and hints_right == nil and drawn_as("shape")[3] == 1920 - 39 - 30)
	check("a circle, a cross, R1 and L1", marks() == "BORIS circle circle circle circle circle circle chevron_right chevron_left chevron_right chevron_left circle circle circle circle R1 circle circle circle circle L1")
	on["abvi.ready"]({ version = "0.1.0", station = OURS, buttons = "xbox" })
	key("tab_right"); key("down")
	check("a page and one down", drawn[10] == ">Book 14|")
	key("tab_right"); key("tab_right"); key("tab_right")
	check("not past the end", drawn[10] == ">Book 40|")
	key("down")
	check("round to the start", drawn[1] == ">Book 1|")
	key("back")
	check("back to the authors, where it was", drawn[2] == ">Boris|40")
	key("back")
	check("back again closes it, time as it was", focused == nil and scale == 1)
	run(1)
	check("and the game has its buttons back", hold("X", 0.1) == "")
	blocked = 0
	on["abvi.wheel"]({ open = true })
	run(0.2)
	hold("Y", 0.1)
	on["abvi.page"]({ asked = asked_for.asked, author = -1, at = 0, title = "Audiobooks", part = 1, of = 1, rows = "Ada\t2\n" })
	check("one author: straight to the books", asked_for.author == 0)
	on["abvi.page"]({ asked = asked_for.asked, author = 0, at = 0, title = "Ada", part = 1, of = 1, rows = rows(1, 2) })
	run(0.1)
	key("down"); key("accept")
	check("picked, and closed", asked_for.author == 0 and asked_for.book == 1 and focused == nil and scale == 1)
	hold("Y", 0.1)
	world.paused = true
	run(0.5)
	check("the pause menu closes it", focused == nil and scale == 1)
	world.paused = false
	run(0.5)
	hold("Y", 0.1)
	run(0.1)
	unload()
	check("gone with it open: time as it was", scale == 1)
	focused:_closed()
	focused = nil
	run(0.5)
end
held.X = true
run(0.1)
on["abvi.wheel"]({ open = false })
blocked = 0
run(1)
check("kept from the game until let go", blocked > 0)
check("no hints without the wheel", shown == nil)
held.Y, held.X = nil, nil
run(0.1)
blocked = 0
run(1)
check("then the game has them back", blocked == 0 and hold("X", 0.1) == "")
world.tuned = 1
run(1)
check("tuned away", logged("tuned away"))
check("says why it waits", logged("waits: paused") and logged("waits: not in a car") and logged("waits: the radio is off"))

world.loading = true
local stations = sent["abvi.station"]
table.insert(world.wheel, OURS) -- a swapped plugin finds it there: no waiting
on["abvi.ready"]({ version = "0.1.0", station = OURS })
run(1)
check("picked up again after a hotload", sent["abvi.station"] == stations + 1)

print(string.format("%d passed, %d failed", passed, failed))
