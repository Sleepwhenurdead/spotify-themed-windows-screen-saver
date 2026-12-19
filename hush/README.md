# Hush

A calm, uncluttered Spotify controller for Windows, made for a portrait jukebox screen.

<p align="center"><img src="preview.png" width="620" alt="Hush: Playing and Search screens (mock-up with made-up songs)"></p>

- **Playing**: big album cover, song and artist, progress bar you can tap or drag to seek, play/pause, skip,
  shuffle, repeat and volume. The background takes on a soft tint from the album cover.
- **Playlists**: your playlists with covers. Tap one to play it.
- **Search**: songs and albums. Tap to play, or tap **+** to add a song to the queue.
- Big touch-friendly controls, drag to scroll, and full screen by default.

Hush doesn't play music itself. Spotify only allows its own apps to stream, so Hush **controls the Spotify app**,
which keeps running minimized in the background. If Spotify isn't open, Hush opens it.
Controlling playback needs **Spotify Premium**.

## Use

1. Run `Hush.exe`. If SmartScreen warns you, click **More info**, then **Run anyway**.
2. Click **Connect Spotify** and follow the steps. You can use the same Spotify developer app as the
   Now Playing screensaver: Hush fills in its Client ID for you. The redirect URI is the same,
   `http://127.0.0.1:8888/callback`.
3. Click **Agree** in the browser. Hush asks for permission to control playback and read your playlists.

| Key | Does |
|---|---|
| F11 | Switch between full screen and a window (or start with `Hush.exe --windowed`) |
| Esc | Leave full screen |
| Space | Play / pause |
| Left / Right, media keys | Previous / next song |

To start Hush automatically on the jukebox, put a shortcut to `Hush.exe` in `shell:startup`
(press Win+R and type that).

The sign-in is saved in `HKEY_CURRENT_USER\Software\HushPlayer`. The log is at `%TEMP%\Hush.log`.

## Build

```sh
./build.sh
```
