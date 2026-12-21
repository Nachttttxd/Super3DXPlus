# Testing

## Test hooks of the player

Set as environment variables (they do nothing unset, and silence the sound unless `MT3DX_AUDIO` is set):

| Variable | What it does |
|---|---|
| `MT3DX_LOG=1` | log to stderr as the player runs (frame lines, the versus' events) |
| `MT3DX_STAGEFX_LOG=1`, `MT3DX_STAGEFX_PIN`, `MT3DX_STAGEFX_FWTEST`, `MT3DX_LAMPTEST`, `MT3DX_NO_FIREWORKS`, `MT3DX_NO_SMOKE`, `MT3DX_SMOKETEST`, `MT3DX_ORVISTEST`, `MT3DX_ONCOMER`, `MT3DX_ONCDBG` | the moving scenery's (`docs/STAGEFX.md`) |
| `MT3DX_AUTOSTART=n` | press START each second from n seconds on |
| `MT3DX_GOTO=n` | after START go straight to menu screen n (the `MENU_` enum in `src/menu.h`; 36 is the versus' lobby, 17 the story's tuning screen), with `MT3DX_OWNSEL=<n>` the card in hand |
| `MT3DX_SCRIPT="screen:step;..."` | steps by screen: `@OK`, `@DOWN`, `@LEFT`..., or a tap `x,y`; a `+` repeats until the screen changes (`platform/sdl2/main_sdl.c`) |
| `MT3DX_SHOT=s,s` `MT3DX_SHOT_DIR=dir` | the frame as `shot_<s>.ppm` at those seconds |
| `MT3DX_AUTOQUIT=s` | leave after s seconds |
| `MT3DX_BLACK=n` | the PC player's BLACK LEVEL (0..10) for this run, whatever the option says |
| `MT3DX_SHAKE=n` | the CAMERA SHAKE (0..10) for this run, whatever the option says |
| `MT3DX_SRGB_KEEP=1` | (Windows) leave the driver's `GL_FRAMEBUFFER_SRGB` as it is, to compare pictures with and without the game switching it off |
| `--angle` (or `MT3DX_NOGL=1`) | (Windows) use the bundled ANGLE instead of the driver's OpenGL ES: the log says "window made through EGL". `MT3DX_NOGL=1` or `2` | (Windows) skip the first window attempt to test the fallback: 1 goes on to the bundled ANGLE, 2 also hides it to see the "no OpenGL ES" message box |
| `--native-gl` (or `MT3DX_NATIVE_GL=1`, or a `native-gl.txt` beside the exe) | (Windows) keep the driver's own OpenGL ES, as OPTIONS > DISPLAY > GRAPHICS API > OPENGL does (every card starts on ANGLE otherwise; a build with `WMMT_NO_AUTO_ANGLE=1` never does by itself) |
| `ANGLE_DEFAULT_PLATFORM=vulkan` or `d3d11` | (Windows) ANGLE's backend for this run, over the GRAPHICS API option; the log's `GRAPHICS API:` line says what it got. Vulkan needs the bundled `vulkan-1.dll` beside the exe (ANGLE does not look in System32) |
| `MT3DX_INTERP=0\|1` | force smooth motion off or on for this run (it is otherwise on for a screen that is not 60 Hz and in every versus race, unless OPTIONS > DISPLAY > MOTION INTERPOLATION is off) |
| `MT3DX_FAKE_HZ=n` | (PC player) run as on an n Hz display without one: no vsync, paced in software to n frames a second, smooth motion on in races (40 shows a slow screen, 144 a fast one). `MT3DX_INTERP_LOG` buffers its output for this, as a line a frame to an unbuffered stderr cost 20 ms |
| `MT3DX_STORY_N=<n>` | the story's rival select plays episode n (0 the first; "chapter 103" is 102) whatever was chosen: with race_run.ps1's story path, a given race's course, rivals and stage effects (`WMMT_PILOT_BIAS=0.15` gets episode 102's self-driving car past the truck it sticks behind) |
| `MT3DX_FULLTUNE=1` | the race's car fully tuned and balanced (power 17, handling 17), whatever the card has: a self-driving test car that keeps up; 10 to 24 sets that power level |
| `MT3DX_VWHEEL="<s>:AX<n>=<v>;<s>:B<n>"` | a virtual steering wheel, its forces logged (`docs/INPUT.md`, "The virtual wheel") |
| `MT3DX_KMLOG=1` | a race's km left, the car's place and the clock every second (`km:` lines): to find when a run reaches a given point, for `MT3DX_SHOT` and `MT3DX_SHOT_BURST` |
| `MT3DX_NOCULL=1` | every map chunk drawn whatever its distance and the view: two runs of the same self-driving race, with and without, show whether something is missing because of the culling |
| `MT3DX_NO_FLARE=1` | without the night maps' fake bloom (render.c render_flare, the arcade's clFlare), whatever GRAPHICS > NEON GLOW says, to compare; the log's `render_flare:` line says which buffers it made |
| `MT3DX_NOCORE=1` | the maps' blended scenery (trees, power towers, fences, frosted walls) without its solid core pass: drawn in the old way, all blended in pack order, to compare |
| `MT3DX_HQ_STEP=<s>:<level>[,<s>:<level>...]` | render_hq's level (0 to 9: the frame's size, MSAA, bloom, NEON GLOW, the last frame's reflections; `src/render.c` HQ_LEVEL; on a Mali or with DYNAMIC RESOLUTION off 0 to 4, effects alone, HQ_FX) set at the race's second s, as the frame rate's governor does on a slow device: what changes on screen when it steps (Android: in test.env) |
| `MT3DX_GOV_SLOW=<s>` | the frame rate's governor counts every race frame slow until second s, so it steps down (the perf log's `render_hq level` lines), then back up once the frames are fine again (20 s a step) |
| `MT3DX_NOBREAK=1` | a 60 Hz race that falls into catch-up (a frame late, the next running two steps and late again) stays there, as before: without the one-step frame that gets it back to 60 (the log's `frame rate: ... one step this frame`) |
| `MT3DX_HK_ARROW_SPEED=x` | Hakone's arrow boards' chase at x times the rate of its keys in the arcade's file (0.1 s a step); 0.5 by default, as 1 looked far too fast. The log says the rate |
| `MT3DX_STORY_KM=<km>` `MT3DX_STORY_WIN=1\|0` | a story race of this many km, and its result forced to a win (or a loss), to see the end sequence: the result, the tuning points, the tuning work, the mileage |
| `MT3DX_STORY_UNITS=<n>` | the units of the story's tuning gauge a win earns (20 fills it, and the tuning screen, the tuning work and the mileage tally follow) |
| `MT3DX_STORY_STREAK=<n>` | the story win streak shown with a won (cleared) episode: 2 to 99999 shows the result's "N WINS" |
| `MT3DX_OWNSEL=<n>` | the card in hand is this garage car when a race starts with none (the mileage counts for it) |
| `MT3DX_VSPAUSE=<n>` | a versus race is paused at its frame n and left after 10 s (the pilot drives the car meanwhile: the log's `versus: paused, the pilot drives...` and `the pause is left` lines) |
| `MT3DX_RANK_TEST=<ms>` | a run of this time on course 0 is added as the player's own through the code a finished run takes (docs/RECORDS.md): it shows in the ranking and in `records/my-times.rec`; `MT3DX_RANK_TEST_CAR=<text>` makes it the first car whose name has the text (the Supra by default) |
| `MT3DX_RANK_DEMO=<n>` | the attract mode's ranking opens on round n's course (`ORDER_TO_COURSE`'s place; 8 Nagoya, 9 Osaka); the log names its id, slot and rows. With `MT3DX_SCRIPT='3:@OK'` the boot skips to the title, the ranking follows |
| `MT3DX_TA_START=<area>,<mm>` | the time attack starts at that area and distance, its goal 2 km on: where a road runs, how long an area is (the log names it) |
| `MT3DX_RANK_TEST_SLOT=<n>` | with `MT3DX_RANK_TEST`, the test run goes to that ranking slot (15: Hakone Outbound, the port's own) |
| `MT3DX_CARD_TEST=<ms>` `MT3DX_CARD_TEST_COURSE=<n>` | the open save's course 0 best (or course n's: 12..15 issue 73's four, kept in `best` lines after the car lines) is read (and logged), then set to this time and kept in `records/card<n>.dat`: a second start reads it back |
| `MT3DX_LOADER_THREAD=0\|1` | (the macOS player has it on by default; the others off) the loading thread: loads the cars and tracks in the background while you browse (fewer hitches in races, a slower first load). The macOS DEBUG OPTIONS has a BACKGROUND LOADING row; this and `--loader-thread` win over it |
| `MT3DX_WARPTEST=<n>` | the car is put back at its first point at the race's frame n, at its speed, as a cutscene's restart does: the gear must stay (issue 41) |
| `MT3DX_SKLOG=1` | the first-person lock's state every 6th step (`sk:` lines): where the arcade's camera is against the car (off), the lock's rest place, how far off and how rolled the view is (smooth motion's roof view only). A 10-in-a-row run `MT3DX_SCRIPT='10:@RIGHT;10:@OK;0:@OK+'` with `MT3DX_GOTO=10 MT3DX_ROOF=1 MT3DX_INTERP=1` shows the rival introductions' restarts |
| `MT3DX_VSBOXTITLE=<id>` | every other player's box in a versus race shows this title (17 is a two-line one: "Memories/with my Father") |
| `MT3DX_TITLE=<id>` | the race plate shows this title (1781 is the Japan build's 連荘キング: its キ and グ were the ones to draw wrong) |
| `MT3DX_INTERP_LOG=n` | log n frames of a race from its 120th: the frame's length, the time it moved the picture by, the steps run, the blend, the drawn car's and camera's place and the eye-to-car distance |
| `MT3DX_FRAMELOG=n` | (PC player) every race frame's length and where it went (the app's frame, the swap, the hold), n frames from the 600th; `MT3DX_HITCH=<ms>` logs each frame that took longer, and every 600 frames a `frames:` summary (the frame rate, the longest frame, the swap's and the hold's average: a swap of most of a refresh every frame is a driver that waits for the screen), as DEBUG OPTIONS > FRAME-TIME LOG does with a limit of one and a half frames |
| `MT3DX_GPUTIME=1` | twice a second in a race a glFinish and how long the GPU took to catch up, with the speed and the radial blur; `MT3DX_FINISH=1` waits for the swap in smooth motion (it made things worse; FRAME PACING > GPU WAIT does it in every frame) |
| `MT3DX_GPU_SAMPLE=0` | no `gpu sample` in perf.log: its glFinish, in a frame that ran long anyway, made the next one late too (a hitch in pairs on the Retroid's low latency test) |
| Android: `MT3DX_LOWLAT=1` (test.env) | each frame waits for the next refresh (the Choreographer), so no frames queue ahead: a press is on screen about 15 ms sooner on a 60 Hz Retroid; each frame late by a refresh logs a `lowlat late:` line with its parts' times. `MT3DX_HINT=1` adds Android 13's performance hint for the game thread (the Retroid Pocket 5's has none: "HAL Support: false") |
| `MT3DX_LEAVE_AFTER=n` | leave a race for the menus after n seconds, as the pause menu's YES: several races in one run with `MT3DX_SCRIPT="0:@OK+;0:@OK+;..."` |
| `MT3DX_SHOT_BURST=<s>:<n>` | save n frames in a row from second s as `burst_<k>.ppm` (how motion looks frame to frame) |
| `MT3DX_CAMTOGGLE=<n>` | presses the camera key at the race's frame n (with `MT3DX_INTERP_LOG` to see the view change frame by frame) |
| `MT3DX_FAKE_AMD=1` | (Windows) act as if the card were an AMD one: the player starts again on ANGLE, and the new log (the old one is `log-prev.txt`) says "ANGLE chosen automatically". No effect now: every card starts on ANGLE, and one asked onto the driver's own OpenGL ES is not checked |
| `MT3DX_NOREADY=1` | a `MT3DX_VSAUTO=join` player does not click READY |
| `MT3DX_CALLTEST=km` | show the "Remaining km" callout (3 or 5) at a race's start and again every 4 s |
| `MT3DX_DRAG=<s>:<x>,<y>,<x2>,<y2>;...` | a left-button drag (a swipe) from one place to the other at those seconds, in window pixels (a hidden window is 1600x1200): the long option lists scroll by it |
| `MT3DX_AUTODRIVE=1` `MT3DX_AUTODRIVE_KMH=n` | hold the accelerator in a race (below n km/h) |
| `WMMT_PILOT=1` `WMMT_PILOT_BIAS=x` `WMMT_PILOT_LOG=1` | the arcade's own pilot steers (with `MT3DX_AUTODRIVE`); BIAS adds a steady steering offset (about -0.05 or 0.05) to hug a lane and clear the centre dividers; LOG prints the pilot's numbers every 2 s |
| Android: `VKGL_MALI=1` `MT3DX_FAKE_LOST=<frame>` (test.env) | the Vulkan layer as on a Mali GPU (issue 117); the GPU taken as lost at that frame: the message, then the fixed resolution at the next start (delete `gpu_lost` after) |
| Android: `test.env` in the save folder | `KEY=VALUE` lines set as environment variables at start (`MT3DX_AUTODRIVE`, `MT3DX_AUTODRIVE_KMH`, `WMMT_PILOT*`); the menus are driven with `adb shell input gamepad keyevent`. Delete the file after a test: it makes the car drive itself |
| `MT3DX_VSAUTO=host[:n]\|join` | host a LAN game and start it once n machines are in, or join the first found |
| `MT3DX_VSAWAY=<k>:<s>:<s>[:<car>]` | a joined versus player goes out of the lobby (k 1 CHANGE CAR, 2 CUSTOMIZE CAR) after the first number of seconds there, and back after the second; CHANGE CAR takes garage car `<car>` (1..). `MT3DX_VSAUTO=join` readies only after it. With `tools/test/vs2.ps1 -SaveFrom <a save with cars> -Client 'MT3DX_VSAWAY=1:3:8:2'` the host waits for it (the log's `versus: CHANGE CAR from the lobby` and `back in the lobby`) |
| `MT3DX_CARPICK=<text>` | the race is driven in the car whose name has this text (its first colour), whatever the card in hand is: `FD3S`, `SE3P`, `Lancer`, `3.8RS` (the log's `test: the race's car is` line); a versus profile names it too, so a test player enters the lobby in it |
| `MT3DX_CARPICK_COLOR=n` `MT3DX_CARPICK_CC=n` `MT3DX_CARPICK_AERO=n` | with `MT3DX_CARPICK`: its colour n, special colour n (1..10, 0 none) and aero set n (0..3). The last two are the card slot's and stay in the save: use a copy |
| `MT3DX_CUTTEXT=<id>` | every story in-race line shows `tools/storycut_texts.txt`'s text id (190: a three-row line, to check where it sits) |
| `MT3DX_PAUSEAT=<n>[:<k>]` | the pause pressed at a race's frame n; k 0 CONTINUE, 1 RESTART, 2 EXIT decided 3 s later, 10 + k chosen and left up (for screenshots); none: it stays up |
| `MT3DX_TIMER=0\|1` | TIME LIMIT for this run, GAMEPLAY's and versus' own (0: the time held at 999; a versus host's goes to every player: the log's `race: TIME LIMIT off`) |
| `MT3DX_ALLOUT=0\|1`, `MT3DX_VSTRAFFIC=n` | a versus host's GO ALL OUT; its traffic: 0 none, 1 ARCADE, 2 LIGHT, 3 NORMAL, 4 HEAVY, 5 EXTREME (every player's log has `versus: no traffic` or `versus: traffic density`) |
| `MT3DX_VSKM=n` | a versus race of n km (short, to test the flow) |
| `MT3DX_VS_LOADSLOW=<s>` | this machine loads a versus race s seconds late, so the others wait for it (`tools/test/vs2.ps1 -Client 'MT3DX_VS_LOADSLOW=5'`) |
| `MT3DX_NETLOG=1`, `MT3DX_NET_LAG=ms` | the netcode's measurements; an artificial lag on received packets |

## Versus on one PC

`tools/test/vs2.ps1` starts two or three players on this PC (a host and clients that drive themselves), logs and screenshots in
`build/test-runs/<name>-<role>`:

```powershell
powershell -File tools\test\vs2.ps1 -Players 2 -Km 1 -Quit 150 -Shots '60,90'
```

Per-player variables go in `-Host_` / `-Client` / `-Client2` (`'MT3DX_AUTODRIVE_KMH=120;MT3DX_AUTOQUIT=60'` to have one slow down or leave).
`-Players 1 -Expect 2` waits for a second machine (another PC or a Pi) to join. Do not rebuild the player while a test runs (the file is in use).

## The C tests (`test/`)

Desktop programs that exercise the physics and the story's start without a window: `physics_sweep.c` (every car on three courses),
`story_start_test.c`, `story_rival_race.c`, `rival_test.c`, `ten_test.c`, `vs_test.c`, and `hudshot.c` / `menushot.c` (screenshots through a stub GL).
They are built by hand against `src/` (see the head of each file) and need the generated sources.
