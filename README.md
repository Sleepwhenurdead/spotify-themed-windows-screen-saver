# Now Playing

A music screensaver for Windows, made for a home-built jukebox cabinet with a portrait screen.
It shows what the Spotify desktop app is playing, with a live equalizer.

<p align="center"><img src="docs/playing.png" width="360" alt="Now Playing on a portrait screen (mock-up with made-up songs)"></p>

## Features

- **Now playing**: song, artist and album cover. The cover and an artist photo take turns every 10 seconds.
- **Animated equalizer**: 40 bars with faster movement, prominent simulated bass pulses, sweeps and falling peaks. It uses actual audio when the PC plays the music. With Spotify Connect or no local audio, the bars animate procedurally instead.
- **Progress and up next** (optional): a progress bar and the next songs in your queue, using the Spotify Web API.
- **Clock**: time and date when nothing is playing, with a glowing emblem that pulses to the music.
- Flowing green particle background.
- Works in portrait and landscape, on any resolution and across multiple monitors.
- **Optional custom logo**: put a `logo.png` next to the `.scr` file to replace the built-in emblem.

## Also in this repository

- **[Hush](hush/)**: a calm, full-screen Spotify controller for the jukebox, with player, playlists and search.
- **[Aurora Drift](aurora-drift/)**: the first, simpler particle screensaver.

## Install

1. Download `NowPlaying.zip` from [Releases](../../releases), right-click it, choose **Properties**, tick **Unblock** and click OK.
2. Extract it, right-click `NowPlaying.scr` and choose **Install**.
3. If Windows SmartScreen warns you, click **More info**, then **Run anyway**. The file isn't code-signed.

### Progress bar and "Up next"

These need a free one-time connection to your Spotify account. Right-click `NowPlaying.scr`, choose **Configure** and follow the steps:

1. Create an app on the [Spotify developer dashboard](https://developer.spotify.com/dashboard).
2. Add the redirect URI `http://127.0.0.1:8888/callback` and tick **Web API**.
3. Paste the app's Client ID and click **Connect**.

Sign-in uses PKCE, so no client secret is needed. The refresh token is stored only in
`HKEY_CURRENT_USER\Software\NowPlayingScreensaver`. **Disconnect** removes it.

Without this connection, the song and artist are read from the Spotify window title.
The cover then comes from the iTunes Search API and the artist photo from Deezer.

## Build

You need [MinGW-w64](https://www.mingw-w64.org/). No other dependencies.

```sh
./build.sh
```

| File | What's in it |
|---|---|
| `nowplaying.c` | Windows side: window, audio capture and FFT, Spotify window detection, album art, text |
| `np_core.h` | Drawing code with no Windows dependencies: particles, equalizer, emblem, progress bar |
| `spotify.h` | Spotify Web API: JSON parser, PKCE sign-in, playback polling, settings window (shared with Hush) |

## Troubleshooting

Each run writes `%TEMP%\NowPlaying.log`. It shows whether audio capture, Spotify detection,
album art and the Spotify API connection worked. It also reports which equalizer mode is active: live local audio or simulated animation. Spotify Connect streaming directly to another device uses the animated mode because this PC does not receive the audio signal.

## Notes

- Spotify is a trademark of Spotify AB. This project is not affiliated with or endorsed by Spotify.
- The built-in emblem is original artwork.
- Song and artist names are sent to the iTunes and Deezer search APIs only to find pictures, and only when the Spotify API isn't connected.

## License

[MIT](LICENSE)
