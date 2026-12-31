# The game's controls (build 1.0.2.1)

The parts of Real Garages VI's `docs/research/controls.md` (2026-12-22 and 23) that matter here. Image base 0x140000000.

- `PAD::IS_CONTROL_PRESSED` (0x140B1AFB0), `DISABLE_CONTROL_ACTION` (0x144BED290), `ENABLE_CONTROL_ACTION` (0x144BECC40): the first
  argument, the control group, changes nothing (except 2, with one action the game keeps at +0x3078).
- An action reads as not held when it isn't live (0x14501BC50, bit 2 of +0x158): a menu action may answer only while the game has a menu or the phone up.
- A blocked action reads as not held, and no native reads a blocked one: allow it, read it, block it again.
- **Not while other controls are blocked with the third argument true:** then allowing and reading finds nothing. With false it answers.
- `INPUT_REVEAL_HUD` (0xCF8A4ECA) is D-pad down: it brings up the HUD with the money. Blocking it stops that (tried in game).
- `MAP::_SET_SHOW_MINIMAP_OVERRIDE` false doesn't hide the minimap (tried in game). Earlier games' hide-HUD natives aren't in this build.
- **Read a button in one place only.** With a pad played from the keyboard (`vise-mnk`), a plugin reading keys and a script reading the pad both saw
  one press, and it counted twice.

**On the radio wheel** D-pad left holds it open and time is slow until it's let go (user). Up and down can be pressed meanwhile; X, B and Y are a guess
of the user's, and Custom Radio uses them there too. Ours are in `plugin/src/core/controls.hpp` and the script's `BUTTONS`; what they do in a car otherwise
is blocked while the wheel is up. **Y opens the book list** (`screen` in the script): authors, then books, drawn with the kit's pause menu parts, with the kit's
buttons (D-pad, A, B, LB and RB for a page). It outlives the wheel and keeps time at 0.1 itself with `MISC::SET_TIME_SCALE`, back to 1 when it closes or the
script goes. Works in game (user, 2026-12-30, with 203 made-up books). Without the kit, Y browses on the wheel as before. **In game (2026-12-30), before the list:** Y opened browsing and up changes the speed. Holding X or B goes on every 0.6 s, and
`vise.log` says each press and where it got to. All of it works (user).
The hints at the bottom centre (a car's performance chart is at the right) are VISE's `ui_kit` (`UI.hints`): the game's own font and button pictures. It's in every VISE's `scripts\lib`, so we ship nothing;
without it there are just no hints. Pad buttons only so far. Seen in game at the right; the centre not yet. `MISC::SET_TIME_SCALE` (`f32->`): never 0, that locks the game's clock (VISE's docs).

**PlayStation buttons:** the game's own pictures, which the kit uses, are an Xbox's only, and the kit has no others (VISE 1.2.1 and 1.2.2). For a name it doesn't know,
`Parts.hints` keeps a round button's room and draws nothing, so the script draws ours there with the kit's shapes (`draw_hints`). `vise.input.pad_type()` says `dualsense`,
`dualshock`, `xbox`, `nintendo`, `generic` or `none`. A DualSense that VODKA reads itself comes in through GameInput as `generic` (the readme of VISE's SDK 1.2.1): hence the
setting. `buttons = playstation` works in game with a DualSense, on the wheel and in the book list (2026-12-30, VODKA with VISE 1.2.2); what `auto` gets there wasn't looked at.
- **The kit draws at most 360 pieces a frame** (`GAME.max_per_frame`) and drops the rest: every letter is one, a letter of a hint five. What must be seen comes first.
- **The game squashes a turned piece** (0x1429E3220, read in the code): it turns the corners in parts of the screen, not in pixels. Only 180 degrees comes out right, so no `Draw.line` at a slant.

**F6 is Kerosene's** (user, 2026-12-30): not for us.
