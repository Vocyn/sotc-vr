# Shadow of the Colossus VR

> ### Your feedback and bug reports make this mod better
> This is an early alpha, and every report helps. If something breaks, feels wrong or makes you sick, or if you
> have an idea, please [open an issue](https://github.com/Vocyn/sotc-vr/issues/new/choose). Attach
> `run\vr\last-game.log` from the mod's folder (it is written each time you play), and say what you were doing
> and which headset you use. A short video of the problem helps a lot. Good experiences are worth hearing about too.

A first-person, motion-controlled VR mod for the
[Shadow of the Colossus PC port](https://github.com/GenissonEmilio/ShadowOfTheColossusPC). You see through
Wander's eyes, and his arms follow your controllers: you draw the sword from behind your shoulder and swing it, pull
the bow string back yourself, and climb a colossus with your own hands.

## [⬇ Download the mod (sotc-vr.zip)](https://github.com/Vocyn/sotc-vr/releases/latest/download/sotc-vr.zip)

Unzip it, double-click `install.cmd`, and it finds your port and builds the VR game, in about a minute. Nothing else
to install. You need the port 1.2.38 with your own disc imported first (below). All versions are on the
[releases page](https://github.com/Vocyn/sotc-vr/releases).
Every button and combination is on the [controls page](docs/CONTROLS.md).

New in v0.1.4-alpha: easier stabs from any position, swimming where you look, a bow on Agro that waits for you, a hands-only view, and many
fixes from player reports. Its latest parts have not been played in a headset yet ([newest notes](docs/REPORTS-2026-12-25.md)).

> **Early alpha.** It is made and tested on a Meta Quest 3 through Virtual Desktop, at the first colossus. A player on a PS VR2 has
> sent reports from as far as the thirteenth. Expect rough edges, and keep the flat game for anything you care about.

**No part of the game is in this repository.** The mod is source code only. `install.cmd` rebuilds the game on your
own PC from what the port made from **your own disc**, the same way the port does. Never upload the built
`game.exe`, the port's generated code or disc files: they contain Sony's game.

## What you need

- **Windows** 10 or 11, and a PC that runs the port well. The test PC has an RTX 5060 Ti and a Ryzen 5 9600X.
- **Your own copy of Shadow of the Colossus** for the PS2, **USA disc (SCUS-97472)**, as a disc image.
- **The port, version 1.2.38 exactly.** Newer versions of the port are not supported yet. Download
  `ShadowOfTheColossusPC-1.2.38-windows-x86_64.zip` from the port's
  [1.2.38 release](https://github.com/GenissonEmilio/ShadowOfTheColossusPC/releases/tag/v1.2.38).
- **A PC VR headset with an OpenXR runtime**: SteamVR, Virtual Desktop or Meta Quest Link. Tried so far: a Quest 3 on
  Virtual Desktop at 72 Hz, and by one player a PS VR2.

## Install

1. Unzip the port 1.2.38 and open `ShadowOfTheColossusPC.exe`. Import your disc and let the port finish building
   the game. Play it once flat to check that it works.
2. [Download the mod](https://github.com/Vocyn/sotc-vr/releases/latest/download/sotc-vr.zip) and unzip it anywhere.
3. Double-click `install.cmd`. It looks for the port in your Downloads, Desktop and Documents, beside the mod's
   folder and in `Games` folders. If it can't find it, a window opens to pick the port's folder (the one that holds
   `ShadowOfTheColossusPC.exe`). It builds the VR game into `build\out\vr` in about a minute, with the port's own
   tools, and offers a desktop shortcut.
4. Start your headset's OpenXR runtime, then double-click the **Shadow of the Colossus VR** shortcut (or
   `play-vr.cmd`).

To update, copy the old folder as a backup, then unzip a new version over it: your memory card and settings in `run` are kept. Run
`install.cmd` again afterwards.

Your memory card, settings and logs stay in this mod's `run` folder. The installed port is never written to. To play
flat with the mod's changes, use `play.cmd`.

## Controls

**[Full controls page](docs/CONTROLS.md)**: every button, gesture and combination, with the PS VR2 button names,
and the VR menu row that switches each one off.

| What you do | What happens |
|---|---|
| Left stick | Walk where you look |
| Right stick | Turn |
| Squeeze a grip behind your right shoulder | Draw or put away the sword |
| Squeeze a grip at your left hip | Draw or put away the bow |
| Swing the sword | Attack, one swing at a time |
| Bow out: hold the right trigger, pull back, let go | Shoot an arrow along the line of your hands |
| Hand to your mouth and squeeze a trigger | Call Agro |
| Squeeze a grip on a wall, ledge or a colossus's fur | Hold on. Pull with your hands to climb |
| Holding on with the sword out: hold the right trigger with your hand a bit up or out, then jab down or forward | Stab. Raising your hand and bringing it down works too |
| Swimming: left stick | Swim where you look (new in v0.1.4, not yet tried in a headset) |
| On a ledge: pull your hands sideways, or push the left stick | Move along the ledge |
| B | Jump where you look; get on and off Agro |
| A | Crouch, or hold on. On Agro: spur him (Y does too) |
| Left trigger | The game's action button: pray at a shrine to save |
| At a shrine's save questions | A answers yes, the left stick moves the cursor, B goes back (new in v0.1.3, not yet tried in a headset) |
| Press both sticks in | Switch between first and third person |
| Left Menu button, or X and Y together | Start (the game's pause menu) |
| Hold the left Menu button, or X and Y together, for 1 second | The VR menu: recentre, your height, world size, turning (snap or smooth), climbing and comfort options, quick save |

Most features have a row in the VR menu, so what feels wrong can usually be switched off there.

### PlayStation VR2 and other controllers

The buttons above are the Quest's. On PS VR2 (through SteamVR) A, B, X and Y should be Cross, Circle, Square and
Triangle, and the Quest's Menu button most likely becomes **Options** on the right controller, sent only as a short
click, so it can't be held for the VR menu. Hold **Square and Triangle together** (X and Y on a Quest) for 1 second
instead; a quick press of both is Start. This comes from SteamVR's own button mapping file and is not yet tried on
a PS VR2.

If the sword sits crooked in his fist, open the VR menu and change **Controller angle** until it lines up. You can
also start with a setting, for example `play-vr.cmd --set SOTC_VR_GRIP_PITCH=30` or
`play-vr.cmd --set SOTC_VR_TURN=smooth`.

## Known problems

- The fixes are tested at the first colossus only. The rest of the game is known from one player's reports.
- Rarely he comes off a colossus in a shake although you hold on and he has grip left.
- The game's own menus are shown on a flat screen in front of you.
- The sword does not yet land exactly where your blade hits.
- Wander's hands can glitch while riding Agro.
- His body can lag a little behind your view.
- Calf-to-ledge leaps on the first colossus miss more often than they should.

What was tried, measured and changed is written up milestone by milestone in [docs](docs), starting with
[PLAN.md](PLAN.md). The latest development notes are in [docs/STATUS.md](docs/STATUS.md).

## For developers

The port's folder comes from `port-path.txt` (written by `install.cmd`) or the `SOTC_PORT` variable. Any Python 3.8 or
newer works; `tools\python.cmd` runs the port's own (`compiler\toolchain\bin\python.exe`), as the play scripts do.

```
python build/build.py                        # the VR exe into build/out/vr (checks the port is 1.2.38)
python tools/run.py vr                       # play in the headset
python tools/run.py vr --fake                # the same without a headset (eye pictures to run/vr/dumps)
bash tools/checks/regress.sh build/out/vr/game.exe   # the eight checks run without a headset
```

The checks start from the port's save states, made with F5 in your own game (`run/states`). Save states hold the
game's memory, so they are never shipped or committed.

The port's folder comes from `port-path.txt` or the `SOTC_PORT` variable. `src/vr` is the VR module. `port/` holds
the mod's changed copies of three port source files; their changes are inside `#if defined(PS2X_VR)`. Headless test
tools and their switches are described in [tools/checks/README.md](tools/checks/README.md).

## Thanks

[legaiaflame](https://github.com/legaiaflame), the mod's main tester: colossus after colossus played on a PS VR2, with
35 reports, videos and logs. Much of what works today works because of them.

## Licence and credits

GPL-3.0, the same as the port ([LICENSE](LICENSE)).

- [ShadowOfTheColossusPC](https://github.com/GenissonEmilio/ShadowOfTheColossusPC) by GenissonEmilio: the port this
  mod builds on.
- PS2Recomp (ran-j) and Celosia (HenryKun55), which the port is made with.
- [sotc-vr](https://github.com/astromaddie/sotc-vr) by astromaddie: the stereo layer this mod started from, and the
  game's function names and addresses.
- [RDRVR](https://github.com/Disonomouss/RDRVR) by Disonomouss: its arm, holster, swing, horse-view and whistle
  designs were followed (no code copied; MIT notice in `thirdparty/RDRVR`).
- OpenXR headers by The Khronos Group (Apache-2.0, `thirdparty/openxr`).
- Ideas only, no code: cyberpunk-vr-port (dariulone), FRIK, Vivecraft, JKXR.

Shadow of the Colossus is a trademark of Sony Interactive Entertainment. This project is not made or endorsed by Sony.
