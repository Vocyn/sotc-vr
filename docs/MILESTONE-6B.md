# Milestone 6, second part: climbing rebuilt on the hands, and a stab that needs the trigger

**Status: superseded by the third part, [MILESTONE-6C.md](MILESTONE-6C.md). Build `97ac775b` was PLAYED 2026-12-19
about 14:00 (the player: "it works better but still unbearable": he dragged behind what he grabbed, his body got in
the way) and is kept at `build\out\vr-m6b`.** It had been tested without the headset only (scripted hands, from
save states). Build `dc71cfec` (the first part, [MILESTONE-6.md](MILESTONE-6.md)) was PLAYED 2026-12-19 11:45 to 11:53
and is kept at `build\out\vr-m6a`; `5e0dc05b` (played) is still at `build\out\vr-m5b`.

## What the session on `dc71cfec` showed

Read from `run\vr\session-2026-12-19b-dc71cfec.log` and the recording `run\vr\recordings\rec-20261219-115103-000.mkv`.

- **The stab fired on reaches.** In 160 s of holding on the sword hand "went up" 24 times and 7 became stabs. None of
  the 24 was above the head: all were between 25 cm under the eyes and 10 cm over them, which is where a hand goes to
  take hold. The old rule (the hand rises 25 cm with the right grip open) cannot tell a reach from a raise.
- **Pulling did not climb.** The pulls pushed the game's stick for 8945 frames and he hardly moved. The count the
  build printed ("the game began a climbing move") was the wrong one: that control mode (`9ec8`) is a slip and
  re-catch, and it happens with no stick at all.
- **Half the time on the colossus he was being shaken.** On fur: at rest 34.7 s, shaken 44 s, sword drawn back 13 s.
  The game climbs only at rest.
- **The headset's own recentre is fixed.** Four real recentres (turns of 67, 159, 172 and 123 degrees) were caught
  and carried; in the recording the view before and after is the same. A fifth "recentre" at start-up was the
  headset's first unsettled pose: now ignored for the first 130 poses.
- **The camera row turned its stick sense over twice** within seconds, in a state where the game's camera does not
  answer the stick. It is judged only while he stands or walks now.
- Seen in the recording and **not fixed here**: his own body in the view (cloak, hair) on foot and on the colossus;
  the hint text drawn small and skewed in the world; 41 to 50 frames a second on the colossus.

## What the player asked for (2026-12-19, after that session)

"unplayable, just redo the games climbing system ... make it wayy more responsive because i couldnt climb anywhere on
the collosus. can you make the climbing fully physical and not just the games preordained one. i feel like removing
the animations when climbing the colossus will make it better or at least make them work for vr, the sword would
constantly stab when i wanted to climb how do i even climb when holding a sword because every time i tried putting it
away to climb i would just stab", then "not just the colossus if you can rebuild the whole system".

## Climbing: how it works now (`CLIMB_PHYSICAL`, on; menu row "The hands move him where they pull")

Found by experiment on the running game (the runs are named so they can be repeated):

1. Writing his place while he holds on does nothing: the game makes it again every frame from the point he holds
   (runs `ng`). Moving his stored offset from that point does nothing either: the animation writes it every frame
   (runs `op`).
2. The game's stick does climb him: 3.5 to 4.7 m in 35 s, against about 1 m of drift with no stick (runs `st-*`,
   `ob0`). While it does, the game runs its surface slide, `xzfit` at `0x010EB858`, every frame, and hands it a
   speed that comes from the climbing animation.
3. That speed is the lever. Replaced with zero he stays put; replaced with 0.6 m/s that turns over every 6 calls he
   moves 1.18 of it along his own right and 1.06 of it along his own forward (up the surface), and nothing for the
   axis out of the surface (runs `al1` to `al3`). His axes come from his turn, read the other way round from the usual.

So, while a hand holds and he is at rest on fur or vines (control mode `9eb0`):

- every frame the holding hands' movement is added, the other way, to a distance his body still owes (a pull down
  of 10 cm owes 10 cm up);
- the view moves by that distance at once, so the hand keeps its place for that pull. A hand's move counts from
  1.5 cm on: a held hand's tremble does not climb him (with 1 cm of tremble on still scripted hands the stick was
  pushed for 92 of 1500 frames);
- the game's stick is pushed only while distance is owed (and 0.15 s after), which makes the game run its slide, and
  the slide is handed the owed distance as a speed (3 m/s at most). His body catches the view up within frames. From
  the start of a pull to the slide's first run with it: 1 frame on average, 2 at worst;
- with the hands still the stick is at rest and so is the game's climbing animation. He still drifts with the
  game's own slips when the colossus shakes him (see "Measured");
- the view keeps its place on his body as he hangs still (`CLIMB_SEAT`, on; menu row), where before it sat on his
  animated head and was thrown about by every climbing move and shake. In pictures of a shake the view now holds its
  place and **his own body, bow and once his head swing through it**: that is the price, and the row turns it off;
- the part of a pull that goes into the surface or away from it cannot be gone: it shows as a lean of up to 30 cm and
  fades in a fifth of a second;
- both arms stay on the controllers while he holds on (before, a holding hand's arm was the game's own, with its
  climbing and shaking animation).

While he is shaken (`9f40`, `9f58`) or the sword is back, the game has no slide to drive. Up to 60 cm of pull is kept
(the view moves with it at once) and his body goes there when the shake ends.

**Ledges are not rebuilt.** On a ledge's edge and in every other hold that is not fur (at rest, shaken, slipping or
stabbing), the climbing is the first part's, the one played on 2026-12-19: a pull pushes the game's stick. That got
him over a ledge twice in that session, and no save state hangs from a ledge to test anything new against. The
game's ledge routine needs its own lever, as the fur did.

The player's own left stick still climbs as in the game whenever the hands ask for nothing.

### Measured (scripted hands: 35 cm pulls, hand over hand, one every 2 s, from the calf state)

| Run | Pulls | He went | Notes |
|---|---|---|---|
| `h1` down, 30 s | 3.66 m | 3.06 m up the limb | 46 % of the time shaken |
| `up` down, 65 s | 5.14 m | 4.6 m up, then fell | the game's grip gauge ran out after 36 s of holding (read as 0.0 at the fall in the repeat, `k-up`) |
| `k-up` down, 36 s, 1 cm of tremble | 5.49 m | 3.44 m up, then fell | grip gauge 0.0 |
| `k-hold` no pull, 25 s, 1 cm of tremble | 0.16 m | 0.62 m up by the game's own slips | grip gauge 45 at the end |
| `h4` up, 30 s | 3.66 m | down 1.5 to 2.1 m, to the fur's lower end | once (`hc4`) he came off the end and dropped to the ground |
| `h3` left | 3.67 m | 2.5 m round the limb | |
| `h2` right | 3.67 m | 1.2 m | most of this pull pointed into the surface (the scripted head does not face it) |

Of each metre the slide was sent, he went 0.90 to 1.45 m that way by the slide's own before-and-after count (it has
the colossus's own carrying in it) and 1.00 m in the colossus bone's frame for the plain climb up. The bone's frame
is a poor ruler for the other directions (0.33 to 1.20 m): the fur is not rigid with any one bone.

**Does a holding hand keep its place on the colossus?** Not through shakes. The spot his body was on when a hand
took hold, followed on the colossus, against that hand (read at rest, the limb's turning left out): 0.30 to 0.34 m
apart on average and 1.3 m at worst, and as much with hands that never pulled (`k-hold`) as with hands that climbed
(`k-up`). So it is the game's slips during shakes, not the pulls. The view stays level by design, so a limb that
turns also moves the surface under a still hand.

**Holding on costs grip**, as in the game: about 36 s from full while climbing and being shaken on the calf.

In every one of these runs: sword raises 0, stabs 0.

### What is not done

- **Shakes still stop climbing**, about half the time on a walking colossus. The game's state machine decides them
  before its dangle routine is called (leaving that routine out, `SOTC_VR_TEST_NO_PENDULUM`, changed nothing: runs
  `np`). Where it decides is not found yet.
- **Shakes move him** under a held hand (above). Bringing him back to the hand after a shake is not built.
- **Ledges**: not rebuilt, see above. That the mossy wall on the way to the colossus climbs like fur is a guess from
  its control mode in the session log; no test state is on it.
- **His body's own climbing animation** (torso and legs) still plays while he moves; only the arms are free of it.
- **Past the fur's end** the game's own stick stops; the hands can pull him off it (seen once at the calf's lower
  end, a drop to the ground).

## The stab: the right trigger (`STAB_TRIGGER`, on; menu row)

Holding on with the sword out, the stab needs the right trigger: hold it, raise the hand (the sword goes back), bring
it down or let the trigger go (the strike). A raise without the trigger is a reach and is counted as one. While the
trigger is held on a colossus its own R2 is kept from the game.

To climb with the sword in hand: squeeze the right grip as with an empty hand. The grip holds, the trigger stabs.
The stab needs the right grip open, so hold on with the left hand while stabbing.

Scripted stab hands, from the calf state, ten rounds: trigger held, 9 or 10 strikes begun and 9 hits (also with 1 cm
of tremble on the hands); trigger never held, 0 stabs, the raises counted as reaches.

## New settings

| Setting | Default | Menu row | What |
|---|---|---|---|
| `SOTC_VR_CLIMB_PHYSICAL` | 1 | "The hands move him where they pull" | 0: a pull pushes the game's stick, as in the first part |
| `SOTC_VR_CLIMB_SEAT` | 1 | "Holding on, the view keeps its place on him" | 0: the view follows his animated head, as before |
| `SOTC_VR_STAB_TRIGGER` | 1 | "Stab only with the right trigger held" | 0: any raise of the sword hand, as before |

"Pull of the hand for a full move", "Seconds a pull keeps him climbing" and "How much a pull moves the view at once"
only act with `CLIMB_PHYSICAL` off (their rows say "Old climbing").

## Tests

Test settings added (none of them for play): `SOTC_VR_TEST_ON_BOSS=1` (his place in the frame of the nearest colossus
bone), `SOTC_VR_TEST_SLIDE=1` (what the slide was sent, frame by frame), `SOTC_VR_TEST_XZFIT=1`,
`SOTC_VR_TEST_XZFIT_VEL=<x>,<y>,<z>` and `SOTC_VR_TEST_XZFIT_ALT=<calls>` (a known speed handed to the slide),
`SOTC_VR_TEST_ROOTSCAN=1` (which root-motion routines run for him), `SOTC_VR_TEST_STICK_RAW=1`,
`SOTC_VR_TEST_NUDGE`, `SOTC_VR_TEST_OFFSET_PUSH`, `SOTC_VR_TEST_NO_PENDULUM=1`, `SOTC_VR_FAKE_CLIMB_Z`,
`SOTC_VR_FAKE_CLIMB_ALT=<s>`, `SOTC_VR_FAKE_STAB_TRIGGER=0`, `SOTC_VR_FAKE_JITTER=<m>` (a hand's tremble on the
scripted hands).

On an earlier test build (`20140faf`, before the tremble margin, the steady view and the ledge fallback went in;
one run at a time, no headset): stab with the trigger over
ten rounds 9 hits of 9 charges (10 of 10 with the new climbing switched off; one short run of four charges had 2
hits, the installed `dc71cfec` 5 of 5 on the same run: shakes fall differently from run to run); stab hands without
the trigger 0 stabs, 6 reaches; bow 5 draws, 6 arrows; sword 5 swings on foot; menu: both new rows toggle, the camera
row saves, quick save and quick load taken; the headset's recentre simulated and carried; running with the head
turned through four quarters, the stick's sense turned over 0 times; the old climbing with the new one off still
runs. No crash line in any log.

On the test build of the installed source, with 1 cm of tremble on the hands: the runs `k-hold` and `k-up` above;
stab over ten rounds 10 strikes begun, 9 hits, the stick pushed for 0 frames.

On the installed `97ac775b` (tremble on): scripted climb 2.88 m up for 3.88 m of pulls in 25 s with 0 stabs; stab 6
hits of 6; bow 2 draws, 3 arrows; sword 3 swings; the three new menu rows toggle. No crash line. Not rerun on it:
the recentre, camera and old-climbing runs of the earlier set.

## What to try, in order

1. On the first colossus's calf: squeeze a grip on the fur, pull the hand down. He should go up by as much as the
   hand came down, at once. Hand over hand. During a shake nothing climbs; the pull is kept and done after it.
2. Sideways and down the same way.
3. With the sword out: hold on with the left hand, hold the right trigger, raise and bring down. Then reach about
   with the sword hand without the trigger: no stab.
4. The mossy wall and the ledges on the way to the colossus: the wall may climb like fur (a guess); the ledges climb
   as in the build before.
5. If his body swinging through the view in a shake is worse than the view being thrown about: menu row "Holding on,
   the view keeps its place on him" off.
6. If it is worse than before: the menu row "The hands move him where they pull" off gives the first part's climbing
   back, and `build\out\vr-m6a\game.exe` is the build played on 2026-12-19.
