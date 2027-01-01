# R2NES V2

<p align="center">
  <img src="resources/logo.png" height="160" alt="R2NES V2 logo">
</p>

Play Nintendo Entertainment System games on **Windows and Linux**. Use a keyboard or up to two gamepads, rewind a tricky jump, or save your progress anywhere.

**[Download R2NES V2](https://github.com/jpaulobf/R2NESV2/releases)** · [Game compatibility](COMPATIBILITY_LIST.md) · [What’s new](CHANGELOG.md)

## Play your first game

1. Download the package for your system and extract it. Keep the included folders beside the executable.
2. Run `R2NESV2.exe` on Windows or `./R2NESV2` on Linux.
3. Press **Ctrl+O** and choose your own `.nes`, `.unf`, `.unif` or `.zip` file. The package does not include games.
4. Press **Enter** to start. Leave **Options → System → Region** on **Auto** to detect NTSC or PAL.

## Quick controls

| Player 1 | Default keys |
| --- | --- |
| Move | W, A, S, D |
| A / B | K / J |
| Start / Select | Enter / Backspace |
| Pause or resume | P |
| Save / load state | F5 / F6 |
| Fullscreen | F11 |

Change keys in **Options → Input → Configure Keyboard**. To rewind, turn on **Options → Hacks → Enable Rewind** and hold **Caps Lock**.

**[Player guide](docs/PLAYING.md)** · [Two players and gamepads](docs/PLAYING.md#set-up-controllers) · [Save and resume](docs/PLAYING.md#save-and-resume) · [Picture settings](docs/PLAYING.md#adjust-the-picture)

## Screenshots

[![R2NES V2 overview](screenshots/captura1.png)](screenshots/captura1.png)

<a href="screenshots/captura2.png"><img src="screenshots/captura2.png" width="49%" alt="R2NES V2 gameplay screenshot 1"></a>
<a href="screenshots/captura3.png"><img src="screenshots/captura3.png" width="49%" alt="R2NES V2 gameplay screenshot 2"></a>

## Explore the project

- [Build from source](docs/BUILDING.md) on Windows or Linux.
- [Technical reference](docs/TECHNICAL.md) covers cartridge support, video, audio and save formats.
- [Test suite](tests/README.md) · [AccuracyCoin results](docs/ACCURACYCOIN_RESULTS.md) · [Offline ROM tester](docs/RomTester.md)

R2NES V2 is licensed under the [GNU General Public License v3.0](LICENSE).
