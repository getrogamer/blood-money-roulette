# Blood Money Roulette

An unofficial roulette and roguelike mod for **Hitman: Blood Money**, designed primarily for Professional difficulty on the Steam PC version.

Each target gets a required weapon or kill method and disguise. Complete the conditions to progress; using the wrong method or disguise fails the mission.

**0.3.9 public beta with the Steam launch fix** Full mission and compatibility testing is ongoing.

## Download and install

1. [Download the 0.3.9 Steam fix](releases/Blood-Money-Roulette-0.3.9-Steam-Fix.zip) using GitHub's download button. Download the release ZIP rather than the repository's source ZIP to get the compiled mod.
2. Install the Steam PC edition of Hitman: Blood Money and run it once to create or select your profile. Close the game.
3. Extract the entire beta ZIP to a writable folder, such as Documents.
4. Run **HitmanRouletteLauncher.exe**. Keep **HitmanRoulette.dll** beside it.
5. Select **HitmanBloodMoney.exe** in your game's installation folder when prompted. The launcher remembers the location. No game files need replacing.
6. Select your profile and difficulty. Start a fresh mission for normal roulette, or press **Ctrl+F9** for roguelike.

The launcher opens Blood Money through Steam and waits up to two minutes for the game. Use the mod launcher whenever you want to play roulette. To play without it, close the game and launch normally through Steam.

[Full installation guide, troubleshooting and uninstall instructions](START-HERE.txt) · [File checksum](releases/Blood-Money-Roulette-0.3.9-Steam-Fix.zip.sha256)

## Modes and features

- **Normal roulette:** named target requirements using mission-specific weapons, methods and disguises. Bring your Silverballer.
- **Roguelike:** random missions from the 11 regular levels, locked conditions and automatic progression to the next mission. Excludes Death of a Showman, Requiem and the hideout.
- **Scoring:** 1 point for completing a mission, or 5 total with Silent Assassin. Death, failure, restarting, abandoning a mission or loading a save ends the run and resets current score. Best score persists.
- **Live HUD:** target conditions, current disguise, provisional Silent Assassin status, current score and best score.
- **Loadout:** roguelike equips the Silverballer with your currently selected upgrades.
- **Mississippi:** gang requirements are interchangeable between gang members; Skip Muldoon retains his own condition.

## Controls

| Shortcut | Action |
| --- | --- |
| Ctrl+F7 | Hide the welcome screen for future launches |
| Ctrl+F8 | Open or close the welcome screen manually |
| Ctrl+F9 | Start a roguelike run |
| Ctrl+F10 | Toggle the HUD; failure messages remain visible |
| Ctrl+F11 | Reroll normal roulette before any target dies |

Roguelike conditions cannot be rerolled. Some laptop keyboards also need Fn.

## Compatibility and reporting bugs

Only the inspected **Steam 32-bit PC executable** is supported. Other editions, modified executables, Linux/Proton and combinations with other mods have not been validated. No game files or assets are included. Runs cannot be resumed from saves or after closing the game.

Automated checks cover rules and native integration fixtures; they do not establish full gameplay coverage. A kill may briefly show `[...]` while its animation and verification finish.

[Join the Discord for news, updates and feedback](https://discord.gg/Wahw4kty3W). You can also open a GitHub issue. Include the version, mission, target, required and actual weapon/disguise, steps to reproduce, and `roulette.log`. For animation-related issues, mention whether the target was seated or on stage. Review logs before sharing them.

[Suggested beta testing checklist](BETA-TESTING.txt) · [Weapon pool notes](WEAPON-POOLS.txt) · [Changelog](CHANGELOG.txt)

## Build from source

Use an **i686 (32-bit) MinGW-w64 GCC toolchain** with Windows and D3D9 headers. The beta was built with w64devkit x86, GCC 16.2.0.

```powershell
.\build.ps1 -CompilerDirectory "C:\path\to\w64devkit\bin"
```

Compiled files go into `build/`. Keep the launcher and DLL together. The build script also runs the included regression suites. Optional native-memory fixtures are not included; live game behavior still needs testing. See [BUILD.txt](BUILD.txt).

## Credits

This is an unofficial fan mod and is not affiliated with the game's owners. Third-party components and references are documented in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt), with their licenses in [licenses/](licenses/). No additional license grant for original project code is specified in this repository.
