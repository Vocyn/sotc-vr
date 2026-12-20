# Milestone 6, fourth part: his body under the view, the off-centre found, arms-only mended, hand over hand

> Superseded 2026-12-20 by `ee83c57f`: [MILESTONE-6E.md](MILESTONE-6E.md). `ded030c5` was PLAYED 2026-12-19 22:39 to
> 22:55 (14.5 minutes, no freeze) and is kept at `build\out\vr-m6e`. It had a bug of its own: holding on, the hands lay
> away from the wrists (MILESTONE-6E, first row).

**Status (when written): build `ded030c5` was INSTALLED and UNPLAYED (tested without the headset only: scripted head and hands, from
save states). `d1b75b9b` before it was PLAYED 2026-12-19 19:32 to 19:50 (18 minutes, no freeze) and is kept at
`build\out\vr-m6d`.** Older fallbacks: `625c825f` (froze once) at `vr-m6c`, `97ac775b` at `vr-m6b`, `dc71cfec` at
`vr-m6a`, `5e0dc05b` at `vr-m5b`.

## What the player said after `d1b75b9b` (2026-12-19, evening)

> so the climbing is almost there but the character following the climbing is bad when watching the clips you can
> see the model farr behoind me or not even near me, also i fugureed out the problem with the offcenter its whenever i
> turn and the body follows me itll get offcenter unless im facing the same way i started. also the arms only just
> doesnt show anything. try and think of some ways to fix these. especially the model and climbing sometimes it was a
> little finnacky like when jumping between ledges or surfaces

Four things, taken in turn below. Session log: `run/vr/session-2026-12-19e-d1b75b9b.log`; recording (the last ten
minutes of the session): `run/vr/recordings/rec-20261219-194020-00{0,1}.mkv`.

## 1. Off-centre after turning: found and fixed [proven without the headset]

**Cause.** The eyes are placed a little ahead of his head joint (`eyes 0.09 up 0.07 forward`, game units; 1 unit is
1.36 m). "Forward" was the play space's forward, the way he faced when first person began, not his body's. So the
further he and the player turned from that way, the further the eyes moved off his body: turned right round they
were 0.07 *behind* his head joint instead of 0.07 ahead.

**Measured** (run `un1`, old code, the player's own settings, head turned to four ways while looking 60 degrees down;
the eyes' place from the middle between his drawn shoulders, by his chest's own front; game units):

| head and body turned | old: ahead of his chest | old: to its right | new: ahead | new: right |
|---|---|---|---|---|
| 0 (the way he started) | 0.137 | 0.024 | 0.137 | 0.026 |
| 90 left | 0.055 | 0.077 | 0.137 | 0.022 |
| 180 | 0.003 | -0.007 | 0.138 | 0.027 |
| 270 | 0.085 | -0.058 | 0.136 | 0.028 |

Old: up to 0.134 units (18 cm) out of place, and only right when "facing the same way I started", as the player
said. New (run `un2`): the same place at every turn, within 2 mm. The measure is taken from his shoulders, not from
the head joint the view is made from, so it does not prove itself.

**Fix.** `viewPlace` puts the eyes ahead of his head joint along the way the head leads his body
(`b.fwd` turned by `bodyYaw`). `SOTC_VR_TEST_EYE_OLD=1` is the old way, for comparison runs only.

The `[vr-centre]` line that was added in 6C to catch this could not: it measured by the play space's forward itself
and so read "0.07 ahead" every time.

**Not changed:** when his body turns after the head, his head joint swings round his hips (it stands 0.23 units
ahead of them in the test's pose), and the view goes with it. That is a move during the turn, not a place left
wrong after it. If the view still seems to slide while turning on the spot, that is the next thing to look at.

## 2. Arms-only showed nothing: found and fixed [proven by pictures]

**Cause.** His body is three models on one skeleton, known by their materials' names in the model's data:

| model | names | what |
|---|---|---|
| his own instance | `wanda_wear`, `hunter_suit_sode` | his clothes |
| second | `wanda_face2`, `wanda_belt`, `shoulder_kawa` | his skin: face, **both arms and hands** |
| third | `wanda_mantle`, `ignore_cloth_mantle_back` | his cloak |

Arms-only left the second and the third out whole (they were taken for "his cloak and a piece of his trunk"), the
arms with them. What it then drew was his clothes with every bone but the arms' drawn into a point: nothing. The
things in his hands stayed, which is why the bow hung in the air (run `ao2`).

**Fix.** Only the model with `mantle` in its names is left out whole (`mantleModel`); the other two are drawn into
points bone by bone, all but the arms. The trunk's remains now go to the middle of the line between the shoulders:
a little under it, as before, they made a dark triangle under the chin.

Pictures: run `ao5` (on foot, arms-only always, looking five ways): arms, hands, bow; no trunk, no cloak. Run `ao6`
(on the wall, the default "only his arms while holding on"): the same.

This was never right: every earlier check of arms-only looked at whether the trunk was gone, with no hand in view.

## 3. His body far from the view while climbing: drawn under the view now (`CLIMB_BODY`, on)

**What the session's numbers say.** While a hand holds, the view hangs from the hand and the game keeps his body
where its own climbing has it. Over the 20,100 frames held in the session the view was 0.61 m from its place on his
body on average at rest (0.84 while he was swung, 1.9 at worst), and only 0.21 m of that was along the surface,
where the slide can bring him after. The rest is out from the surface: the player's head is further from the wall
than his. Tuning the slide cannot close that. With the whole body shown (the player's setting, chosen because
arms-only showed nothing) that is the model "far behind me or not even near me".

**What is done.** His place is the game's to keep (writing it does nothing while he holds on), so his *picture* is
moved: every bone by one step, his arms' in the pose itself before they are solved to the controllers, the rest as
they are drawn, so nothing the game or the mod reads of him changes. The step puts the middle between his shoulders
where it is under the eyes on foot (0.18 units below the eyes, 0.137 behind them by his chest's front). It comes on
in a fifth of a second when a hand takes hold and fades after a let-go at the pace the view glides back.

- The first try put his head joint on the eyes. Hanging, his head lies back and his chest comes up before it: the
  eyes were inside his tunic (pictures of run `wb2`). Hence the shoulders.
- His cloak is skinned to the same bones and goes with him. The sheathed sword and the quiver are placed by the game
  where his body really is, so they are left out while a hand holds.
- His shadow stays where the game has him.

**Shown by pictures** (the grass wall, the player's settings, looking five ways): `wb0` (off) against `wb3`/`wc1`
(on): off, his trunk and legs hang a body's width to the right of the view; on, they are under it. Both eyes
(`wc1`): the same body in each, apart only by the eyes' distance (the shift is added once per eye, not twice).
Worn things left out 6,873 times in that run.

**Numbers** (they say how well the step is kept, not that the anchor is the right one: the anchor is defined by
them). On the wall (`wb3`) his body was drawn 0.61 m from the game's place for it on average, 0.90 at most, and the
eyes stayed 0.134 to 0.141 ahead of his chest, within 0.006 of its middle line. On the colossus's calf (`calfb`,
climbing sideways, 1,200 frames held, 0.94 m moved on average, 1.70 at most; before, the view was 0.85 m from his
body on average there): at rest (mode `9eb0`) his body was 2 cm from where it should be under the eyes on average,
13 cm at worst; while he is shaken (modes `9f40`, `9f58`) 10 to 12 cm on average, 31 cm at worst. Cause [guess, not
shown by a run]: the step is worked out when the game makes his pose, a frame before the view is placed, and the
colossus moves in between. Not mended: the arms and the trunk must share one step or the shoulders tear.
Hanging from a ledge (`ledge5`, 4,198 frames, his body moved 0.70 m): see the test table.

**Not known:** how it looks in the headset. In the stills his own forearms take up much of the view when the hands
are up at eye height, as a climber's do. Off switch: menu row "Holding on: his body is drawn under you", or
`SOTC_VR_CLIMB_BODY=0`. The other answer is arms-only, which now works (menu row "His body in the view").

## 4. Jumps and re-grabs: what the log shows, and two things done

**The tally.** 52 holds in the session, 21 of them under a second. By how they ended:

| what | times | reading |
|---|---|---|
| a hand let go 5 to 7 frames before the other closed; he fell and was caught again (game frames 9767, 9798, 28344, 28370) | 4 at least | a sloppy swap: **mended, see below** |
| a squeeze in the air took "hold" for exactly 37 frames (mode `9e68`), then he stood crouched | 5 (7 began so) | his reach with nothing caught; the view was pinned in mid-air meanwhile: **the view part mended, see below** |
| hold ended on mode `9a48`, a hand still closed, grip full | 6 | he came onto a top and stood: no fault [guess] |
| caught and lost again every 5 frames, four times, then held 596 frames (34335 to 34351) | 1 | not understood |
| shaken off with a hand still closed and the grip at 50 (20416) | 1 | not understood |
| the first hold after a jump moved onto the game's grab, the view gliding with it | 24 of 227 holds, 0.54 m on average | the game catches where his body is, not where the hand is |

**Done: hand over hand (`CLIMB_SWAP`, 0.20 s).** Hanging, a hand that lets go while the other is not holding yet
keeps its hold for up to 0.2 s: the view stays on it, the open hand moves nothing, and when the other hand closes it
takes over. If none does, he lets go 0.2 s late. Run `sw0.2` on the colossus's calf, each hand opening 0.10 to 0.13 s
before the other closes: 12 swaps, all held, he never came off. The same script with the grace off (`sw0`): he fell
twice and lost the calf. Off: menu row "Hand over hand", or `SOTC_VR_CLIMB_SWAP=0`.

**Done: the glide back is slower in the air.** After a let-go the view went back onto his body in about a quarter
second, up to a metre, just as the next hold was being reached for. In the air it now takes about a second
(`SOTC_VR_OWED_AIR`, 0.45 s time constant; 0 is the old way), and his body is drawn under the view meanwhile. On
the ground it is as quick as before. Measured after a let-go on the calf (the view's distance from its place on
his body at the let-go, 0.1 s and 0.25 s after): new 0.80, 0.64, 0.46 m (he landed then; 0.02 at 0.5 s); old way
0.94, 0.18, 0.03 m.

**Done: a reach in the air is no hold.** Control mode `9e68` is his reach when R1 is squeezed in the air and
nothing is caught yet. The mod took it for a hold and pinned the view to a point in mid-air; 37 frames later he
stood crouched and the view slid back onto him. In the session it began 7 "holds" and none became one (rows 2 of
the table and two more). Now the view stays on his body through a reach and is tied when the game has caught (mode
`9ee0`). Run `reachn0.4`: a reach after a fall from the calf, the view 0.00 m from its place when it ended; the same
case the old way (`gapc0.45`): 0.59 m to slide back. `SOTC_VR_TEST_TIE_REACH=1` is the old way, comparison only.

**The swap's grace when no hand closes** (runs `gapc*`, each hand opening half a second early): "no hand closed in
time, he lets go" after 0.18 s, he falls as the game has it, no crash.

**Not done.** The game's own catch after a jump (the last row of the table, and why a reach catches nothing): it
catches when *his body* reaches something, and the player's hand reaches half a metre further. Bringing his body to the hand in the air is
possible (his place can be written when he does not hold on) but could put him inside a wall: not tried.

## How it was tested

All without the headset, scripted head and hands, from save states, on the final source unless said.

| run | what | result |
|---|---|---|
| `un1`, `un2` | on foot, head and body turned to four ways, old and new eye place | section 1's table |
| `ao5`, `ao7`, `ao8` | arms-only always, on foot, looking five ways (pictures) | arms, hands, bow; no trunk, no cloak. One of `ao7`'s five small stills has a dark triangle beside the sleeve; at full size (`ao8`, the same view) only his shadow on the ground is there: not identified |
| `ao6` | arms-only while holding (the default), on the wall (pictures) | the same |
| `wb0`, `wb3`, `wc1` | the wall, his body under the view off and on, both eyes (pictures) | section 3 |
| `calfb` | the colossus's calf, sideways, 1,200 frames held, his body under the view | section 3; 0 crash lines |
| `sw0.2`, `sw0` | the calf, hands opening 0.1 s early, grace on and off | 12 of 12 swaps held; without it he fell twice |
| `gapc*`, `reachn*`, `reachold` | the calf, hands opening half a second early | the grace runs out cleanly; the glide; the reach (section 4) |
| `tools/checks/regress.sh` on the final source (test build `a721506f`) | stab with and without the trigger, bow, sword, menu (the two new rows change and show), the headset's recentre, the camera row, the old climbing | 8 of 8: 0 crash lines, every run ended by itself; stabs 4 of 5 charges, 6 arrows, 5 swings |
| smoke test of the installed exe `ded030c5` | the wall (1,200 frames held) and the calf with sloppy swaps (7 of 7 held), the player's own menu file | 0 crash lines, 0 stall reports |
| `offsw` on the installed exe | the wall, a menu file with `climb_body=0` and `climb_swap=0` | his body not moved once (no `[vr-attach]` line), the climb as before, 0 crash lines |
| `ledge5` on the installed exe, `ledge5old` on `d1b75b9b` | from the state hanging on a ledge, hands pulling down, 70 s | hung on the edge's stick throughout with his body under the view (within 1 cm of its place under the eyes on all 295 samples), 0 crash lines. **He did not get over in either build** with this script ("1 climbs over begun"): the pull-over with his body moved is NOT shown; that this script fails the same way on the build the player pulled over with 7 times says it is the script |

Not tested: anything in the headset; a pull over a ledge; a reach in the air that turns into a real catch (the reach
fix is shown on one scripted case). The scripted hands hold at eye height close to the face, so the stills show
his forearms nearer than a player's would be.

## Off switches

| what | menu row | launch setting |
|---|---|---|
| his body under the view while holding | "Holding on: his body is drawn under you" | `SOTC_VR_CLIMB_BODY=0` |
| the swap's grace | "Hand over hand: ..." (0 is off) | `SOTC_VR_CLIMB_SWAP=0` |
| the slower glide back in the air | none | `SOTC_VR_OWED_AIR=0` |
| the eyes by his body's front | none (a fix) | `SOTC_VR_TEST_EYE_OLD=1`, comparison only |
| the view not tied in a reach | none (a fix) | `SOTC_VR_TEST_TIE_REACH=1`, comparison only |

Two rows were added after "Hanging from a ledge: push the hands down this far", so the rows after it are two lower.

## Still open

- Everything in this build is unplayed.
- The catch after a jump (above). The 5-frame catch-and-lose flicker. Shaken off with a hand closed.
- His body trails the view while the colossus shakes: 10 to 12 cm on average, 31 cm at worst (section 3).
- A pull over a ledge with his body drawn under the view is not shown by any run.
- In a reach the game still plays his reach and crouch: a squeeze in the air with nothing in reach costs 0.6 s.
- The view sliding while his body turns after the head (section 1), if it is felt.
- From before: the freeze of `625c825f` (cause unknown, not seen again in 18 minutes); the stretched textures; the
  bow's string; the sword sticking in; the game's menus in VR; ledges are still off by default (the player has them on).
