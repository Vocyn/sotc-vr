# Milestone 5: the bow by hand, and Agro

Written 2026-12-18. Port 1.2.38 (build id a498a90c857ae6361d0d8e92), USA disc SCUS-97472, RTX 5060 Ti, Ryzen 5 9600X.

**Status: PLAYED ONCE, on 2026-12-18 (15.3 minutes, build `8e52db8e`). The gate is not passed.** What the player
reported and what was changed for it is in [MILESTONE-5-FIXES.md](MILESTONE-5-FIXES.md); the build `play-vr.cmd`
starts now is a later one still (`ee83c57f`, unplayed: [MILESTONE-6E.md](MILESTONE-6E.md); before it `ded030c5`, played 2026-12-19 night, no freeze: [MILESTONE-6D.md](MILESTONE-6D.md); `d1b75b9b`, played 2026-12-19 evening, no freeze; `625c825f` before it was played 2026-12-19 and froze on a wall: [MILESTONE-6C.md](MILESTONE-6C.md); `97ac775b` was played 2026-12-19: [MILESTONE-6B.md](MILESTONE-6B.md); `dc71cfec` was played 2026-12-19: [MILESTONE-6.md](MILESTONE-6.md); `c111c829` and `5e0dc05b` were played after it), and `8e52db8e` is kept at `build\out\vr-m5`. This page
describes `8e52db8e` as it was, launcher setting `SOTC_VR_CULL_BACK=0.6` included; where the later build differs,
the fixes page wins. Everything below was tested without a headset only.

What the session showed (the player's words are quoted in the fixes page): the lighting turned over as the head
moved (the `CULL_BACK` darkening of "Known problems" below; its cause is now known, his own shadow's stencil count);
big sword swings were refused (33 of 72 fast moves, as "going back or up"); his legs followed the head and his upper
body did not; a piece of his head stayed in view; the bow's string was never taken (3 squeezes at 0.24 to 0.61 m,
limit 0.22) and 8 arrows were shot with X. The session ran at 72 eye frames a second.

- Milestone 5: "Hit a moving target on foot and while riding."

No test here hit a target, moving or still: the test save stands in the temple, where there is nothing to shoot.
What the tests show is that an arrow leaves along the line of the hands, on foot and from the saddle.

**The gates of milestones 1, 2, 3 and 4 are still open**, by the player's choice ("do 5 then ill play"). This build
also carries everything of milestone 4 and its four fixes ([MILESTONE-4.md](MILESTONE-4.md)), none of it played.
The milestone 4 build is kept at `build\out\vr-m4` (`04446b75`), milestone 1 at `build\out\vr-m1`.

Labels: [proven] seen in a log or a picture of a run without a headset, [guess] reasoned but not seen.

## What the plan asked, and what was done

| PLAN.md section 4 | Done | Proof so far |
|---|---|---|
| Bow: "Draw string, aim, let go. Hand direction feeds the sight; release fires. Draw length sets power" | The string is taken by the right hand at the bow hand, with the trigger or the grip. Letting go fires. **The arrow flies along the line from the string hand to the bow hand.** Not done: the game's orange sight does not follow the hands (it shows the game's own aim), and power is set by how long the string is held, as in the game, not by how far it is drawn | [proven] on foot: runs bow-s1, bow-5 (picture), bow-7. From the saddle: run ride-bow4, one arrow |
| Agro: "Reach for the mane to mount, pull reins. Game's mount and steering. Reins in both hands" | The view on the horse is new: it sits over the horse and turns with it, the picture goes dark while he climbs on and off, and the left stick steers the horse as held while you look around freely. **Cut: the mane gesture and the reins.** Mount with Y, as in the game (PLAN.md section 6 names the reins as the first thing to cut) | [proven] runs ride-5 to ride-16 |
| Call Agro: "Hand to mouth, or a button" | A trigger squeezed with that hand at your mouth calls him. A (Cross) still does too | [proven] runs whistle-1, whistle-2: 6 squeezes, 6 calls by the game |
| Risk table: "Agro's body disappears when ridden in sotc-vr. Fix in milestone 5" | Not seen here: Agro's neck, head and back are drawn while ridden | [proven, pictures] ride-5, ride-7, ride-8 |

## Controls added (first person)

| Touch control | What it does |
|---|---|
| Bow out (grip at the left hip, as before). Left hand held out in front of you; right hand brought to it, then **right trigger or right grip squeezed** | The string is taken (the game's Square is held, he draws). A short buzz in both hands |
| ... the right hand pulled back, then the trigger or grip **let go** | The arrow flies along the line from your right hand to your left. The hands must be at least 12 cm apart for the line to count; closer than that the arrow goes the game's own way |
| Either hand at your mouth, **its trigger squeezed** | Agro is called (Cross). On foot only, at most once a second |
| **Y**, standing still right beside Agro's flank | He climbs on (the game's own Triangle). From a step away the same button is a jump: stand close and still |
| On Agro: left stick | Steers the horse as held: forward is the horse's forward, whatever way you look |
| On Agro: A | Spurs (the game's Cross). **A spur while the string is held makes the game drop the draw** (seen in run ride-bow2) |
| On Agro: right stick, Menu held 1 s | Turn the view, recentre: both are kept while the view follows the horse |
| On Agro: Y | He gets off |

While the right hand is at the bow hand, or holds the string, its trigger and grip are not the game's (no grab, no
holster). A hand at the mouth: its trigger is not the game's.

**Refused on purpose** (each counted in the log with the numbers):

- the trigger squeezed with the bow out and the hands more than 22 cm apart ("the string hand is not at the bow hand",
  with the distance);
- the string hand at the bow hand while the bow hand hangs at your side: the bow hand must be held out, at least
  25 cm from your body's upright line and no more than 50 cm under your eyes. This is meant to keep the reach to
  the left hip, which puts the bow away, from taking the string. In run hol-bow 4 weapon changes were made at the
  hip and the string was taken 0 times; this refusal's own count stayed at 0 in every run, so that it is this rule
  which prevents it is a [guess];
- a squeeze within half a second of taking the bow out;
- a trigger squeezed near the mouth but not at it (within 30 cm, further than 12): logged "not a call" with the
  distance.

## To try it

`play-vr.cmd`, with the Quest connected through Virtual Desktop, as before. Stand up straight for the first two
seconds (your height is read then). The log `run\vr\last-game.log` says what happened: `[vr-bow]` for every string
taken, refused or let go and every arrow with its line; `[vr-ride]` for getting on and off and each call.

The test list, in play order, is at the end: "What to try".

## How it works

### The bow (`bowFrame`, `arrowHook` in `src/vr/vr_body.cpp`)

The game draws the bow while Square is held and shoots when it is let go. Taking the string holds Square; letting
go releases it. Where the arrow goes is set at the one place the game launches it: `SCRSetupArrow1ByPlayer2`
(0x0136CDE0) is handed the arrow's way as a unit vector and its start place. When the shot was made by hand, both
are overwritten there: the way becomes the line from the string hand to the bow hand, the start a point 10 cm ahead
of the bow hand (only if that is within 1.5 units of the game's own start, so a bad hand reading cannot throw an
arrow across the map). `SOTC_VR_BOW_AIM=0` leaves the game's own way (run bow-6).

The game's own aim was tried first and dropped. Its sight takes the stick through `doit_nico_sight_on`, but the
bow's aim turns to where the game's camera looks whatever the stick gives: 64.9 degrees after half a second with no
stick at all, 60.2 with the stick held full the other way (runs bow-2, bow-3). Only up and down follows the stick.
So a loop that led the game's aim to the hands' line through the stick could not work; it is left in the source
as a trial, switched off (`SOTC_VR_AIM_GAIN`).

His body is turned to face your body when the string is taken, so the game's draw animation is not played sideways.

### Agro (`rideStep`, `viewPlace`)

The game says who is ridden at player object + 0x9E0 (himself on foot). Its control modes: 0x018DA168 climbing on
(about 110 frames), 0x018DA198 riding, 0x018D9D00 getting off (about 60 frames).

- **The view's place.** On foot the view hangs on his head. On the horse that head bobs with every stride, so the
  view is moved over 0.9 s to a seat fixed to the horse: where his head is from the horse on average (slowed over
  half a second), in the horse's own level frame. Getting off, it goes back in half a second. RDRVR does the same
  ("above the horse's own position, not the rider's bouncing head").
- **Dark while climbing** (off since 2026-12-23, see REPORTS-2026-12-22.md)**.** The climb swings his head through the horse's body. The picture is dark while the game is
  in the climbing-on or getting-off mode and for a quarter second after, 3 s at most (`SOTC_VR_RIDE_FADE=0`: not
  dark).
- **The view turns with the horse.** 0.45 s after he begins to climb on, the way your head faces is taken as "the
  horse's forward"; from then on the play space is turned every frame so that it stays so as the horse turns (the
  horse's heading slowed over a quarter second). Turns you make with the right stick and recentres are added on
  top. `SOTC_VR_RIDE_TURN=0`: the view keeps its own heading and the horse turns under you.
- **The stick.** On foot the left stick is turned by where you look, so forward walks where you look. The game
  steers the horse by the stick as held (forward: straight on; left and right: turn), so on the horse the stick is
  sent unturned. With the on-foot turning left in, the horse circled at about 60 degrees a second (runs ride-5,
  ride-7); sent as held it rode straight out of the temple and turned on the stick (run ride-8).

### Calling Agro (`whistleFrame`)

A point 8 cm under and 8 cm ahead of the eyes stands for the mouth (RDRVR's numbers). A hand within 12 cm of it (15
to stay) with a fresh squeeze of its trigger sends Cross for 0.15 s. The game's own `SCRPlayerCallHorse` runs 7
ticks later.

## What was read from the running game [proven by probes]

- Player object + 0x9E0: the horse he rides (himself on foot). The horse's place at its + 0xA0, its own turn through
  + 0x1CC; it faces +z.
- Triangle mounts only when he stands still within about 0.8 to 0.9 units of the horse's root, by the flank. From
  further it is a jump (control mode 0x018D9BF8).
- Riding with the bow: 0x018DA228 the weapon change in the saddle, 0x018DA270 the draw, 0x018DA258 the shot (one
  frame). Cross (the spur) during the draw: 0x018DA288 for 16 frames, then back to riding with no arrow.
- Getting off with the bow out: 0x018D9C40, not 0x018D9D00.
- The bow on foot: weapon word 4; control modes 0x018D9A90 weapon change, 0x018D9B80 drawn, 0x018D9B98 after the
  shot (about 75 frames). `SCRArrowStart` 0x013B6290, `SCRSetupArrow1ByPlayer2` 0x0136CDE0 (a0 the player, a1 the
  kind, a2 the way, a3 the start).
- The arrow's speed (57 to 64) changes with how long the string was held, not with anything the hands do.
- Put away, the bow is in his right hand; drawn, the game moves it to his left.
- `SCRPlayerCallHorse` 0x013B60F0.
- While riding, the game's own camera looks 86 to 150 degrees away from the view. Nothing of the view depends on it.

## Checks run, all without a headset

The scripted temple run of milestone 4 with nothing scripted after tick 7000 (`tools/route_short.py`), stopped
between tick 7000 and 8400. `SOTC_VR_TEST_MOUNT=<tick>` walks him to Agro
and gets on (then rides forward with spurs, turns, and gets off); `SOTC_VR_FAKE_HANDS=bow` is a 10 s round of
scripted hands: a squeeze far from the bow hand (must be refused), the string taken with the trigger and held 2.8 s,
then taken with the grip for a 0.6 s shot.

| Run | Build | What | Result |
|---|---|---|---|
| bow-s1 | `6e866b55` | The bow round on foot | [proven] The far squeeze refused with its distance (0.48 m); the string taken by trigger and by grip; every arrow "sent along the hands' line" |
| bow-2, bow-3 | `9040044c` | The game's own aim with the stick pushed, and with no stick | [proven] The game's aim went to 60.2 and 64.9 degrees: it follows the game's camera, not the stick |
| bow-5 | `e8265b9e` | The bow round seen from 1.6 units behind him | [proven, picture] His hands at the bow; the arrow's spark where the hands' line meets the wall, up and to the left, not where the game aimed |
| bow-6 | `8e52db8e` | `SOTC_VR_BOW_AIM=0` | [proven] The arrow left the game's own way (63.4 degrees from the hands' line): the switch works |
| bow-7 | `8e52db8e` | The bow round on foot, 13 s | [proven] The string taken 3 times, let go 3; the game began 3 draws and let 3 arrows go, 3 of them sent along the hands' line (the game's own way was 65 degrees off on average). 3 far squeezes refused |
| hol-bow | `8e52db8e` | Bow out, the right hand squeezing at the left hip 1 s in every 3 | [proven] 4 weapon changes asked and done (bow, bare hand, bow, bare hand); the string taken 0 times |
| whistle-1, whistle-2 | `9040044c`, `8e52db8e` | A hand at the mouth, its trigger squeezed every 4 s | [proven] 4 and 2 squeezes; the game's own call ran 7 ticks after each |
| ride-5 | `d98cb3e8` | Walk to Agro, get on, ride, get off | [proven] Climbing on, riding, getting off and standing again, by the game's control modes. The horse circled: the stick was still turned by the view |
| ride-8 | `ea6e1f43` | The same with the stick sent as held | [proven, pictures] He rode straight out of the temple door (heading within 1 degree for 5.6 s), turned on the stick, and the view turned with the horse 10 to 17 degrees behind it. Agro's neck and ears ahead in the level pictures; 71 eye frames a second, 0 missed |
| ride-9, ride-10, ride-12 | `dccbd8ff`, `8e52db8e` | The head turned 40 degrees by script while riding | [proven] The play space stayed on the horse (0.0 degrees off) while the head looked 40 degrees aside, and the horse rode straight: looking around does not steer |
| ride-11 to ride-15 | `8e52db8e` | Getting on with the head turned 40 degrees from the play space's forward | No result, six times: the scripted head happened to face forward at the moment the view is lined up (ride-13 and one of ride-14: he did not get on at all, the test rider stuck against Agro) |
| ride-16 | `8e52db8e`, `CULL_BACK=0.6` | The same, the head turning every second | [proven] The head was 40 degrees left of the play space when the view was lined up (0.45 s into the climb). From the next frame on the head faced the horse's forward (0.0 degrees off) and the play space stood 40.0 degrees right of it, and stayed so for the whole ride (39.9 to 40.0) |
| ride-bow | `8e52db8e` | The bow out and the bow round running before he reached the horse | **He did not get on.** He stood 1.05 to 1.15 units from Agro for 12 s with Triangle pressed every half second, the scripted hands drawing the bow all the while. Too far (0.8 is needed), the bow out, or the string held: not told apart. 3 arrows on foot, all along the hands' line |
| ride-bow2 | `8e52db8e` | The bow taken out in the saddle, the test rider spurring every half second | [proven] The bow comes out in the saddle. The string was taken twice and the game began both draws, then dropped each within 30 frames, at a spur. No arrow |
| ride-bow3 | `8e52db8e` | The same, the shot timed after the spurs stop | No result: the test rider had begun to get off 8 frames before the shot. Seen on the way: getting off with the bow out is another control mode (0x018D9C40, about 60 frames) |
| ride-bow4 | `8e52db8e` | The same, timed again | [proven, pictures] **In the saddle, outside the temple: the string taken with the grip, let go after 0.6 s, and 6 frames later an arrow left, sent along the hands' line** (38 degrees from the game's own way; control mode 0x018DA270 to 0x018DA258 and back). The test rider had let go of the stick and the spur 0.8 s before: Agro was coasting. In the pictures from the eyes: his arms, the bow, the string and the arrow over Agro's back |
| m5-sword, m5-sword-c | `8e52db8e`, without and with `CULL_BACK=0.6` | Milestone 4's sword round over the whole route with the head turning | [proven] As final-7, and the same both ways: 1 swing, 1 sword attack begun by the game; 3 raises, 3 begun by the game; 72 eye frames a second, 0 missed in all 15 windows |
| m5-hol, m5-hol-c | `8e52db8e`, without and with `CULL_BACK=0.6` | Milestone 4's holster round over the whole route | [proven] As final-8, and the same both ways: 5 weapon changes asked, 5 done; arms 0 frames out of reach in all 16 windows; 72 eye frames a second and 0 missed |
| bow-8 | `8e52db8e`, `CULL_BACK=0.6` | The bow round on foot, pictures from the eyes looking 10 degrees down | [proven, pictures] 3 strings taken, 3 arrows, all along the hands' line. His hands, the bow, the string and the arrow in view; the bright doorway still glows |
| ride-12, ride-12c | `8e52db8e`, without and with `CULL_BACK=0.6` | Riding out of the temple, the hands held at eye height, looking level | [proven, pictures] Without: no hands, no sword, no Agro in two of four pictures. With: hands, sword and Agro's neck in all four, and the sky's glow between the arches |
| hand-a, hand-c, hand-d, hand-a-m4 | `ea6e1f43`, `04446b75` | From the eyes with the hands held at chest height, looking level, 20 degrees down, and with the game's own culling | [proven, pictures] **Looking level: no hands, no arms. Looking 20 degrees down, or with `SOTC_VR_CULL=game`: drawn.** The same in the milestone 4 build |
| cull-a, cull-b, cull-chk | `dccbd8ff` | `SOTC_VR_CULL_BACK=0.6`: looking level and 30 degrees up; the per-eye culling check | [proven, pictures] Hands and sword drawn both ways. 351 checks, 0 with any pixel changed |
| brd-0 to brd-nohide, cull-5e0 | `944ad327`, `a996a57c` | The brightness of the picture with `CULL_BACK` 0, 0.15, 0.6, 1.0 | [proven] At 0: mean level 82.6 of 255. At every other value: 59.8, the glow of the sky gone. Moving only the matrix at +0x5E0 keeps the glow (77.9 against 77.9) and the hands stay missing |

## Known problems and what is not proven

- **Your hands went missing when you looked level or up. An old bug, found now; the launcher switches the cure
  on.** Since milestone 2 the game's own camera stands at your eyes in first person, so the game leaves out what
  that camera cannot see. His body is straight under the eyes, and the game left all of it out, hands, arms and
  sword with it, whenever the head looked level or up. It was drawn only when looking about 20 degrees down or more
  (runs hand-a, hand-c, hand-d; the same in the milestone 4 build `04446b75`). The test's view reaches 70 degrees
  down and the headset's 65, so the headset would show it too [guess: no headset session was checked for it].
  - The cure: that camera stands 0.6 units behind your head and 0.2 above (`SOTC_VR_CULL_BACK=0.6`, set in
    `play-vr.cmd`; the build's own default is 0). The eyes' pictures do not move: they are placed from the camera's
    own place. With it on [proven]: hands and sword drawn looking level and 30 degrees up (cull-a, cull-b), on
    Agro (ride-12c), with the bow (bow-8); the sword and holster rounds give the same counts and 72 eye frames a
    second with 0 missed (m5-sword-c, m5-hol-c). 0 pixels changed in 351 per-eye culling checks (cull-chk): that
    run was on build `dccbd8ff`, with the camera 0.6 behind and not yet 0.2 above; it was not run again.
  - **Its cost, not understood.** Standing at the temple's start, the picture's mean level falls from 82.6 to 59.8
    of 255: less of the sky's glow. It falls by the same amount for 0.15 units as for 1.0, so it is a yes or no
    somewhere in the game, not the distance. Riding out of the temple door the glow was there with the switch on
    (ride-12c, bow-8 pictures). So something in the game reads this camera's place. [guess] The game's own aiming
    may be one such thing: its bow aim was 65 degrees from the hands' line in bow-7 and 106 in bow-8, though those
    two runs also differ in where the head looked. The arrow by hand does not use that aim, but **the sword's
    light aimed with the stick, and the orange sight, were not tested with the switch on.**
  - [guess] **With your back close to a wall, a cliff or a colossus**, the game's camera now stands in or behind
    it (0.6 units is about 0.8 m). No test stood like that. If scenery or a colossus drops out of the picture
    when something is right behind you, it is this switch.
  - If the picture looks too dark or flat, or the sword's light points wrong: `play-vr.cmd --set SOTC_VR_CULL_BACK=0`
    puts the camera back at the eyes, and the hands go missing again at level gaze. Say which is worse.
  - Tried and dropped: moving only the two matrices the game tests with (+0x5A0, +0x5E0) put the world apart from
    his body (build `c4f5c5b0`); moving only +0x5E0 kept the glow and did not bring the hands back (cull-5e0).
- **Nothing was shot at.** That the arrow leaves along the hands' line is proven; whether that line is where you
  feel you are aiming is for the headset. The arrow starts 10 cm ahead of the bow hand.
- **The orange sight and the game's zoom show the game's aim, not the arrow's.** Ignore the sight: the arrow goes
  where the hands point. The game still turns its own camera while the bow is drawn, which nothing in the view
  depends on.
- **Power is by time.** Hold the string about a second for a full shot. Draw length does nothing.
- **The bow in the hands.** Put away, it shows in his right hand; when the string is taken the game moves it to
  the left hand and plays its own draw. His arms follow your controllers the whole time, so the bow may sit oddly
  in the fist: it was only seen from behind and from above (runs bow-2, bow-5).
- **Left-handed shooting is not there.** The bow hand is the left, the string hand the right.
- **A spur drops the draw** (the game's own rule, run ride-bow2). Do not press A while holding the string.
- **Drawing while steering is not proven.** The one arrow from the saddle left with the stick at rest. With the
  stick pushed forward a draw was seen to hold for a quarter second, until the test rider's next spur; no longer
  one was tried.
- **Getting on with the bow out is not proven.** Every time the test rider got on, the sword was out. The one time
  the bow was out he did not get on (run ride-bow: he also stood too far, and the string was being drawn). If Y
  does nothing beside Agro with the bow out, put the bow away or step closer, and say so.
- **Mounting has no gesture.** Y, standing still close to his flank. The test rider needed to stop within 0.8
  units and wait 4 frames; from further away the button jumps.
- **The riding view was only seen in the temple and just outside it**, at a walk and a gallop on flat ground. How
  it feels over rough ground, on a slope, in a jump or when Agro rears is for the headset. If the seat is too low,
  too far forward or back: `SOTC_VR_RIDE_UP`, `SOTC_VR_RIDE_BACK` (game units; the `[vr-height]` line in the log gives
  the scale, about 1.36 to the metre before your height is read).
- **The view lags the horse's turn by 10 to 17 degrees** in a hard turn (the heading is slowed over a quarter second
  to take the stride's wobble out).
- **The dark while climbing** hides about 2 s getting on and 1 s getting off. Getting off with the bow out is a
  control mode the dark does not know (0x018D9C40, found in the last runs): there it lasts only 0.3 s, and you may
  see the view pass through Agro's side.
- **Whether a real hand finds the mouth point** is untested. A squeeze within 30 cm that misses is logged with its
  distance.
- **The trigger at the mouth does not also do the game's own trigger action**; anywhere else the triggers are the
  game's.
- Everything in [MILESTONE-4.md](MILESTONE-4.md)'s list still stands: no sigil was stabbed, the height was never
  measured by a headset, the sword's light is aimed by the stick.

## Settings added

Given at the start: `play-vr.cmd --set SOTC_VR_BOW_NOCK=0.30` (several `--set` may follow each other).

| Variable | Default | What |
|---|---|---|
| `SOTC_VR_BOW` | 1 | 0: the bow is drawn with Square (X), as in the game |
| `SOTC_VR_BOW_AIM` | 1 | 0: the arrow goes the game's own way |
| `SOTC_VR_BOW_NOCK` | 0.22 | Metres: how near the bow hand the string hand must be when it squeezes. Raise it if the string is hard to take |
| `SOTC_VR_WHISTLE` | 1 | 0: no call by the hand at the mouth |
| `SOTC_VR_RIDE_VIEW` | 1 | 0: on Agro the view stays on his head (it bobs) |
| `SOTC_VR_RIDE_TURN` | 1 | 0: the view does not turn with the horse |
| `SOTC_VR_RIDE_UP`, `SOTC_VR_RIDE_BACK` | 0 | The riding view moved up, back (game units) |
| `SOTC_VR_RIDE_FADE` | 0 (1.0 until 2026-12-23) | How dark the picture goes while he climbs on and off (0: not at all) |
| `SOTC_VR_CULL_BACK` | 0 in the build, **0.6 from `play-vr.cmd`** | First person: the game's own camera stands this far behind your head (game units). Above 0 his body is drawn whichever way you look, and the sky's glow is lost |
| `SOTC_VR_CULL_UP` | 0.2 | ... and this far above (only with `CULL_BACK` above 0) |
| `SOTC_VR_AIM_GAIN` | 0 | A trial that does not work (see above). Leave at 0 |

Test-only: `SOTC_VR_FAKE_HANDS=bow`, `SOTC_VR_FAKE_TRIGGER=1`, `SOTC_VR_TEST_MOUNT=<tick>`,
`SOTC_VR_TEST_WEAPON=<word>@<tick>`, `SOTC_VR_TEST_SIGHT=x,y`, `SOTC_VR_DUMP_FROM=<tick>` (pictures only from that
tick on: a run without it wrote 14 GB).

## What to try, in play order

Every row is unplayed. "Headless" says what a run without the headset showed.

| # | Do this | What should happen | Headless | If it is wrong |
|---|---|---|---|---|
| 1 | Start `play-vr.cmd`, stand up straight for 2 s | The world jumps once to your size: Wander as tall as you | Typed heights only; the measuring never ran | `--set SOTC_VR_HEIGHT=1.75` (yours, in metres) |
| 2 | **Hold your hands in front of you and look level, then up** | Hands and arms stay drawn (new in this build: they went missing before) | Proven, pictures | See "Known problems": `--set SOTC_VR_CULL_BACK=0` trades it back |
| 3 | Is the picture darker or flatter than last time? Look at the sky from inside the temple and outside | Some glow is lost inside the temple; outside it was there | Measured: a quarter darker at the start spot | The same switch |
| 4 | Look down at yourself | Chest, arms, legs. No face or head in view (fix from build `d25e03d2`) | Proven, pictures | `SOTC_VR_HIDE_HEAD` |
| 5 | Walk with the left stick while turning your head; walk backward | His body under you faces where your head has settled, not where the stick walks him | Proven, pictures and measured | `--set SOTC_VR_BODY=game` |
| 6 | Reach out, compare his hands with yours | His hands are where your controllers are; arms neither short nor stretched | Proven for typed heights | `SOTC_VR_ARM_SCALE`, `SOTC_VR_HEIGHT` |
| 7 | Squeeze a grip behind a shoulder | The sword comes out; the same again puts it away | Proven | `SOTC_VR_HOLSTER_SIZE=1.3` if the reach misses |
| 8 | Look at the sword in your hand | The blade runs along the controller's handle, straight out of the fist | Proven, picture | `SOTC_VR_WEAPON_TILT=15` tips it forward |
| 9 | Swing the right hand fast | One attack per swing. **Count any attack you did not mean** in 10 minutes: that is milestone 4's gate | Proven: 1 swing, 1 attack | `SOTC_VR_SWING_SPEED=4` if it fires by accident |
| 10 | Outdoors in the sun: hold the right hand still above your eyes | The sword is raised; the light is aimed with the left stick | Raise proven; the light never seen (indoors) | With the switch of row 2 on, the light's aim is untested |
| 11 | On a colossus, holding on with the left grip: right hand up 25 cm, then down 30 cm | He draws back, then stabs | Only on the ground with the check lifted; **no sigil was stabbed** | `--set SOTC_VR_STAB=anywhere` if it says "he stands on the ground" |
| 12 | Squeeze a grip at the left hip | The bow comes out; the same again puts it away | Proven | |
| 13 | **Bow on foot.** Hold the left hand out in front, bring the right hand to it, squeeze the right trigger (or grip): a buzz. Pull back, hold a second, let go | An arrow flies along the line from your right hand to your left. Ignore the orange sight | Proven: every arrow left along the hands' line; picture of where one struck | `SOTC_VR_BOW_NOCK=0.30` if the string is hard to take; `SOTC_VR_BOW_AIM=0` for the game's own aim |
| 14 | Squeeze the trigger with the bow out and the hands apart; reach to the left hip with the bow out | No draw. At the hip the bow is put away, and the string is not taken | Proven | The log gives each refusal with its distance |
| 15 | Away from Agro: a hand to your mouth, squeeze its trigger | Wander calls, Agro comes | Proven: 6 of 6 | A (Cross) also calls; misses are logged with the distance |
| 16 | **Stand still right beside Agro's flank, press Y** | The picture goes dark for about 2 s, then you sit on Agro, looking the way he faces | Proven, also with the head turned 40 degrees while getting on (run ride-16) | From a step away Y jumps: go closer and stand still. Not proven with the bow out: put it away first if Y does nothing |
| 17 | Ride: left stick forward, then left and right; A to spur; look around while riding | Forward rides straight, the stick turns him, the view turns with him, and looking around does not steer | Proven, pictures | `SOTC_VR_RIDE_TURN=0` if the turning view is uncomfortable; `SOTC_VR_RIDE_UP`, `SOTC_VR_RIDE_BACK` for the seat |
| 18 | Look down and ahead while riding | Agro's back, neck and head are there | Proven, pictures | |
| 19 | **Bow from the saddle**: take it at the left hip while riding, shoot as in row 13. Do not press A while holding the string | An arrow along the hands' line | Proven: 1 arrow in the saddle outside the temple, Agro coasting. Not proven while steering | A spur drops the draw: the game's rule |
| 20 | Y on Agro | Dark for about a second, then you stand beside him | Proven without the bow. With the bow out the dark is too short (0.3 s) | |
| 21 | Hold both sticks pressed in for 0.6 s | Third person, and back | Proven in milestone 2 | |

Controls that changed without being asked for, since the session of 2026-12-17: both grips are the game's grab (the
left one was L1); a grip squeezed while walking rolls him; the right hip is no holster; the right trigger and grip
are the string's while that hand is at the bow hand; a hand's trigger at the mouth is the call.

## Still owed

- Before the source goes public: `build/build.py` and `tools/run.py` hold this PC's port folder as their default
  path. It must become a setting.
- Git: nothing is committed (no name or address is set for git on this PC).
- The gates of milestones 1 to 5, all for the headset.
- The cause of the lost glow with the camera behind the head (above).
