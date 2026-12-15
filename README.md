# Virtual Light Machine VR and Neon VR

I built two music visualisers for Steam Frame. Virtual Light Machine VR runs the Jaguar light synth with 69 effects. Neon VR runs the Xbox 360 Blades visualiser with the same music panel and its own settings.

I rebuilt the particle rendering in both apps for true stereoscopic depth. Particles occupy different distances and can sweep past you as the effects wrap around you. VLM places individual marks in depth; Neon carries depth through its reconstructed feedback layers and draws near lights in 3D.

## Build

I use Ubuntu 24.04 or Ubuntu under WSL with Docker Buildx and Linux ARM64 emulation. Install curl, rsync, Git, Python 3 and `fonts-dejavu-core`. The scripts build their Docker image from `docker/linux.Dockerfile`. Run the command for the app you want from the checkout.

| App | What you supply | Build |
|---|---|---|
| Virtual Light Machine VR | [mwenge's free VirtualLightMachine.jag v0.1](https://github.com/mwenge/vlm/releases/tag/v0.1) at install time | `bash build-frame.sh` |
| Neon VR | Your unencrypted Blades 2.0.1888 `dash.xex` in `game/Neon/` before building | `bash neon/build.sh` |

For Neon I also use Clang 18, `g++-aarch64-linux-gnu` and an x86-64 host. The build downloads ReXGlue and the stb headers. It recompiles the guest locally. I can't share the dashboard, generated code or resulting Neon package.

## Install on Steam Frame

Extract the matching archive from `build/`. Copy the file into the extracted directory beside the executable. I use these SHA-256 hashes.

| Archive | File inside the extracted directory | SHA-256 |
|---|---|---|
| `VirtualLightMachineVR-arm64.tar.gz` | `VirtualLightMachineVR/VirtualLightMachine.jag` | `048c35f52a0b425a392805cb8faebffb18b04113e0fe4e561c7780a0b1a06586` |
| `NeonVR-arm64.tar.gz` | `NeonVR/dash.xex` | `38f9d594b923d2aaee0a0b79cc2a511172c6b8ed48d6ad4f243d8d05033f3ad1` |

Add each `LAUNCH-STEAM-FRAME.sh` as a separate Steam VR shortcut with Steam Linux Runtime 4 ARM64. I use 120 Hz.

## Music and controls

Press Menu and use the left stick to change Music.

| Source | What plays |
|---|---|
| Built-in | Night Circuit |
| Music Folder | MP3, FLAC, Ogg Vorbis and WAV files in `~/Music`, including subfolders. The app scans at launch, plays in path order and repeats. The option appears when it finds files. |
| System Audio | Whatever is already playing through the default output. The app reads the playback monitor and never opens the microphone. |
| AirPlay | Music sent to **Steam Frame** on the same network. Pick AirPlay here first, then choose the Frame as the output on your phone or Mac. |

AirPlay uses the existing `steam-frame-airplay.service` and `steam-frame-airplay-follow.service` user units. I start them on demand and leave the boot settings alone. Switching away, pausing, losing focus or quitting stops the units the app started. If you already had a receiver running, it keeps running. Use System Audio for a receiver you manage yourself. The monitor sees the whole output mix, including other apps.

| Control | Action |
|---|---|
| Menu | Show or hide the panel |
| Left stick | Choose a row with up or down and change it with left or right. With the panel closed, steer effects that support it. |
| X / Y | Previous or next effect |
| A | Pause or resume the visualiser and its own playback |
| B or tap View | Close the panel |
| Hold View for one second | Recentre the world and panel |
| Left grip and right stick horizontally | Change world size |

In VLM, turn Ribbons and Near Lights down to zero to see the original effects alone. Neon keeps Blades' own idle stick sequences, which turn the camera and spin the feedback. Set `NEON_STILL=1` before launch to hold the camera still.

Set Sequence to Random Blend and the app picks the next effect for you while music plays. It holds each one for 24 to 44 seconds of sound, then changes on the next bass kick to one it hasn't shown recently. VLM starts the new effect on a second engine and mixes the two pictures over 2.5 seconds. Blades crossfades its own presets. X and Y still work and restart the timer. Silence and pause stop the clock.

## Linux desktop capture

I use CMake 3.20 or later with Ninja and a C++20 compiler. Install the development packages for SDL2, PulseAudio, libsndfile, mpg123, systemd, FreeType, GLEW, GL and X11. Put `VirtualLightMachine.jag` in the current directory for this check.

```sh
bash tools/sdk.sh build-sdk
cmake -S . -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Release -DVLM_SDK="$PWD/build-sdk"
cmake --build build-host --target vlmvr vlm_check
SDL_AUDIODRIVER=dummy build-host/vlm_check
build-host/vlmvr --capture
```

For Neon, run `NEON_HOST=1 bash neon/build.sh`. Configure a separate build directory with the same CMake options and the `-DNEON_DIR` it prints. Build `vlmvr` and `neon_motion` there. From `game/Neon/` run the resulting `neon_motion` for the motion test or `neonvr --capture` for a stereo pair.

The capture writes `pair.ppm`. I describe the feedback and depth calculations in [the rendering notes](docs/VR_ARCHITECTURE.md).

## Credits and licence

Jeff Minter made the original light synth. I used [mwenge's disassembly](https://github.com/mwenge/vlm) and the free build linked above. Thanks to Frogacuda and [Tempest Collection](https://github.com/jedeyesniv-art/Tempest-Collection) for the native work this builds on.

My code is [MIT](LICENSE). See [third-party notices](THIRD_PARTY.md) for the upstream code and build pins. Thanks to [Lightsynth Collection](https://github.com/jedeyesniv-art/Lightsynth-Collection) for the Neon port.
