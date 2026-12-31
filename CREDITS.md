# Credits

## The people behind this mod

**[hoverbike1](https://github.com/hoverbike1)** came up with the idea, chose Megamundo, gathered the test material, tested the mod in game and caught the wrong-channel and overlapping-audio bugs. The project started with a request to watch Undocumented Behavior's episodes on the in-game TV.

**[Undocumented Behavior](https://www.youtube.com/playlist?list=PLbS_hEVlntvw)** made the GTA VI on PC series and gave the idea a shout-out in the Day 36 episode. Thanks for encouraging the project. The videos belong to their respective creators and are not distributed here.

## AI assistance

**Luna and Astra**, the names used for OpenAI's ChatGPT and Codex assistants during development, helped research the TV playback path, write the plugin and updater, analyse recordings of channel changes, and prepare the tests and documentation. Additional Codex agents reviewed audio routing, channel identification and release contents. The in-game observations came from hoverbike1.

## Code and technical references

| Project | Contribution |
| --- | --- |
| [YuTV by Yuskay0](https://github.com/Yuskay0/YuTV-GTA-VI/blob/6279172ffd44d1bcf2c8e1c359466bec61564bdc/src/yutv.cpp) | Reference and adapted techniques for video frame planes and per-movie PCM sound callbacks. [MIT notice](src/LICENSE-YuTV.txt) |
| [ViceTV by xolde](https://github.com/xolde50-spec/ViceTV/blob/f3fe5c0eb73429903c48290b99a3f3f45a66bafb/src/tvwatch.cpp) | Reference for observing movie creation, queueing and attachment to a TV. [MIT notice](src/LICENSE-ViceTV.txt) |
| [VISE by letilav0 and contributors](https://github.com/letilav0/VISE) | Plugin host, ViceHook compatibility and [native function research](https://github.com/letilav0/VISE/blob/f7af7c8d46e415b46e5e8013a2dcfb96a3d71090/docs/re-shards/hud-ui-camera-1.0.2.1.md). [MIT notice](src/LICENSE-VISE.txt) |
| [ViceHook by 0x000NULL](https://github.com/0x000NULL/vicehook) | Original plugin API. The tested host was VISE's compatibility layer. |
| [ViceBox by the ViceBox contributors](https://github.com/spermobak-dev/ViceBox/tree/v1.2.0) | Inspiration and early experiments with a working in-game screen. [MIT notice](src/LICENSE-ViceBox.txt) |
| [VODKA by skuza and contributors](https://github.com/skuza-oss/vodka) and [LARP contributors](https://github.com/larpcity/larp) | Runner and underlying compatibility work. |

## Other tools and acknowledgements

Thanks to the maintainers of [Python](https://www.python.org/), [yt-dlp](https://github.com/yt-dlp/yt-dlp), [FFmpeg and ffprobe](https://ffmpeg.org/) and [Node.js](https://nodejs.org/). The player uses Microsoft Windows Media Foundation. RAD Game Tools' Bink technology powers the game's original video playback. Megamundo TV does not include any of those tools or libraries.

Grand Theft Auto VI and the in-game television stations are the work of Rockstar Games. This independent fan project has no official affiliation with Rockstar Games, Take-Two Interactive or the upstream projects.

## Licensing

No licence has been selected for Megamundo TV's original code. The third-party notices above apply to their respective materials. They do not license the entire project or any video content.
