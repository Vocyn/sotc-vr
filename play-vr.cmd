@echo off
rem Starts the VR build (milestones 2 to 5 and the fixes after the first session: docs\MILESTONE-5-FIXES.md) in the headset, with its own settings (run\vr) and the same memory card as play.cmd.
rem Before starting: put the Quest on and connect it to this PC with Virtual Desktop. The game finds the headset
rem through OpenXR on its own; SteamVR is not needed. With no headset connected the game says so in
rem run\vr\last-game.log and runs on the flat screen.
rem   play-vr.cmd                              the defaults
rem   play-vr.cmd --set SOTC_VR_WORLD_SCALE=1.5   a setting for this start (docs\MILESTONE-1.md, -2.md and -4.md list them)
rem   play-vr.cmd --set SOTC_VR_HEIGHT=1.75      your height in metres, if the headset's own measure is off
rem   play-vr.cmd --set SOTC_VR_VIEW=third        third person, as milestone 1 (or hold both sticks pressed in while playing)
rem   play-vr.cmd --set SOTC_VR_BUTTONS=old       the buttons as before (A Cross, B Circle, X Square, Y Triangle)
rem While playing: hold the left Menu button 1 s for the VR settings menu (recentre is its first row).
rem Climbing and the stab (docs\MILESTONE-6.md): squeeze a grip with the hand reached out or in the air to take hold; holding on, raise the sword hand and bring it down to stab.
rem Since 2026-12-19 (docs\MILESTONE-6B.md): holding on, pull a squeezed hand and he goes the other way by as much; the stab needs the right trigger held.
rem Since the third build of 2026-12-19 (docs\MILESTONE-6C.md): holding on, the view hangs from the hand that holds; only his arms are drawn then.
rem   play-vr.cmd --set SOTC_VR_BODY_SHOW=0       his whole body drawn always (1: only his arms while holding on, 2: only his arms always)
rem   play-vr.cmd --set SOTC_VR_CLIMB_SNAP=0      a grab no longer moves the hand onto what he took hold of
rem   play-vr.cmd --set SOTC_VR_CLIMB_LEDGES=1    ledges the new way too (run without the headset only)
rem   play-vr.cmd --set SOTC_VR_STALL_SECONDS=0   no stall watch (it writes what the game waits for after 3 s and 15 s without a frame)
rem   play-vr.cmd --set SOTC_VR_TEST_NO_FINISH=1   the camera routine is not run on to its end before the mod's step (as in 625c825f)
rem   play-vr.cmd --set SOTC_VR_CLIMB_BODY=0      holding on, his body is drawn where the game has it (not under you)
rem   play-vr.cmd --set SOTC_VR_CLIMB_SWAP=0      hand over hand: a hand that lets go before the other closes drops him at once (as before)
rem   play-vr.cmd --set SOTC_VR_OWED_AIR=0        after a let-go the view goes back onto his body in a quarter second, in the air too (as before)
rem Since 2026-12-20 (docs\MILESTONE-6E.md): B jumps where you look; hanging from a ledge, B while looking at the wall pulls you over.
rem   play-vr.cmd --set SOTC_VR_JUMP_GAZE=0       the jump goes where the stick points (as before)
rem   play-vr.cmd --set SOTC_VR_CLIMB_OVER_JUMP=1 hanging from a ledge, the hands pushed down press jump too (off by default: it jumped without being asked)
rem   play-vr.cmd --set SOTC_VR_OVER_STICK=1      the stick is passed on while he pulls himself over (as before)
rem   play-vr.cmd --set SOTC_VR_KEEPOUT_CATCH=0   the view is kept out of the fur at rest only (as before)
rem   play-vr.cmd --set SOTC_VR_WORLD_SIZE=0.9     the world a tenth smaller (the menu's World size row; 0.9 is about the size before 2026-12-20)
rem   play-vr.cmd --set SOTC_VR_EYE_UNITS=1.17     the old scale: his height, not his eyes, matched to the player's
rem   play-vr.cmd --set SOTC_VR_LEDGE_JUMP_WAIT=0  B pressed while a colossus swings you on a ledge is not kept for later
rem   play-vr.cmd --set SOTC_VR_CLIMB_PHYSICAL=0  the climbing of the build before (a pull pushes the game's stick)
rem   play-vr.cmd --set SOTC_VR_CLIMB_SEAT=0      holding on, the view follows his animated head again
rem   play-vr.cmd --set SOTC_VR_STAB_TRIGGER=0    the stab of the build before (any raise of the sword hand)
rem   play-vr.cmd --set SOTC_VR_CLIMB_HANDS=0   the grab and the climbing as before (any squeeze grabs, the stick climbs)
rem   play-vr.cmd --set SOTC_VR_CAM_FOLLOW=0    the game's own camera left alone (it no longer turns after the head)
rem   play-vr.cmd --set SOTC_VR_HEAD_LEASH=0.5     how far (metres) your head may lean from his body before the view is brought back onto it
rem   play-vr.cmd --set SOTC_VR_HEAD_LOCK=1        no leaning: the view never leaves his head (0: it is never brought back)
rem docs\MILESTONE-5-FIXES.md lists what changed after the first headset session and every new setting.
call "%~dp0tools\python.cmd" "%~dp0tools\run.py" vr %*
