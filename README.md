# Ledge Grab for Satisfactory

Face a ledge and hold forward as you jump, fly or fall. If you’re close enough and there’s room to stand, you’ll pull yourself up. Your hands and tool lower during the climb. Crouch to let go.

**For a 4 m wall**, sprint toward it, slide and jump.

Version 0.6.1 targets **Windows x64, Steam, Satisfactory 1.2.5.3 (CL 588266)** with [Satisfactory Mod Loader 3.12.1](https://github.com/satisfactorymodding/SatisfactoryModLoader/releases/tag/v3.12.1).

**On the Dimensional Depot Uploader**, take a short run-up and hold forward through the jump. Aim to reach the rim near the top of your jump. Jumping straight up under the overhang can stop you short. On the conveyor side the rim is recessed by about 30 cm, so get close to the opening or try a long side.

**On the Blueprint Designer console**, approach from outside and keep moving forward as you come out of the slide-jump. The mod can catch the narrow strip on top and will aim for its center. Release forward once you grab to stay on the strip when control returns.

## Hosted co-op (experimental)

Install the same version on the host and on each guest who wants to grab ledges. Each player controls their own settings. The host checks the ledge and moves the character. Installing it only on a guest won’t enable grabs. There’s no dedicated server build.

## Gameplay settings

Both checkboxes and their tooltips follow the language you select in Satisfactory. All 51 language choices in the Windows game menu are covered. Changing languages keeps your settings. The four regional English choices share the same wording. Unrecognized languages use English.

**Options → Gameplay → General → Enable Ledge Grab** is on by default. Change it and select **Apply** to save your preference across game launches. Turning it off disables automatic grabs and the first-person camera guard. If you turn it off during a pull-up, normal movement resumes when you return to play.

**Grab Ledges While Flying or Falling** is also on by default. Face the ledge and hold forward as you approach it. Release forward to pass it by. If you crouch to cancel, release forward and press it again to try another grab. Turn this option off for jump-only grabs. The main switch controls both.

The pull-up animation is the visual cue for a grab. There are no mod hotkeys or on-screen debug messages. Near a wall, the camera guard pulls the viewpoint back only when a solid face crowds the camera. It leaves the player position, third-person view and global clipping plane alone.

## Install

If you downloaded the source, [build the Steam ZIP](#build-and-verify) first. Close the game, then run the following command from the project root in PowerShell.

```powershell
.\Install.ps1
```

For an existing installation, run `.\Install.ps1 -Update`. It saves a ZIP of the previous LedgeGrab folder in `dist` before updating. To roll back, close the game and replace the contents of the LedgeGrab folder with that backup.

The installer finds the main Steam library, checks the game build, and extracts the packaged mod. If SML is missing, it uses the cached official Windows archive or downloads it from GitHub and checks its SHA-256. Use `-WhatIf` to preview or supply `-GameRoot 'D:\SteamLibrary\steamapps\common\Satisfactory'` for another library.

If you already manage mods with Satisfactory Mod Manager, enable a compatible SML release there first. For [manual installation](https://docs.ficsit.app/satisfactory-modding/latest/ManualInstallDirections.html), extract `dist/LedgeGrab-0.6.1-Steam-Win64.zip` into `FactoryGame/Mods/LedgeGrab/` inside the game. Confirm that `LedgeGrab.uplugin` is directly in that folder beside `Binaries`. The loader belongs in the sibling folder `FactoryGame/Mods/SML/`. The mod ZIP contains no loader, engine or game assets.

Launch through Steam and look for **Ledge Grab** in the Mods menu. To uninstall, close the game and remove only `FactoryGame/Mods/LedgeGrab`. Leave SML in place if other mods depend on it. Ledge Grab adds no saved objects.

## What counts as a catch

- A jump from the ground arms one catch on descent. The jump window lasts up to 1.65 seconds after takeoff and closes above a downward speed of 8.5 m/s.
- With airborne grabs enabled, steering toward a ledge also works after stepping off a roof or falling beyond the jump window. Flight mode, active Jetpack thrust, the Hover Pack and parachuting can trigger a catch without jumping. The mod leaves flight mode intact during the pull-up.
- A walkable edge must be 10–185 cm above the feet, with at most 48 cm between the body and wall. Without forward input the mod accepts only a nearly head-on jump within 12 cm of a narrow wall or rim. Wide platforms still require forward input. Back away before the catch to drop past the edge.
- The mod checks for nearby footing on rims, beveled edges and uneven tops. It uses the game's floor check and the Pioneer's collision capsule to account for raised strips and seams. It sweeps the full capsule during the pull-up and releases if the landing disappears or a new obstacle blocks the climb.
- The movement takes about 0.42–0.69 seconds. In first person, both arms and their tool attachments follow the lift's easing curve, lowering by up to 30 cm and rising again during the crossing. In third person, the left arm reaches toward the lip using two-bone inverse kinematics.
- Ladders, hypertubes, ziplines, swimming and cinematics cannot start a grab. With airborne grabs off, active Jetpack thrust prevents a catch.

## Modifying the mod

The code is in [LedgeGrab/Source/LedgeGrab/Private](LedgeGrab/Source/LedgeGrab/Private). Start with the file that controls the behavior you want to change.

| What to change | Where to start |
| --- | --- |
| Co-op settings, cancellation and guest animation | [LedgeGrabLink.cpp](LedgeGrab/Source/LedgeGrab/Private/LedgeGrabLink.cpp) |
| Jump and airborne triggers, reach limits, lift timing and hand travel | [Mantle.h](LedgeGrab/Source/LedgeGrab/Private/Mantle.h) |
| Edge detection, narrow footholds and collision checks | [Ledge.cpp](LedgeGrab/Source/LedgeGrab/Private/Ledge.cpp) |
| When a climb starts, cancels and gives control back | [LedgeGrab.cpp](LedgeGrab/Source/LedgeGrab/Private/LedgeGrab.cpp) |
| Arms and held equipment | [Reach.cpp](LedgeGrab/Source/LedgeGrab/Private/Reach.cpp) |
| Camera clearance near walls | [LedgeGrabCameraGuard.cpp](LedgeGrab/Source/LedgeGrab/Private/LedgeGrabCameraGuard.cpp) |
| Checkbox names and tooltips in each language | [SettingText.h](LedgeGrab/Source/LedgeGrab/Private/SettingText.h) |
| Gameplay checkboxes and default values | [GrabSetting.cpp](LedgeGrab/Source/LedgeGrab/Private/GrabSetting.cpp) |

Distances use centimetres and times use seconds. To experiment with the pull-up speed, change `FPath::CrestTime` or `CrossTime` and run [the standalone tests](tests/MantleTests.cpp) with `.\tools\Test.ps1`. That step needs MSVC and the Windows SDK, and runs without the game or Unreal Engine. For collision changes, add a case to [the in-game tests](tests/Smoke.inl) and run the smoke script below.

## Build and verify

The mod is a native C++ Unreal plugin. The small build host under `tools/Host` targets the modular Steam shipping libraries in the [Coffee Stain Unreal Engine 5.6.1 CSS 87 toolchain](https://docs.ficsit.app/satisfactory-modding/latest/Development/BeginnersGuide/dependencies.html). It uses the engine API and Satisfactory's reflected properties. The complete starter project and Wwise are unnecessary for this code-only build.

Use PowerShell 7, MSVC x64 and the Windows SDK. To use the local build cache in `.work/CSS`, omit `-EngineRoot`. In a clean checkout, supply the root of the CSS engine and run the build before installing.

```powershell
.\tools\Test.ps1
.\tools\Build.ps1 -EngineRoot 'C:\Program Files\Unreal Engine - CSS'
.\tools\Smoke.ps1 -EngineRoot 'C:\Program Files\Unreal Engine - CSS' -LoaderArchive 'C:\Downloads\SML-Windows.zip'
```

The default build creates a manual Steam ZIP in `dist`. Add `-Ficsit` to `Build.ps1` to build both Steam and Epic clients and create `dist/LedgeGrab.zip` in the [Alpakit Release format](https://docs.ficsit.app/satisfactory-modding/latest/Development/BeginnersGuide/ReleaseMod.html). Run `./tools/TestUpload.ps1` to check the descriptor, manifests, binaries and archive layout again. Epic runtime behavior is untested.

The smoke script creates a temporary game copy in `.work`, hard-links the large read-only content and symbols, uses an isolated profile, then removes the copy. Keep the game and workspace on the same volume. Use `-GameRoot` to select another Steam library. By default tests run without graphics. Add `-RenderOffscreen` to run with GPU rendering in a hidden window. Use `-VerifySettings` to restart in Polish with the same temporary profile and check the labels, tooltips and saved preferences. Only the test build contains the test harness and its exit command.

On CL 588266, 10,000 randomized motion checks and 500 in-engine checks passed. The two launches with `-VerifySettings` exercise the Pioneer blueprint, the Gameplay options, equipment movement, flight and falling, and the host and guest handlers. The tests use the game’s collision meshes for both 4 m walls, a FICSIT foundation, the Dimensional Depot Uploader, a Storage Container, a Conveyor Splitter and the Blueprint Designer console.

The language test compares [the translations](LedgeGrab/Source/LedgeGrab/Private/SettingText.h) with the game’s language menu, checks both labels and tooltips in each language, and verifies that a disabled airborne option stays off. The test also checks English fallback. Suggestions from native speakers are welcome.

For both wall types the tests simulate the airborne part of a slide-jump using the game’s launch speeds and check that the Pioneer stays on top at 30, 60 and 120 FPS. The separate jump-in-place test starts exactly 2 mm from the face and square to it. That controlled setup doesn’t establish that a standing jump is reliable during play.

Run `./tools/Smoke.ps1 -Coop` for the network test. It starts two offline Steam processes with separate profiles and connects them over localhost. It uses SML’s login check, the game’s player controller and Pioneer, and a test platform. It supplies the approach velocity and steering on the host. The guest sends settings and cancels the first grab. On the second grab both processes must report the same landing position. A live factory session with two players is still untested.

## Playtest

1. Sprint toward a single 4 m wall, slide and jump. Keep moving forward until the grab starts. Release forward and check that you stay on top.
2. Disable Ledge Grab in Gameplay options and apply. Repeat the jump and confirm there is no grab. Restart the game and confirm it is still disabled. Re-enable it in Gameplay options and apply.
3. Walk off an edge without steering toward a ledge, clear a platform normally, and jump at two stacked walls or a platform with low headroom. There should be no catch or pop-up.
4. Approach a Dimensional Depot Uploader from each side with forward input. Check that the pull-up ends on the rim. Repeat on a Storage Container and try a jump that falls short of a Conveyor Splitter.
5. Slide-jump toward the Blueprint Designer console from outside. Release forward during the pull-up and check for a stable landing on the narrow strip.
6. Equip a tool and grab a ledge. Watch both hands lower during the lift and return as you cross the edge. Repeat and crouch midway to check that the equipment returns immediately.
7. Step off a higher platform and steer toward a lower ledge as you drop past it. Repeat without steering and check that you fall past it.
8. Fly toward a reachable edge. Check that you can keep flying after the pull-up. Repeat with the airborne option off, then check that a normal jump still works.
9. In a hosted session, try a grab as host and as guest. Disable the mod for one player, then check the other can still climb. Try crouching midway through a grab, changing settings, reconnecting and joining without the mod.

## Reporting issues

Include the game build, mod version, equipment, surface and jump direction. For co-op, say whether you played as host or guest and which mod versions were installed. A short reproduction is more useful than a full log. Remove account names, save names and local paths from any screenshots or log excerpts before posting.
