# FilipHov FC (`filiphov.fc`)

Frame window counter for Geometry Dash 2.2091, Windows and Android64, Geode 6.0.0 or newer 6.x.

## Status

Compiles and packages for Android64 (test build with an unofficial NDK r29). The Windows build has not been compiled.
**Nothing has been run in the game.** Only the scan, import, key and website logic is tested.

## Build

With GitHub: push this folder (including `.github`) to a repository, open **Actions**, run
**Build FilipHov FC**, and download the `filiphov.fc` artifact. One `.geode` for Windows and Android64.

Locally (Windows): install Visual Studio 2022 (Desktop C++), CMake and the Geode CLI, then:

    geode sdk install
    git -C $env:GEODE_SDK checkout v6.0.0
    geode sdk install-binaries
    geode build

## Website and keys (do this once)

1. Make up a secret: at least 32 letters and digits. Never put it in a file in the repository.
2. GitHub: **Settings > Secrets and variables > Actions > New repository secret**, name `FC_SECRET`.
3. [Cloudflare](https://dash.cloudflare.com) (free): **Workers & Pages > Create > Worker**, paste `site/worker.js`, deploy.
4. In the worker's **Settings > Variables**, add `SECRET` (type Secret, the same value) and `DOWNLOAD_URL`.
5. Put the worker's address into `kSite` in `src/key.hpp`, then run the build.
6. Publish the built `.geode` in a GitHub **Release** and use its file link as `DOWNLOAD_URL`.
   Release files of a private repository are not public: use a second, public repository for them.

Keys last 24 hours from the moment they are issued. They are checked offline, so someone who
changes their PC clock or patches the mod can get around the check.

## Install

- Windows: copy `filiphov.fc.geode` to `<Geometry Dash folder>\geode\mods\`.
- Android: in game open **Geode > Mods > install from file** and pick the `.geode`.

Restart the game. F7 exists only on a keyboard; on a phone use **FC > Settings > Show counter**.

## Use

1. Open a level, turn on practice mode, pause, press **FC** and enter your key (once per game start).
2. **Record**, then play. Deaths rewind to the checkpoint. Recording ends when you complete the level or press **Stop**.
   Or **Import macro**: `.gdr`, `.gdr2`, `.gdr.json`, `.cml`.
3. **Scan**. It replays the level many times. Pausing pauses it.
4. **Play** shows rings and windows at each click. Turn on **ms / Hz** for the bottom readout.

CBF mode measures edges to 1/8 tick. Live recording in this mod is still whole ticks; sub-tick inputs come from imported macros.

## How a window is measured

Each press is moved one physics tick earlier at a time, then later, while all others stay fixed.
The window is the number of passing positions. 1 tick is 1 frame at 240 TPS, whatever your FPS is.

- Normal scan: survive until a set number of ticks after the next input.
- Deep Scan: survive until the end of the recording.
- `N+` means the scan range was reached, so the real window may be larger.

If the unchanged recording cannot be replayed, the scan stops and says so.

## Limits, compared with FB Frame Counter

- No live counting while you play by hand. Windows come from scanning a recording.
- Turn the Click Between Frames mod off; CBF mode here is separate and experimental.
- A practice recording across checkpoints may not replay exactly; the scan then says so.
- No .mhr, .echo, .ybot, .slc or .tcm import; no pathfinder, click sounds, video export or manual editing.
- Recordings and results are lost when you open another level or close the game.
- Scanning restarts the level for every trial, so long levels are slow.
- Levels with random triggers may not replay the same way. Noclip mods break scanning.
- Sounds and effects still play during a scan.
- Geode's own mod list can still edit settings before activation; they do nothing until unlocked.

## Test checklist (not yet done)

- [ ] Windows build passes; Android build loads on a phone
- [ ] Wrong or expired key shows an error; a good key is asked once per game start; Get key and Paste work
- [ ] Die several times while recording (hold through a respawn too), finish, then scan
- [ ] Import each format; CBF on and off; dual mode
- [ ] Record, scan and play a short level; check one window by hand in frame stepper
- [ ] Counter and circles look right at several scales and text sizes, with Colorful values and Animations on and off
- [ ] Change every setting and confirm the effect; restart and confirm it persists
- [ ] Repeat at 60, 240 and 1000+ FPS: windows must be identical
- [ ] Compare FPS with the mod on and off
- [ ] Run alongside your other mods
