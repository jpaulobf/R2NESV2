# Playing R2NES V2

[Back to the README](../README.md) · [Game compatibility](../COMPATIBILITY_LIST.md) · [Technical reference](TECHNICAL.md)

## Open a game

Press **Ctrl+O** and select a `.nes`, `.unf`, `.unif` or `.zip` file. R2NES can open a ROM directly from a ZIP. If a game won’t open, check the [supported formats and cartridge boards](TECHNICAL.md#roms-and-archives).

Leave **Options → System → Region** on **Auto** to use the timing detected from the ROM. If the game specifies NTSC or PAL, the menu shows that choice and locks both manual options. For other games, you can select NTSC or PAL yourself. Changing the active timing resets the console.

## Set up controllers

Open **Options → Input → Player Controller**, choose **Player 1** or **Player 2**, then select **Keyboard** or **Joystick**. You can connect up to two gamepads. Use **Options → Input → Configure Keyboard** to change the defaults below.

| NES control | Player 1 | Player 2 |
| --- | --- | --- |
| Up / Down / Left / Right | W / S / A / D | Arrow keys |
| A / B | K / J | X / Z |
| Turbo A / Turbo B | I / U | V / C |
| Start / Select | Enter / Backspace | 1 / 2 |

For light gun games, turn on **Options → Input → Enable Zapper**, aim with the mouse and click the left button to fire.

## Profiles

Profiles save your display, audio, controls, region preference and **Hacks** settings. For example, you can keep a general setup and enable the Zapper only for a particular game.

| Menu | Save shortcut | When Auto-Restore runs |
| --- | --- | --- |
| **Profiles → Emulator Profile** | **Ctrl+Shift+E** | When R2NES starts |
| **Profiles → Game Profile** | **Ctrl+Shift+G** | When you open a game with a saved profile |

Save your general settings first, then open a game, adjust its settings and save its game profile. Enable either or both **Auto-Restore** options to apply them automatically. Both start off. You can also restore a profile manually from its menu.

A game profile takes precedence until you close the game, switch games or restore the emulator profile. Games with fixed timing still use their detected region. Changing the active timing resets the console. If you also use **Auto-load Last Save-State**, R2NES applies the game profile first.

**Delete** removes the saved profile and keeps the current settings. **Restore Factory Defaults** resets the current session and keeps your saved profiles. Neither action deletes save states.

On Windows, look in `%APPDATA%\R2NESV2\R2NESV2\profiles`. On other platforms, look in the `profiles` folder under SDL's preferences directory for R2NESV2. The general profile is stored in `emulator.ini`. Game profiles use `games/<ROM hash>.ini`, so you can rename a ROM or put it in a ZIP and keep the same settings. R2NES skips damaged profiles. Saving again replaces the file.

## Save and resume

**Save states** capture the game at the moment you press **F5**. Pick one of three slots under **File → Save State Slot** and press **F6** to load that slot. R2NES keeps these files in `savestates/`. Save states only work with the same ROM, region and a compatible emulator version.

To resume automatically, choose one of these options in **File**.

- **Auto-load Last Save-State (Current Game)** applies to the loaded ROM.
- **Auto-load Last Save-State (Global)** applies to every game. It temporarily disables the per-game setting and remembers your choice.

Both options start off. R2NES loads the most recently modified slot when you open the game. If two slots have the same timestamp, the lower slot number wins. If the state is missing or invalid, the game starts normally. **F12** always restarts the game.

**Press F5 before you quit** if you want to resume at this exact point. Auto-load does not create a save state on exit.

**In-game saves** use the game’s own save menu. For supported cartridges, R2NES writes these saves to `battery/` when you switch games, unload the ROM or quit normally. The app reports any read or write errors.

## Shortcuts and speed

| Action | Shortcut |
| --- | --- |
| Open a ROM | Ctrl+O |
| Pause or resume | P or Pause |
| Save / load the selected slot | F5 / F6 |
| Set window size from 1× to 4× | Ctrl+1 through Ctrl+4 |
| Toggle borderless fullscreen | F11 |
| Reset the console | F12 |
| Rewind | Hold Caps Lock or L2 |
| Fast-forward | Hold Tab or R2 |

In **Hacks**, turn on **Enable Rewind** or **Enable Fast-Forward** before using the corresponding shortcut. **Rewind Level** offers Light, Normal and Precise.

The same menu offers CPU overclocking and unlimited sprites. If a game looks or behaves differently than expected, turn these options off while troubleshooting.

## Adjust the picture

- **Options → Display → Pixel Art** is the default filter. Choose **Bilinear Filter** for a softer picture, or uncheck the active filter for nearest-neighbor sampling. Shaders use their own filtering.
- **Options → Display → Integer Scaling** centers the largest whole-number multiple of the game image that fits the window. It starts off and remembers your choice. Fullscreen Stretched is unaffected.
- **Options → Display → Render** lets you choose a renderer. R2NES remembers successful changes and keeps the current renderer if a switch fails.
- On Windows, **Options → Display → Render with GPU** is optional. Turn it off to return to the previous renderer.

## Play a Vs. UniSystem game

Tap **Select** to insert a coin, release it, then press **Start**. Each controller has its own coin input.

Open **Options → System → Vs. System** while a game is loaded to change DIP switches, the service switch, stick assignment or RGB PPU. Settings survive **F12** and return to their defaults when you reload the ROM. Some games only read the switches at startup, so reset after changing them.

For supported Vs. Super Mario Bros. sets, choose **DIP switches → Coinage → Free play** to skip coins.
