# Megamundo TV

> **Yo dawg, I heard you like GTA VI on PC, so we put GTA VI on PC inside your GTA VI on PC, so you can watch how we got GTA VI running on PC while playing GTA VI on PC.**

Sit down at Jason's TV and tune to **Megamundo** with the usual channel controls. The station plays [Undocumented Behavior's GTA VI on PC series](https://www.youtube.com/playlist?list=PLbS_hEVlntvw), starting with the newest available episode and looping through the local playlist. No extra menu, browser window or hotkey.

**[Download the Windows prerelease](https://github.com/hoverbike1/MegamundoTV/releases/tag/v0.1.3)** · [Credits and third-party notices](CREDITS.md)

Choose **MegamundoTV-0.1.3.zip** for the prebuilt plugins. GitHub's automatic source archives require a build. Neither download contains videos, game files, VODKA, VISE, saves or caches.

## Before you start

This experimental build targets **Windows x64, VODKA 0.9.2, VISE 1.2.1 with ViceHook compatibility and game build 1.0.2.1**. The launcher checks both executable hashes against [common.ps1](common.ps1). Use your own isolated runner and a game installation you are authorised to use. Keep the two directories separate and avoid links or junctions. Disable other TV replacement mods in that runner.

The test profile uses **Series X, 1920×1080, DLSS Native, 60 FPS, frame generation and Reflex off**. It uses the runner's `app\data` and `app\cache`. Use a separate test save. Windows Media Foundation handles MP4 playback.

For automatic updates, put Python 3.8 or later, [yt-dlp](https://github.com/yt-dlp/yt-dlp), [FFmpeg and ffprobe](https://ffmpeg.org/) on PATH. The updater enables Node.js support for yt-dlp. If your setup requires a JavaScript runtime, install [Node.js](https://nodejs.org/). The mod does not install these tools or read browser cookies. Use automatic downloads only where you have permission from the rights holders and the service under its [terms](https://www.youtube.com/t/terms). You can also use local files offline.

## Setup

1. Extract the entire release ZIP into its own folder. Close VODKA.
2. Copy `runner.example.json` to `runner.json`. Set `RunnerDirectory` to the folder **containing** `app`, and `GameDirectory` to the folder containing `game_scarlett_master.exe`. Use doubled backslashes in JSON as in the example.
3. Check that the isolated runner has this layout.

```text
RunnerDirectory/
  app/
    vodka.exe
    ViceHook.dll
    vise_core.dll
    xinput1_4.dll
    plugins/
    profiles/
      1.0.2.1.json
      natives.1.0.2.1.json
```

4. In an administrator PowerShell window in the extracted folder, run `.\Install-FirewallRules.ps1` once. This blocks incoming and outgoing connections for this runner's `vodka.exe`. Windows Firewall must be enabled on all profiles. The separate updater still needs internet access for downloads.
5. In a **regular** PowerShell window in the extracted folder, run the launcher.

```powershell
.\Start-MegamundoTV.ps1
```

The updater checks the playlist before starting the game. It prepares missing episodes locally, copies compatible streams and converts other streams to 1080p30 H.264 MP4 with 48 kHz stereo AAC. No Bink conversion is needed. It sorts by publication time when available, otherwise it reverses the series' usual oldest-first order.

The first run can take a while. The managed library starts with an 8 GiB budget. An interactive run can offer to raise that to 64 GiB and remember your choice. Declining defers remaining episodes. Preparation also pauses below 5 GiB free. If an update fails, the launcher tries the existing playlist. It needs at least one local clip.

## Offline playback

Put a UTF-8 file named `fixed-channel.lst` in `%LOCALAPPDATA%\MegamundoTV` with one absolute MP4 path per line, in playback order. Use the format above. If you already have a working library you can reuse its list. Run the following to skip the network check.

```powershell
.\Start-MegamundoTV.ps1 -SkipUpdate
```

Set `MEGAMUNDO_TV_HOME` to change the library folder. Keep it outside the game directory. Optional executable paths are `MEGAMUNDO_YTDLP`, `MEGAMUNDO_FFMPEG` and `MEGAMUNDO_FFPROBE`.

## What has been tested

In our isolated 0.9.2 session, the episode appeared only on Megamundo and continued through three automatic programme changes. We heard the episode without the original programme underneath. The plugin replaces picture and audio samples before the game's TV mixer. Other locations, volume steps, long-term audio sync and setup on a second PC still need testing.

Channel detection uses paired values from the game's programme queues. An unfamiliar programme may need its successor to be queued before the mod recognises it. Ambiguous matches leave the original TV alone. If the TV starts on Megamundo and you still see the original show, try switching away and back once.

## Recovery and removal

The launcher backs up `fixed-tv-bink.asi` and `fixed-tv-observer.asi` when present, temporarily uses those plugin slots and restores them on exit. If interrupted, close VODKA and run `.\Restore-MegamundoTV.ps1` in the same folder. Recovery stops if another program changed a slot. Keep the backup until recovery succeeds.

After restoration, remove the mod folder and optionally its local library. Firewall rules remain in Windows Firewall. The plugin's diagnostic log is `app\plugins\fixed-tv-channel-loop.log`. Review it for private information before sharing any excerpts.

## Building and testing

With Visual Studio C++ Build Tools and the Windows SDK installed, run `.\build.cmd`. It builds the plugins and checksum manifest and runs the channel and PCM checks. No game files are needed to compile.

```powershell
python -m unittest discover -s tests -p test_update_playlist.py
.\Package.ps1 -OutputDirectory .\dist
```

For offline testing, point `MEGAMUNDO_TV_PLAYLIST` at a local list and run `build\check-media.exe` and `build\check-audio.exe`. Pass saved channel logs to `build\check-tracker.exe` to replay station changes.

## Credits and licence

Created and tested by [hoverbike1](https://github.com/hoverbike1) with AI assistance from Luna, Astra and additional Codex agents. Thanks to Undocumented Behavior and the developers behind YuTV, ViceTV, VISE, ViceHook, ViceBox, VODKA and LARP. See [the full credits and notices](CREDITS.md).

No licence has been selected for the project's original code. Third-party notices apply to their respective materials.
