--!strict
-- Audiobooks VI, the script half: the station, the buttons and what's shown.
-- It finds its plugin, has our station put on the wheel, and says when a book should be heard: tuned in, in a car, not paused. The book list is its own too. The events are listed at the top of plugin/src/game/plugin.cpp.

local VERSION = "0.1.0"
local PLUGIN_WAIT = 10 -- seconds before saying the plugin isn't there
local STATION_NAME = "Audiobooks VI"
local LOOK_EVERY_S = 0.25
local SETTLE_S = 5 -- in the world for this long before the station is added

local waited = 0
local plugin_version: string? = nil
local told = false
local station: number? = nil -- our station's hash, from the plugin
local named, tuned_in = false, false
local look_in, settled = 0.0, 0.0
local listening = false
local new_lines: any = nil
local told_lines = false
local browsing, has_chapters = false, false -- what the buttons do now, for the hints
local buttons = "auto" -- whose buttons the hints show, from the plugin's settings: auto, xbox or playstation
local gone = 0 -- looks in a row without our station in a car

local function log(text: string)
	vise.log("[audiobooks] " .. text)
end

vise.events.on("abvi.ready", function(p: any)
	local v = if type(p) == "table" then tostring(p.version) else "?"
	if type(p) == "table" and type(p.station) == "number" then
		station, named = p.station, false
	end
	if type(p) == "table" and type(p.buttons) == "string" then
		buttons = p.buttons
	end
	if v == plugin_version then
		return
	end
	plugin_version = v
	log("plugin " .. v .. " found" .. (if v == VERSION then "" else "; this script is " .. VERSION .. ": install both again"))
end)

-- The chapter and the book, for the wheel's two small lines. The game draws them, as it does a stock station's song and artist.
vise.events.on("abvi.lines", function(p: any)
	if type(p) ~= "table" or type(p.song_key) ~= "number" or type(p.artist_key) ~= "number" then
		return
	end
	new_lines = p
	browsing, has_chapters = p.browsing == true, p.chapters == true
end)

local function set_lines()
	local p = new_lines
	if p == nil then
		return
	end
	new_lines = nil
	-- a space, as no words at all may count as no text
	local a, why = vise.gameui.text_set(p.song_key, if p.song == "" then " " else p.song)
	local b, why_too = vise.gameui.text_set(p.artist_key, if p.artist == "" then " " else p.artist)
	if a and b then
		vise.events.emit("abvi.lines_set")
	elseif not told_lines then
		told_lines = true
		log("the wheel's lines weren't taken: " .. tostring(why or why_too))
	end
end

-- The buttons, only while the radio wheel is up on our station (abvi.wheel). D-pad left holds the wheel open, so it isn't one of them; nor are the
-- triggers, which drive. The plugin knows what each does now: speed, 30 seconds and chapters, or browsing (plugin/src/core/controls.hpp).
type Button = { name: string, pad: string, key: number, long: string?, repeats: boolean, held: number?, next: number }
local BUTTONS: { Button } = {
	{ name = "up", pad = "DPAD_UP", key = 0x26, repeats = true, next = 0 }, -- arrow up
	{ name = "down", pad = "DPAD_DOWN", key = 0x28, repeats = true, next = 0 }, -- arrow down
	{ name = "left", pad = "X", key = 0xBC, long = "left_long", repeats = false, next = 0 }, -- comma
	{ name = "right", pad = "B", key = 0xBE, long = "right_long", repeats = false, next = 0 }, -- full stop
	{ name = "pick", pad = "Y", key = 0xBF, repeats = false, next = 0 }, -- slash
}
local LONG_S, LONG_AGAIN_S, REPEAT_AFTER_S, REPEAT_S = 0.45, 0.6, 0.4, 0.12 -- held on: again and again
-- What those buttons do in a car otherwise. Kept from the game while the wheel is up, and until they're let go.
local KEEP: { number } = {}
for _, n in { "INPUT_VEH_EXIT", "INPUT_ENTER", "INPUT_PHONE", "INPUT_CELLPHONE_UP", "INPUT_REVEAL_HUD", "INPUT_CHARACTER_WHEEL", "INPUT_EXPAND_RADAR", "INPUT_VEH_DUCK",
	"INPUT_VEH_ROOF", "INPUT_VEH_JUMP", "INPUT_VEH_OPEN_DOOR", "INPUT_CONTEXT_Y", "INPUT_CONTEXT_X", "INPUT_CONTEXT_B" } do
	table.insert(KEEP, vise.joaat(n) :: number)
end
local wheel_open, was_open = false, false

vise.events.on("abvi.wheel", function(p: any)
	wheel_open = type(p) == "table" and p.open == true
end)

local function is_held(b: Button): boolean
	return vise.input.pad_is_down(b.pad) == true or vise.input.is_key_down(b.key) == true
end

local function press(name: string)
	vise.events.emit("abvi.button." .. name)
end

-- set further down, with the list
local list_open = false
local open_list: (() -> boolean)? = nil

local function watch_buttons(dt: number)
	if list_open then -- it has the buttons; what's held when it closes isn't a press
		for _, b in BUTTONS do
			b.held = math.huge
		end
		was_open = true
		for _, action in KEEP do
			vise.native.call("PAD::DISABLE_CONTROL_ACTION", "i32,u32,b->", 0, action, false)
		end
		return
	end
	if not wheel_open and not was_open then
		return
	end
	local any, open = false, open_list
	for _, b in BUTTONS do
		local now = is_held(b)
		any = any or now
		if not wheel_open or not was_open then
			b.held = if now then math.huge else nil -- held since before, or still held after: not a press
		elseif not now then
			if b.held and b.held < LONG_S and b.long then
				press(b.name)
			end
			b.held = nil
		elseif b.held == nil then
			b.held, b.next = 0, if b.long then LONG_S else REPEAT_AFTER_S
			if b.name == "pick" and open ~= nil and open() then
				return
			elseif not b.long then
				press(b.name)
			end
		elseif b.held < math.huge then
			local before = b.held
			b.held = before + dt
			if b.long and before + dt >= b.next then
				b.next += LONG_AGAIN_S
				press(b.long)
			elseif b.repeats and before + dt >= b.next then
				b.next += REPEAT_S
				press(b.name)
			end
		end
	end
	was_open = wheel_open or any
	if was_open then
		for _, action in KEEP do
			vise.native.call("PAD::DISABLE_CONTROL_ACTION", "i32,u32,b->", 0, action, false)
		end
	end
end

-- What the buttons do, at the bottom centre: the right corner has a car's performance chart there (user, 2026-12-30). VISE's kit draws it, in the game's font and with its button pictures.
local kit: any = nil
local kit_ok, kit_why = pcall(function()
	kit = (require :: any)("ui_kit")
end)
if not kit_ok then
	log("no button hints, VISE's ui_kit isn't there: " .. tostring(kit_why))
end

-- Each word stands before its buttons, so the second button of a pair has none.
local function hints(): { { string } }
	if browsing then
		return { { "btn_dpad_up", "Book" }, { "btn_dpad_down", "" }, { "btn_x", "Author" }, { "btn_b", "" }, { "btn_y", "Play" } }
	end
	return { { "btn_dpad_up", "Speed" }, { "btn_dpad_down", "" }, { "btn_x", if has_chapters then "30 sec / hold: chapter" else "30 sec / hold: 5 min" }, { "btn_b", "" }, { "btn_y", "Books" } }
end

-- As wide as the kit will draw them (Parts.hints)
local function hints_width(list: { { string } }): number
	local draw, look = kit.draw, kit.look.hints
	local size, w = draw.cap_size(look.cap, "heavy"), -look.pair_gap
	for _, h in list do
		w += draw.button_size(h[1], look.button) + look.word_gap + draw.measure(string.upper(h[2]), size, "heavy", look.tracking) + look.pair_gap
	end
	return w
end

-- A PlayStation controller's buttons. The kit's pictures are the game's own, and this build only has an Xbox's. For a name it doesn't know the kit keeps a
-- round button's room and draws nothing there: ours go in that room, in the kit's white and ink.
local PLAYSTATION: { [string]: string } = { btn_x = "ps_square", btn_b = "ps_circle", btn_y = "ps_triangle", accept = "ps_cross", back = "ps_circle", tab_left = "ps_l1", tab_right = "ps_r1" }
local WHITE, INK = { 249, 249, 249, 1 }, { 28, 28, 33, 1 }

local function is_playstation(): boolean
	if buttons ~= "auto" then
		return buttons == "playstation"
	end
	local ok, kind = pcall((vise.input :: any).pad_type)
	return ok and (kind == "dualsense" or kind == "dualshock")
end

-- s: how high and wide the button is
local function draw_playstation(name: string, x: number, y: number, s: number)
	local draw, cx, cy, line = kit.draw, x + s / 2, y + s / 2, s * 0.08
	local function disc(size: number, color: { number })
		draw.shape("circle", cx - size / 2, cy - size / 2, size, size, color)
	end
	local ring = s / 15 -- the kit's dark edge
	if name == "ps_l1" or name == "ps_r1" then -- as wide as the others and 0.6 as high, like the kit's LB. A bar with round ends, as in Real Garages VI: half the kit's pieces
		local h = s * 0.6
		local top = cy - h / 2
		local function bar(bx: number, by: number, bw: number, bh: number, color: { number })
			draw.shape("circle", bx, by, bh, bh, color)
			draw.shape("circle", bx + bw - bh, by, bh, bh, color)
			draw.rect(bx + bh / 2, by, bw - bh, bh, color)
		end
		bar(x, top, s, h, INK)
		bar(x + ring, top + ring, s - ring * 2, h - ring * 2, WHITE)
		draw.text(if name == "ps_l1" then "L1" else "R1", cx, top + h * 0.16, { size = h * 0.72, face = "heavy", color = INK, align = "center" })
		return
	end
	disc(s, INK)
	disc(s - ring * 2, WHITE)
	if name == "ps_circle" then
		disc(s * 0.52, INK)
		disc(s * 0.52 - line * 2, WHITE)
	elseif name == "ps_square" then
		local side = s * 0.43
		draw.frame(cx - side / 2, cy - side / 2, side, side, line, INK)
	elseif name == "ps_cross" then
		-- Not two lines: the game squashes what's turned, except by 180. The kit's > and < with their tips on each other: 20 of their picture's 32 rows high,
		-- tips at 20.1 and 11.9 of 32, and a bit wider here, so it's as wide as high. Each twice, slightly apart, to be as thick as the others.
		local high = s * 0.42 * 32 / 20
		local wide = high * 1.1
		for _, apart in { -s * 0.014, s * 0.014 } do
			draw.shape("chevron_right", cx - wide * 20.1 / 32 + apart, cy - high / 2, wide, high, INK)
			draw.shape("chevron_left", cx - wide * 11.9 / 32 + apart, cy - high / 2, wide, high, INK)
		end
	else
		-- The kit's triangle points down and fills 20 of its picture's 32 rows.
		local function triangle(side: number, color: { number })
			local high = side * math.sqrt(3) / 2
			local middle = cy + s * 0.03 - high / 6 -- of its height. Both are around one point, a third up from the base
			draw.shape("tri_down", cx - side / 2, middle - high * 0.8, side, high * 1.6, color, 180)
		end
		triangle(s * 0.58, INK)
		triangle(s * 0.58 - line * 2 * math.sqrt(3), WHITE) -- leaves an outline, `line` thick all round
	end
end

-- The kit's hints, with the buttons of the controller that's used. right_x gives the last button's right edge for the list as it's drawn; without it, the
-- kit's own place.
local function draw_hints(list: { { string } }, right_x: ((list: { { string } }) -> number)?)
	local draw, look = kit.draw, kit.look.hints
	if not is_playstation() or draw.backend() == "overlay" then -- the overlay has no shapes: ours would all be squares there
		kit.hints(list, if right_x then right_x(list) else nil)
		return
	end
	for _, h in list do
		h[1] = PLAYSTATION[h[1]] or h[1]
	end
	local right = if right_x then right_x(list) else nil
	local size, x = draw.cap_size(look.cap, "heavy"), right or draw.width() - look.right
	for i = #list, 1, -1 do -- from the right, as Parts.hints does
		local name, word = list[i][1], list[i][2]
		local w = draw.button_size(name, look.button)
		if string.sub(name, 1, 3) == "ps_" then
			draw_playstation(name, x - w, look.button_top, look.button)
		end
		x -= w + look.word_gap + draw.measure(string.upper(word), size, "heavy", look.tracking) + look.pair_gap
	end
	kit.hints(list, right) -- the words last: the kit stops at 360 pieces a frame, a letter is one or more, and a long list of books gets there
end

if kit ~= nil then
	kit.hud(function()
		if wheel_open and not list_open then
			draw_hints(hints(), function(list)
				return (kit.draw.width() + hints_width(list)) / 2
			end)
		end
	end)
end

-- The book list: authors, then an author's books, in the look of the game's pause menu, from the kit's parts. Only the rows in view are drawn, so
-- thousands cost no more than ten. It stays when D-pad left is let go, and keeps time slow itself. Without the kit, Y browses on the wheel.
local SLOW = 0.1 -- never 0: that locks the game's clock (VISE's docs)
type Page = { asked: number, author: number, title: string, names: { string }, notes: { string }, at: number, first: number, ready: boolean }
local asked = 0
local pages: { Page } = {} -- the last one is shown, the one before is where B goes
local list_ticks = 0 -- the kit needs a few more once it's closed, to take its look off the world

local function ask_page(author: number)
	asked += 1
	local page: Page = { asked = asked, author = author, title = "Audiobooks", names = {}, notes = {}, at = 1, first = 1, ready = false }
	table.insert(pages, page)
	vise.events.emit("abvi.list", { asked = asked, author = author })
end

vise.events.on("abvi.page", function(p: any)
	local page = pages[#pages]
	if type(p) ~= "table" or page == nil or p.asked ~= page.asked or type(p.rows) ~= "string" then
		return
	end
	local rows, from = p.rows, 1
	while true do -- plain finds: they cost nothing
		local tab = string.find(rows, "\t", from, true)
		local stop = tab and string.find(rows, "\n", tab, true)
		if not tab or not stop then
			break
		end
		table.insert(page.names, string.sub(rows, from, tab - 1))
		table.insert(page.notes, string.sub(rows, tab + 1, stop - 1))
		from = stop + 1
	end
	if p.part == p.of then
		page.title, page.ready = p.title, true
		page.at = math.clamp(p.at + 1, 1, math.max(1, #page.names))
		if page.author < 0 and #page.names == 1 then -- one author: straight to the books
			table.clear(pages)
			ask_page(0)
		end
	end
end)

local screen: any = { blur = true, is_open = false }

function screen:_opened()
	self.is_open, list_open = true, true
end

function screen:_closed()
	self.is_open, list_open, list_ticks = false, false, 30
	table.clear(pages)
	vise.native.call("MISC::SET_TIME_SCALE", "f32->", 1)
	log("the list is closed")
end

-- False closes it
function screen:update(_dt: number): boolean
	local input, page = kit.input, pages[#pages]
	if input.pressed("back") then
		table.remove(pages)
		return #pages > 0
	end
	local n = #page.names
	if not page.ready or n == 0 then
		return true
	end
	local shown = kit.look.pause.max_rows(false)
	if input.pressed("up") then
		page.at = if page.at > 1 then page.at - 1 else n
	elseif input.pressed("down") then
		page.at = if page.at < n then page.at + 1 else 1
	elseif input.pressed("tab_left") then
		page.at = math.max(1, page.at - shown)
	elseif input.pressed("tab_right") then
		page.at = math.min(n, page.at + shown)
	elseif input.pressed("accept") then
		if page.author < 0 then
			ask_page(page.at - 1)
		else
			log("picked: " .. page.names[page.at])
			vise.events.emit("abvi.pick", { author = page.author, book = page.at - 1 })
			return false
		end
	end
	return true
end

function screen:draw(on_top: boolean?)
	local page = pages[#pages]
	if page == nil then
		return
	end
	local draw, parts, look = kit.draw, kit.parts, kit.look
	local P = look.pause
	if kit.world_dim() then
		draw.rect(0, 0, draw.width(), draw.height(), P.dim)
	end
	draw.rect(0, 0, P.panel_w, draw.height(), look.colors.panel)
	draw.text(string.upper(page.title), P.title_x, P.title_cap_top, { size = draw.cap_size(P.title_cap, "condensed"), face = "condensed", color = look.colors.text,
		capline = true, tracking = P.title_tracking, max_width = P.panel_w - P.title_x * 2 })
	local n, shown = #page.names, P.max_rows(false)
	if page.ready and n == 0 then
		parts.pause_row({ kind = "info", label = "No audiobooks found" }, P.row_mid(1, false), false, false)
	end
	page.first = math.clamp(math.clamp(page.first, page.at - shown + 1, page.at), 1, math.max(1, n - shown + 1))
	for i = page.first, math.min(n, page.first + shown - 1) do
		local slot, chosen = i - page.first + 1, i == page.at
		if chosen then
			parts.highlight(P.bar_x, P.bar_y(slot, false), P.bar_w, P.bar_h)
		end
		parts.pause_row({ kind = "action", label = page.names[i], badge = page.notes[i] }, P.row_mid(slot, false), chosen, false)
	end
	if n > shown then
		local top = P.bar_y(1, false)
		parts.scrollbar(P.bar_x + P.bar_w + look.u(10), top, P.row_mid(shown, false) + P.bar_h / 2 - top, page.first, shown, n)
	end
	if on_top then
		local list = { { "accept", if page.author < 0 then "Open" else "Play" }, { "back", if #pages > 1 then "Authors" else "Close" } }
		if n > shown then
			table.insert(list, 1, { "tab_right", "" })
			table.insert(list, 1, { "tab_left", "Page" })
		end
		draw_hints(list)
	end
end

if kit ~= nil then
	open_list = function(): boolean
		table.clear(pages)
		ask_page(-1)
		kit.focus(screen)
		log("the list is open")
		return true
	end
end

local function watch_list(paused_or_loading: boolean)
	if list_open and paused_or_loading then
		kit.unfocus(screen)
	end
end

if vise.on_unload ~= nil then
	vise.on_unload(function()
		if list_open then -- time doesn't stay slow without us
			pcall(vise.native.call, "MISC::SET_TIME_SCALE", "f32->", 1)
		end
	end)
end

-- The name is served by VISE under the station's hash, for as long as this script runs.
local function add_station(hash: number)
	local ok, why = vise.gameui.text_set(hash, STATION_NAME)
	if not ok then
		log("the station's name wasn't taken: " .. tostring(why))
	end
	named = true
	vise.events.emit("abvi.station")
	log("asked for the station")
end

-- It stays on the wheel when the plugin or this script is swapped in a running game.
local function on_wheel(hash: number): boolean
	local n = vise.native.call("AUDIO::GET_NUM_UNLOCKED_RADIO_STATIONS", "->i32")
	for i = math.min(n, 256) - 1, 0, -1 do
		if vise.native.call("AUDIO::GET_RADIO_STATION_NAME", "i32->u32", i) == hash then
			return true
		end
	end
	return false
end

local function in_world(): boolean
	if vise.native.call("DLC::GET_IS_LOADING_SCREEN_ACTIVE", "->b") or vise.native.call("CAMERA::IS_SCREEN_FADED_OUT", "->b") then
		return false
	end
	local ped = vise.native.call("PLAYER::PLAYER_PED_ID", "->h")
	return ped ~= nil and vise.native.handle_valid(ped) and vise.native.call("ENTITY::DOES_ENTITY_EXIST", "h->b", ped) == true
end

local CAR_NEAR_M, CAR_FAR_M = 3, 30 -- a car left running: as loud as outside gets, and out of earshot
local OUTSIDE = 0.7 -- how much of the sound gets out of a car
local my_car: any = nil -- the one that last played our station
local gain = 1.0
local foot_told, foot_lines = "", 0

local function radio_on(car: any): boolean
	return vise.native.handle_valid(car) and vise.native.call("AUDIO::_GET_ENTITY_RADIO_IS_ON", "h,b->b", car, true) == true
end

-- Out of a car: headphones, or the car that was left running (a double press of the exit button). Got out as usual, the car and its radio go off.
local function reason_on_foot(ped: any): string?
	-- the radio the player carries, which isn't any car's
	local phones = vise.native.call("AUDIO::_GET_LOCAL_PLAYER_RADIO_IS_ON", "->b") == true
	local left_on = my_car ~= nil and vise.native.handle_valid(my_car) and vise.native.call("ENTITY::DOES_ENTITY_EXIST", "h->b", my_car) == true and radio_on(my_car)
		and vise.native.call("AUDIO::_GET_ENTITY_RADIO_STATION", "h->u32", my_car) == station
	local now = string.format("headphones %s, %s, the car left %s", if phones then "on" else "off", if tuned_in then "our station" else "not our station", if left_on then "playing" else "silent")
	if now ~= foot_told and foot_lines < 20 then
		foot_told, foot_lines = now, foot_lines + 1
		log("on foot: " .. now)
	end
	if phones and tuned_in then
		gain = 1
		return nil
	elseif not left_on then
		return "not in a car"
	end
	local x, y, z = vise.native.call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
	local cx, cy, cz = vise.native.call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", my_car, true)
	if not (x and y and z and cx and cy and cz) then
		return "not in a car"
	end
	local far = math.sqrt((x - cx) ^ 2 + (y - cy) ^ 2 + (z - cz) ^ 2)
	if far >= CAR_FAR_M then
		return "too far from the car"
	end
	local near = 1 - math.clamp((far - CAR_NEAR_M) / (CAR_FAR_M - CAR_NEAR_M), 0, 1)
	gain = math.floor(OUTSIDE * near * near * 100 + 0.5) / 100
	return nil
end

-- Why a book has to wait now, or nil
local function reason(): string?
	if vise.native.call("MISC::_GET_PAUSE_STATE_FLAGS", "->b") then
		return "paused"
	elseif not in_world() then
		return "loading"
	end
	local ped = vise.native.call("PLAYER::PLAYER_PED_ID", "->h")
	if vise.native.call("PED::IS_PED_IN_ANY_VEHICLE", "h,b,b,b->b", ped, false, false, false) ~= true then
		return reason_on_foot(ped)
	end
	gain = 1
	if not tuned_in then
		my_car = nil
		return "another station"
	end
	local car = vise.native.call("PED::GET_VEHICLE_PED_IS_USING", "h,b->h", ped, false)
	if not radio_on(car) then
		return "the radio is off"
	end
	my_car = car
	return nil
end

local why_not: string? = "another station"
-- The radio can drop out for a moment by itself, so one look without it doesn't count.
local function should_play(): boolean
	local why = reason()
	if why ~= why_not then
		why_not = why
		if tuned_in or why == nil or listening then
			log(if why then "the book waits: " .. why else "the book may play")
		end
	end
	gone = if why == nil then 0 else gone + 1
	return why == nil or (listening and gone < 2 and why ~= "paused" and why ~= "loading")
end

-- The plugin plays for the next moment only, so a game that stops, or a script that's gone, falls silent.
local function listen()
	local now = should_play()
	if now then
		vise.events.emit("abvi.play", { gain = gain })
	elseif listening then
		vise.events.emit("abvi.hold")
	end
	listening = now
end

local function watch_radio(dt: number)
	if station == nil then
		return
	end
	look_in -= dt
	if look_in > 0 then
		return
	end
	look_in = LOOK_EVERY_S
	if not named then
		settled = if in_world() then settled + LOOK_EVERY_S else 0
		if settled >= SETTLE_S or on_wheel(station) then
			add_station(station)
		end
	end
	local now = vise.native.call("AUDIO::_GET_PLAYER_RADIO_STATION_HASH", "->u32") == station
	if now ~= tuned_in then
		tuned_in = now
		log(if now then "tuned in" else "tuned away")
	end
	listen()
	watch_list(why_not == "paused" or why_not == "loading")
end

vise.on_tick(function(dt: number)
	set_lines()
	watch_buttons(dt)
	list_ticks = if list_open then 30 else math.max(0, list_ticks - 1)
	if list_open then
		vise.native.call("MISC::SET_TIME_SCALE", "f32->", SLOW)
	end
	if kit ~= nil and (tuned_in or wheel_open or list_ticks > 0) then
		kit.tick(dt) -- tuned in is enough: its pictures take a few seconds to be ready
	end
	watch_radio(dt)
	if plugin_version ~= nil or told then
		return
	end
	if waited == 0 then
		vise.events.emit("abvi.hello")
	end
	waited += dt
	if waited > PLUGIN_WAIT then
		told = true
		log("audiobooks-vi.asi doesn't answer: is it in the plugins folder?")
	end
end)

log("v" .. VERSION .. " loaded")
