# Changelog

All notable changes to Moment Replays are documented here.

## v2.1.1 — Windows native plugin

- Overview: in longer languages the line with your save keys no longer gets cut off; a key combination stays together on one line.

## v2.1.0 — Windows native plugin

- New settings window with six pages: Overview, Saving, Naming, Auto scene, Sounds and General. Every change applies at once.
- Overview shows whether clips can be saved right now, and the fix when they can't; the latest clip with its marks, and the clips before it.
- Saving has every key in one place, OBS's own Save replay and recording keys included, with the replay length, the short clip and the folders.
- Auto scene: live previews of both scenes, a scene per game, games added by hand, and the wait before going back to Desktop.
- Features that only Moment Player shows carry its logo.
- The Extra hotkeys switch is gone: its keys always work. Where it was off, its three keys are cleared once, so nothing starts working by surprise.

## v2.0.10 — Windows native plugin

- "Second folder" is now called "alternative folder" in every language. Your keys and folders stay as they are.
- Short clips work with MKV replays (the cut failed there).
- MKV and fragmented MP4/MOV clips: the clip info has the clip's real length, so marks sit where they were pressed, and it is written at once instead of after 10 seconds.

## v2.0.9 — Windows native plugin

- The short clip no longer needs ffmpeg.exe: it is cut with the FFmpeg libraries OBS already ships (OBS 30 and later). ffmpeg.exe in PATH is only a fallback now. The clip starts at the keyframe at or before the cut, so it can be up to one keyframe interval longer than asked.
- Hotkeys page: a slider for the short clip's share of the replay, Browse buttons for the second folder and the recordings folder, OBS's own recording key shown dimmed.

## v2.0.8 — Windows native plugin

- Checks for updates every 6 hours while OBS runs, not only when OBS starts. OBS often stays in the tray for days; a fix found only at startup started working after two OBS restarts, now after one.

## v2.0.7 — Windows native plugin

- Fixes replays stuck on one frame. When the graphics driver resets (a hung GPU, error 887A0006 in the OBS log), OBS recovers only while its preview is on screen. Running in the tray, it kept recording the last frame until it was restarted, and the preview came up broken. Moment Replays now notices the reset within seconds and has OBS recover by itself.
- Game/Desktop auto-switching no longer re-hooks a running game when the check for another OBS answers late. Each of those re-hooks could trigger such a reset.

## v2.0.6 — Windows native plugin

- The replay buffer starts by itself when OBS opens, whichever way OBS was opened. Before, OBS only started it from a shortcut with `--startreplaybuffer`, so an OBS opened from the Start menu could not save replays until the buffer was started by hand.
- New setting **Start the replay buffer with OBS** on the Updates page, under OBS start; on by default.
- Nothing is started while the scenes have no video source, and a buffer you stop stays stopped until OBS is opened again.

## v2.0.5 — Windows native plugin

- New audio source **Moment Audio (one program, or all but one)**: records the sound of one program alone, or all PC sound except that program. With two of them a program such as Discord stays out of the main mix and gets an audio track of its own.
- The program is found by its process name, so it is recorded while minimized to the tray, and picked up again after it restarts.
- Requires Windows 10 version 2004 or later.

## v2.0.4 — Windows native plugin

- Closing OBS with automatic Game/Desktop switching enabled now restores your original Game Capture settings without restarting the capture hook during shutdown.
- If you cancel the close, the active game stays captured and the replay buffer can continue recording it.

## v2.0.3 — Windows native plugin

- With automatic Game/Desktop switching enabled, the selected Game Capture follows the foreground game in windowed and fullscreen modes. Switching to another recognized game updates the capture target automatically.
- Recognizes common game-engine windows, game installation files and fullscreen windows. Browsers, chat apps and applications on the exclusion list are skipped. Games with unrecognized custom windows can still be selected explicitly in OBS.
- Restores the source’s original capture settings when you turn off automatic scene switching.

## v2.0.2 — Windows native plugin

- Automatic Game/Desktop scene switching remembers the selected Game Capture by its OBS source ID. You can rename it, restart OBS or give another source its former name without losing the selection.
- When an old configuration refers to a missing source name, Moment Replays finds the only visible Game Capture in the configured game scene, including captures inside groups and nested scenes. If several are visible, choose the intended source once in **Tools → Moment Replays → Moments**.

## v2.0.1 — Windows native plugin

- Reuses key-state results for game inputs and overlapping Save Replay bindings through a fixed-size cache. The game sampling target remains 250 Hz.
- Ignores out-of-range Windows virtual-key codes when loading hotkey bindings.
- Packages the Windows x64 plugin for OBS 30 and later, with automatic updates for existing native plugin 2.0 installations. The [v1.11 script](https://github.com/Arkanoidvfx/Moment_Replays/releases/tag/v1.11) remains available separately.

## v1.11
- *Check for updates* shows how the check ended (up to date, installed, available and why not,
  or failed) right after the press, instead of "Checking for updates..." until the panel was reopened.

## v1.10
- **Six languages** — the panel, the hotkey names in OBS and the status texts are in English,
  Russian, Simplified Chinese (Mandarin), Cantonese (traditional characters), Hindi and Japanese.
  Hotkey names follow the panel's language; the keys you set stay.
- *Record key presses* shows a picture of the keys as Moment Player draws them over a clip.

## v1.9
- **The script updates itself** — when OBS starts it downloads a newer release into its own
  folder, after checking every file's SHA-256, and uses it from the next OBS start. Nothing
  is replaced if a file is damaged or the new script cannot load. Releases before this one
  still need one manual update.
- **Settings survive a reinstall** — the script keeps a second copy of its settings in
  `%APPDATA%\Moment Replays`; a script put into a new or emptied folder starts from it.
- **Hotkeys are part of the settings** — the script's five keys are saved in its settings
  file too, so a new scene collection or a reinstall gets the keys you had, not the defaults.
- Settings that OBS did not hold itself (set in the settings file only) are no longer reset
  to defaults the first time OBS saves.

## v1.8
- **Sound volume** — a slider and a test button in *Sounds*. The default is 40 %, quieter than
  before; 100 % plays the files at their own volume.
- **Clip folders** — the panel starts with the one folder most people need and shows where the
  next clip will be saved; everything else is behind *More folders* (hidden settings keep
  working). Folders that are missing, can't be written to or are on the wrong drive get a red
  line. A folder on the wrong drive is no longer replaced silently: your choice stays, and clips
  stay in the OBS recording folder until it is fixed. The `Other` list moved here from
  *Naming rules*.
- **Folder guide** — [English](FOLDERS.md) and [Russian](FOLDERS.ru.md), with a button in the panel.
- A links folder that can't be created no longer makes a saved clip count as failed.
- **Key recording costs less** — 250 checks a second only while the game is in front, 50 otherwise.

## v1.7
- **Clip info inside the MP4** — the game, timeline, markers, audio tracks and encoder
  settings (schema `moment.clip/1`) are now stored in the clip itself, in its standard
  `synopsis` tag, instead of a separate file. The media data is never moved, and a write
  that is cut off or fails leaves the clip playing as before. Anything that isn't a
  finished plain MP4 still gets `<clip>.moment.json`, as in 1.6. Recordings are handled
  after OBS has finished writing the file (up to 10 s). Toggle: *Store clip info inside
  the clip* (on by default).
- **Accurate clip times** — a clip's end is now taken from when its save was *requested*
  (plus the few frames OBS still adds), not from when OBS reported it saved (0.2–0.4 s
  later with NVENC, over 1 s with x264), so `F8` marks no longer sit too early. The
  request time comes from the script's own hotkeys, OBS's *Save Replay* key, or the new
  file's creation time; recordings use the stop request.
- **Key presses (opt-in, off by default)** — the press times of a fixed set of game keys
  and mouse buttons, recorded only while a game is the window in front and stored inside
  the clip for Moment Player. See the README for exactly what and when.

## v1.6
- **Auto scene (Game / Desktop)** — optional replacement for an Advanced Scene
  Switcher macro. Shows the `Game` scene once the `Game Capture` source
  (game capture, *any fullscreen* mode) has hooked the fullscreen foreground
  game, and goes back to `Desktop` on unhook or ~1.5 s after the game loses
  focus/fullscreen. The capture is kept hookable while `Desktop` is on air, so
  the switch never shows black frames. Off by default; it only runs when the
  setting is on **and** both scenes and the source exist. Existing settings
  files are migrated with it **off** (settings schema 6).
  - **Black-capture fallback:** a game that hooks but delivers only black
    frames (anti-cheat, HDR, hybrid GPUs, swapchain recreate after alt-tab)
    is detected from a tiny GPU readback of the capture once per second. Black
    for ~2 s on `Game` → back to `Desktop` (Display Capture still shows the
    game), one automatic re-hook, and a 60 s per-game cooldown so scenes can't
    flap. `Game` is only entered once the capture shows a non-black frame, so a
    black loading screen just delays it.
  - **Another OBS running:** only one OBS can hold a game's hook. While any
    other `obs64.exe` runs (checked every ~2.5 s, read-only), auto scene
    releases the game capture so it unhooks, leaves `Game` for `Desktop` and
    never enters `Game`; it resumes on its own once that OBS exits.
- **`.moment.json` metadata** next to every saved clip and recording (replay
  buffer, short clip, alternative folder, recordings, alternative recordings):
  the game, an app/scene timeline, markers, recorded audio tracks and the
  encoder preset — for Moment Player. Written atomically; a metadata error
  never affects the clip. Contains no absolute paths or window titles.
  Toggle: *Save .moment.json next to clips* (on by default).
- **Mark moment** hotkey (default `F8`) — drops a marker; on save, markers
  inside the clip become annotations. Plays a short blip of the success sound.
- **Open last saved video** now defaults to `Ctrl+Alt+F10` (only when it was
  never bound before).

## v1.5
- New **Alternative recording** hotkey: records a full OBS recording (not the
  replay buffer) directly into a separate *Recording folder* chosen in the script
  settings — on any drive. Works by switching the OBS recording path only for that
  recording and restoring it immediately, so normal recordings are never affected
  (no file moving, so OBS remux/auto-split keep working). Bind it next to your
  normal record key (e.g. `Alt+F9`). Requires **Alternative recording modes** enabled.

## v1.4
- Renamed the script file `arkanoid_replays.py` → `Moment_Replays.py`. Existing
  settings are preserved: the settings file is now `Moment_Replays.settings.json`,
  and the old `arkanoid_replays.settings.json` is still read as a fallback.
- Repository slimmed down for distribution (internal tooling kept out of the
  published tree).

## v1.3
- **Open last saved video** now cooperates with in-progress saves: pressing the
  hotkey while a replay is still being saved (or a short clip is still being
  trimmed) waits for the save to finish and opens the just-created clip instead
  of the previous one. Non-blocking — it never freezes OBS — with a safety
  timeout so the request can't get stuck.

## v1.2
- **Cross-platform safety:** the script no longer hard-crashes on import on
  non-Windows OBS. It loads but disables its active features with a clear log
  message (the add-on is Windows-only by design).
- **Tests:** added a standard-library unit-test suite under `tests/`
  (run with `python -m unittest discover -s tests`).
- **Cleanup:** removed dead "force naming mode" replay-buffer machinery and
  unused hotkey ids; replaced a magic property name; hardened the
  *Open last saved video* file selection against a file-vanish race.

## v1.1
- **Open last saved video** hotkey — opens the newest of the last saved clip,
  OBS's last recording, or last replay, in your default player. Unbound by default.

## v1.0
- First public release: automatic app/scene-based clip naming, path & `.exe`
  naming rules, `Other`-folder routing, sound notifications, short clips
  (ffmpeg), hard links, EN/RU UI, and GitHub release update checks.
