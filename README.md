# Ledge Grab for Satisfactory

**Face a single 4 m wall and jump.** If you are right against it, a standing jump works without leg or back equipment. From farther away, keep moving toward the edge. During the pull-up, your hands and the equipped tool lower together and return as you cross the edge. Crouch during a pull-up to cancel it.

Version 0.4.1 targets **Windows x64, Steam, Satisfactory 1.2.5.3 (CL 588266)** with [Satisfactory Mod Loader 3.12.1](https://github.com/satisfactorymodding/SatisfactoryModLoader/releases/tag/v3.12.1). Play in single player. The mod also permits the local listen-server host, but multiplayer has not been tested. Remote clients and dedicated servers are unsupported.

**On the Dimensional Depot Uploader**, take a short run-up and hold forward through the jump. Aim to reach the rim near the top of your jump. Jumping straight up under the overhang can stop you short. On the conveyor side the rim is recessed by about 30 cm, so get close to the opening or try a long side.

**On the Blueprint Designer console**, approach from outside and keep moving forward as you come out of the slide-jump. The mod can catch the narrow strip on top and will aim for its center. Release forward once you grab to stay on the strip when control returns.

## Gameplay setting

**Options → Gameplay → General → Enable Ledge Grab** is on by default. Change it and select **Apply** to save your preference across game launches. Turning it off disables automatic grabs and the first-person camera guard. If you turn it off during a pull-up, normal movement resumes when you return to play.

The pull-up animation is the visual cue for a grab. There are no mod hotkeys or on-screen debug messages. Near a wall, the camera guard pulls the viewpoint back only when a solid face crowds the camera. It leaves the player position, third-person view and global clipping plane alone.

## Install

If you downloaded the source, [build the Steam ZIP](#build-and-verify) first. Close the game, then run the following command from the project root in PowerShell.

```powershell
.\Install.ps1
```

For an existing installation, run `.\Install.ps1 -Update`. It saves a ZIP of the previous LedgeGrab folder in `dist` before updating. To roll back, close the game and replace the contents of the LedgeGrab folder with that backup.

The installer finds the main Steam library, checks the game build, and extracts the packaged mod. If SML is missing, it uses the cached official Windows archive or downloads it from GitHub and checks its SHA-256. Use `-WhatIf` to preview or supply `-GameRoot 'D:\SteamLibrary\steamapps\common\Satisfactory'` for another library.

If you already manage mods with Satisfactory Mod Manager, enable a compatible SML release there first. For [manual installation](https://docs.ficsit.app/satisfactory-modding/latest/ManualInstallDirections.html), extract `dist/LedgeGrab-0.4.1-Steam-Win64.zip` into `FactoryGame/Mods/LedgeGrab/` inside the game. Confirm that `LedgeGrab.uplugin` is directly in that folder beside `Binaries`. The loader belongs in the sibling folder `FactoryGame/Mods/SML/`. The mod ZIP contains no loader, engine or game assets.

Launch through Steam and look for **Ledge Grab** in the Mods menu. To uninstall, close the game and remove only `FactoryGame/Mods/LedgeGrab`. Leave SML in place if other mods depend on it. Ledge Grab adds no saved objects.

## What counts as a catch

- A jump from the ground arms one catch. The check runs on descent for up to 1.65 seconds after takeoff, with a downward speed limit of 8.5 m/s. Walking off a roof does not arm it.
- A walkable edge must be 10–185 cm above the feet, with at most 48 cm between the body and wall. Without forward input the mod accepts only a nearly head-on jump within 12 cm of a narrow wall or rim. Wide platforms still require forward input. Back away before the catch to drop past the edge.
- The mod checks for nearby footing on rims, beveled edges and uneven tops. It uses the game's floor check and the Pioneer's collision capsule to account for raised strips and seams. It sweeps the full capsule during the pull-up and releases if the landing disappears or a new obstacle blocks the climb.
- The movement takes about 0.42–0.69 seconds. In first person, both arms and their tool attachments follow the lift's easing curve, lowering by up to 30 cm and rising again during the crossing. In third person, the left arm reaches toward the lip using two-bone inverse kinematics.
- Ladders, hypertubes and other special movement modes interrupt the jump window. Active jetpack thrust prevents a catch.

## Modifying the mod

The code is in [LedgeGrab/Source/LedgeGrab/Private](LedgeGrab/Source/LedgeGrab/Private). Start with the file that controls the behavior you want to change.

| What to change | Where to start |
| --- | --- |
| Jump window, reach limits, lift timing and hand travel | [Mantle.h](LedgeGrab/Source/LedgeGrab/Private/Mantle.h) |
| Edge detection, narrow footholds and collision checks | [Ledge.cpp](LedgeGrab/Source/LedgeGrab/Private/Ledge.cpp) |
| When a climb starts, cancels and gives control back | [LedgeGrab.cpp](LedgeGrab/Source/LedgeGrab/Private/LedgeGrab.cpp) |
| Arms and held equipment | [Reach.cpp](LedgeGrab/Source/LedgeGrab/Private/Reach.cpp) |
| Camera clearance near walls | [LedgeGrabCameraGuard.cpp](LedgeGrab/Source/LedgeGrab/Private/LedgeGrabCameraGuard.cpp) |
| Gameplay checkbox and default value | [GrabSetting.cpp](LedgeGrab/Source/LedgeGrab/Private/GrabSetting.cpp) |

Distances use centimetres and times use seconds. To experiment with the pull-up speed, change `FPath::CrestTime` or `CrossTime` and run [the standalone tests](tests/MantleTests.cpp) with `.\tools\Test.ps1`. That step needs MSVC and the Windows SDK, and runs without the game or Unreal Engine. For collision changes, add a case to [the in-game tests](tests/Smoke.inl) and run the smoke script below.

## Build and verify

The mod is a native C++ Unreal plugin. The small build host under `tools/Host` targets the modular Steam shipping libraries in the [Coffee Stain Unreal Engine 5.6.1 CSS 87 toolchain](https://docs.ficsit.app/satisfactory-modding/latest/Development/BeginnersGuide/dependencies.html). It uses the engine API and Satisfactory's reflected properties. The complete starter project and Wwise are unnecessary for this code-only build.

Use PowerShell 7, MSVC x64 and the Windows SDK. To use the local build cache in `.work/CSS`, omit `-EngineRoot`. In a clean checkout, supply the root of the CSS engine and run the build before installing.

```powershell
.\tools\Test.ps1
.\tools\Build.ps1 -EngineRoot 'C:\Program Files\Unreal Engine - CSS'
.\tools\Smoke.ps1 -EngineRoot 'C:\Program Files\Unreal Engine - CSS' -LoaderArchive 'C:\Downloads\SML-Windows.zip'
```

The build produces the manual Steam ZIP in `dist`. FICSIT.app uses a separate [Alpakit Release package](https://docs.ficsit.app/satisfactory-modding/latest/Development/BeginnersGuide/ReleaseMod.html).

The smoke script creates a temporary game copy in `.work`, hard-links the large read-only content and symbols, uses an isolated profile, then removes the copy. Keep the game and workspace on the same volume. Use `-GameRoot` to select another Steam library. By default tests run without graphics. Add `-RenderOffscreen` to run with GPU rendering in a hidden window. Use `-VerifySettings` to start the game twice with the same temporary profile and check that disabling the option persists. Only the test build contains the test harness and its exit command.

On CL 588266, 10,000 randomized motion checks and 366 in-engine checks passed across the two launches with `-RenderOffscreen -VerifySettings`. These include a real menu row, applying and canceling changes, persistence after restart, and a test attachment on the first-person equipment socket. The isolated test world uses the Pioneer blueprint and the game's collision meshes for both 4 m walls, a 2 m FICSIT foundation, the Dimensional Depot Uploader, a Storage Container and a Conveyor Splitter. Programmatic jumps at 4 m/s from each side of the Depot exercise the game's falling physics, the pull-up and the return to walking on the upper rim. The Blueprint Designer test uses the terminal's own height and scale. It simulates the airborne approach from outside at 9 and 11.7 m/s, then checks that the Pioneer settles on the console at 30, 60 and 120 FPS. Additional checks cover raised trim, a seam, removed support, thin rails and blocked approaches. The camera check measures wall clearance at the simulated eye position. A live factory playtest is still useful for checking camera motion and equipment poses.

## Playtest

1. In a single-player session, unequip back and leg items, face an isolated 4 m wall straight on and jump from right beside it. Check that you land on top. From a short distance away, hold forward during the jump.
2. Disable Ledge Grab in Gameplay options and apply. Repeat the jump and confirm there is no grab. Restart the game and confirm it is still disabled. Re-enable it in Gameplay options and apply.
3. Walk off an edge, clear a platform normally, and jump at two stacked walls or a platform with low headroom. There should be no catch or pop-up.
4. Approach a Dimensional Depot Uploader from each side with forward input. Check that the pull-up ends on the rim. Repeat on a Storage Container and try a jump that falls short of a Conveyor Splitter.
5. Slide-jump toward the Blueprint Designer console from outside. Release forward during the pull-up and check for a stable landing on the narrow strip.
6. Equip a tool and grab a ledge. Watch both hands lower during the lift and return as you cross the edge. Repeat and crouch midway to check that the equipment returns immediately.

## Reporting issues

Include the game build, mod version, equipment, surface and jump direction. A short reproduction is more useful than a full log. Remove account names, save names and local paths from any screenshots or log excerpts before posting.
