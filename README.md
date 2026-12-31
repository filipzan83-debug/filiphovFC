# FilipHov FC (`filiphov.fc`)

Frame window counter for Geometry Dash 2.2091, Windows, Geode 6.0.0 or newer 6.x.

## Status

**This source has not been compiled against the Geode SDK or run in the game.**
Only the platform-independent scan logic (`src/core.hpp`) is tested. The 1.1.0 visuals have never been seen on screen. No `.geode` file is included.
Treat the first build as the first compile check.

## Build

With GitHub (nothing to install): push this folder to a repository, open **Actions**, run
**Build FilipHov FC**, and download the `filiphov.fc` artifact.

Locally (Windows): install Visual Studio 2022 (Desktop C++), CMake and the Geode CLI, then:

    geode sdk install
    git -C $env:GEODE_SDK checkout v6.0.0
    geode sdk install-binaries
    geode build

## Install

Copy `filiphov.fc.geode` to `<Geometry Dash folder>\geode\mods\` and restart the game.

## Use

1. On the main menu, enter the activation code `ganrbx809`. This is a local gate, not security.
2. Open a level, turn on practice mode, pause, press **FC**.
3. **Record**, then play. Recording ends when you die, finish, or press **FC**.
4. **Scan**. It replays the level many times. Pausing pauses it.
5. **Play** shows rings and windows at each click.

`F7` shows or hides the counter. All settings are under **FC > Settings**.

## How a window is measured

Each input is moved one physics tick earlier at a time, then later, while all others stay fixed.
The window is the number of passing positions. 1 tick is 1 frame at 240 TPS, whatever your FPS is.

- Normal scan: survive until a set number of ticks after the next input.
- Deep Scan: survive until the end of the recording.
- `N+` means the scan range was reached, so the real window may be larger.

If the unchanged recording cannot be replayed, the scan stops and says so.

## Limits, compared with FB Frame Counter

- No live counting while you play by hand. Windows come from scanning a recording.
- No Click Between Frames / sub-tick timing. Turn CBF off.
- No macro import, pathfinder, click sounds, video export or manual editing.
- Recordings and results are lost when you open another level or close the game.
- Scanning restarts the level for every trial, so long levels are slow.
- Levels with random triggers may not replay the same way. Noclip mods break scanning.
- Sounds and effects still play during a scan.
- Geode's own mod list can still edit settings before activation; they do nothing until unlocked.

## Test checklist (not yet done)

- [ ] Builds with SDK 6.0.0
- [ ] Wrong code shows an error; right code unlocks; stays unlocked after restart
- [ ] Record, scan and play a short level; check one window by hand in frame stepper
- [ ] Counter and circles look right at several scales and text sizes, with Colorful values and Animations on and off
- [ ] Change every setting and confirm the effect; restart and confirm it persists
- [ ] Repeat at 60, 240 and 1000+ FPS: windows must be identical
- [ ] Compare FPS with the mod on and off
- [ ] Run alongside your other mods
