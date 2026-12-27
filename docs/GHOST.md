# Ghost Versus Battle

The arcade's mode against another player's recorded run. Addresses are the Japan `main`'s (`tools/addrs/export.json` has the Export's).

## Where things are

| File | What |
|---|---|
| `src/ghost.h`, `src/ghost.c` | the store: who there is to race, their runs, coins, crowns, dress-up points, histories. Nothing else knows where a ghost comes from |
| `src/ghostmenu.h` | the screens (included by `menu.c`), `MENU_GHOST` up to the race and `MENU_GHOST_GET` after it |
| `src/car.h` `car_set_ghost`, `car_ghost_run` | the race: the recompiled "target" mode (EGameMode 8, `clRaceThread::initTarget`) |
| `src/app.c` | loads the run, starts the race, hands the result in |
| `src/ghostdb.h` | generated (`tools/ghostdb.py`): ramps, routes, the built-in ghosts and the first crown holders |
| `data/ghosts.bin` | the starter ghosts, packed from the player's own dump (`tools/ghostpack.py`, the conversion's `ghosts` step) |
| `save/ghosts/` | this machine's: `cards` and `<card id>-<area>.ghost` |

## The race

One rival, 300 s, on the ghost's ramp and route (`rate`, 0 to 1 along the ramp's route). The run is the arcade's own format (48 bytes a sample, 20 a second),
replayed by the arcade's own code: the ghost is a solid car that reacts to contact, and its pace shifts with the lead. A ghost without a run is driven by
the arcade's CPU. `car_run_ok` checks a run's sizes and byte sum before it reaches that code, which trusts it.

## Rules (`clRaceThread::finiTarget`)

- **Maxi Coins:** 1 for a win, 2 for a re-match won, 3 for a crown, 10 for the crown that completes all eight areas. Their screen is the arcade's: the coins (`data/coin.wpk`, the `coin` step) drop in front of the turning car, every hundredth turns into a bigger one. `MT3DX_GHOST_COINS="<won> <total>"` shows it by itself.
- **Dress-up points:** 1000 make a level. The base falls with the card's dress-up level (`level_to_point`); a stronger rival gives 1.5 times, a weaker one
  half, one more than three levels weaker none. A re-match or crown won gives 1.5 times. A loss gives half, or nothing against a weaker rival.
  The gem cars' (Gemballa) ladder has a part only every few levels: the port splits their points over the levels to the next part
  (`ghost_gem_gap`), and a full meter goes straight to it, so every full meter is a part at the arcade's pace.
- **Crown:** beating an area's holder takes it, if the run was recorded (the crown is defended by that ghost). Online, two players racing one
  crown at once: the first win in takes it; the other keeps the win and is offered a race against the new holder.
- **Ghost:** every race driven to the end, won or lost, replaces the card's ghost of that area. Retiring gives and keeps nothing.
- **Tutorial:** once a save, its pages can be skipped. Its race counts for the gauge and a coin, not for crowns or the history.

## Dress-up parts are earned

A card made since this mode starts with no parts; each level opens the next of the arcade's ladder (`DRESS_LADDER`). A card from before keeps every
part: the garage file's `cdress` line marks a card that has been through this, and one without it is raised to level 63 once. The R35s win no parts in the
arcade; theirs here (wheels and neons, the port's own) are open from the start.

An older build does not know `cdress` and drops it when it saves, so cards played there come back with every part open. It leaves `save/ghosts` alone.

## The port's own

- **Starter ghosts challenge you.** In the arcade a challenge means another player beat your ghost. With no other players, a starter ghost does it: one of
  the card's level, in an area where the card has a ghost, three battles or more after the last challenge, then one time in three, never twice running.
  Declined, it goes to the re-match list. `ghost_set_challenges(0)` turns it off (no setting shows it yet).
- **The cards on this machine race each other.** A card finds the others' ghosts by level, name and crown, and beating one puts a real challenge on it.

## The store, and a server later

The screens call `ghost_ask(q)` and then `ghost_poll(q)` until it is no longer `GHOST_WAIT`. Every answer is made at once today, but they handle both a
wait and `GHOST_FAILED`. A store that asks a server takes the same questions:

- `GHOST_Q_SUBMIT` sends what happened (the rival, the gap, the time, the card, the run) and the answer is the reward. The rules run in the store, so a
  server can decide them and the game only shows the answer.
- A player is the 64-bit id of the card (`ghost_card_id`: from when it was made and its car), the same on every build and copy of the save.
- A ghost says where it comes from (`source`) and has its run's length and checksum.

**A server must not trust a run or a result as sent.** The file check only finds damage, not a made-up run.

### Runs are checked before the replay

The arcade's replay code (`yt::CSampler::Load`) trusts the run it gets, and a bad one crashes the game. So the game (`car_run_ok`, `samples_ok` in
`src/car.c`) and the server (`runSamples`, `samplesOk` in `server/src/index.js`) both check the run first.

- **Header:** magic `0x70426a`, the areas (each under 74), the stage, the key and the sampling step (1 to 60; 0 divides by zero), the sample
  count, then 48 bytes a sample, then a byte sum.
- **Samples:** they are delta-coded (each byte is the running sum mod 256) and stored column by column (byte j of sample i at `j*n + i`). Each one
  is an `SSampleInfo070426`. Its seven floats (odometer, position, height, speed, wall, hit and +0x28) must be finite and in range. The int at
  +0x18 must be 0 to 16, and its area (+0x1c) one of the header's.

A run that fails is not used: the CPU drives that ghost. Every starter run in the Export and Japan data passes.

The server also checks that a car could have driven the run (odometer in mm, speed in mm/s):
- no sample over 125 m/s (450 km/h), and no jump along the road faster than that;
- the odometer keeps to the speed (no more than 5% of samples off by over 25 m/s);
- the average over the run under 95 m/s (342 km/h).

Every arcade run (1,223) and every run this port recorded pass: the fastest sample is 100 m/s and the fastest average 87 m/s. A run sped up by
30% or more, a jump or an odometer that runs ahead of the speed is refused. A run only a little faster than possible still gets through; the
moderation tools are for those. The server caps a run at 12,000 samples (10 minutes, twice the longest race), which keeps the whole check to a
few milliseconds.

### Car numbers on the wire

A server sees the arcade's maker numbers (local maker + `CARDB_MAKER0`), so every build means the same car: the Export build has no GEMBALLA and
numbers its makers from 1. `cardb_from_wire` maps them back. A maker the build lacks gets the Z33 stand-in, with colour and parts zeroed, as
versus already does. `server/src/cars.js` (the admin page's names) is made by `tools/cardb.py` in the same numbering.

## `save/ghosts/cards`

Text, rewritten whole with the last one kept as `cards.bak`. Lines: `crown <area> <id> <when> <defences>`, `card <id> <save> <coins> <gauge> ...`, and for
the card above: `raced`, `rematch`, `found`, `met` (who, area, metres, flag, when) and `metall <races> <wins>`. Unknown lines are skipped, a damaged
`.ghost` is named in the log and left out.

## Testing

- `test/ghost_store_test.c`: the store and the rules. `test/ghost_test.c`: the engine without a window. Building them is in each file's head.
- `MT3DX_GHOST_WIN=1|0` (the result, whatever happened), `MT3DX_GHOST_TUTORIAL=0|1`, `MT3DX_GHOST_SEED=n` (the same draws), `MT3DX_GHOST_CHALLENGE=1` (a
  challenge every time), `WMMT_GHOST_KM=x` (a short race), `MT3DX_GOTO=10` (the mode select), `MT3DX_GHOST_TAKEN=1` (with GOTO 10: the screen
  for a crown another card took during the race).
