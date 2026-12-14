# Virtual Light Machine VR



The worker sends the same 735 stereo pairs to the playback path and the VLM for each 60 Hz step. File and synth playback advance from samples consumed by SDL. Live sources use the OpenXR display clock and bounded PulseAudio input. The worker publishes a complete scene for both eyes. Pose updates continue between VLM steps.

I follow marks through the Jaguar's six effect slots, delay lines and feedback blits. Alpha and Epsilon carry their projection divisors. I use the slot, age and sound at the time each mark appeared to place the other strokes. The original VLM draws at 454 × 240. Frame renders 2160 × 2160 per eye.

After two generations of moving feedback I draw those pixels together on a curved surface. Its depth follows the local brightness, projection, motion and delayed music. I smooth the result in inverse metres to keep the stereo separation stable. New marks and stationary echoes keep their individual depths. I remove each of those pixels from the surface so it only appears once.

On a musical attack I trace contours through the current marks in their own colours. The shape approaches, opens around you and leaves a fading trail as it passes. The rotation comes from the direction the VLM is moving the pixels. Individual particles follow those paths too. When there's no motion vector they spread out from the centre.

Each sample has a position and a radius in metres. I draw the projected density of these small overlapping volumes with instanced draws in each eye. Both eyes use one interpolation time between audio steps and one fade near the head and panel. At the default scale some particles get as close as 46 cm to the centre. Leaning into a light fades it out by 28 cm.

## Neon VR

Blades plays a stick sequence when you leave the controls alone. It turns the camera and spins the whole feedback image, and I keep it in VR. `NEON_STILL=1` turns it off. The presets get their music bands and controller buttons either way.

For Random Blend the bass bands are log-compressed, so a 15% rise over the recent average marks a kick. On the Frame a Neon preset change costs one 14 to 19 ms step while Blades loads it, then a few slow frames. Two 30-second runs with four changes each missed 2 and 4 intervals. VLM's blend held 120 Hz with none.

The original feedback passes draw at 512 × 512. I rasterise those same passes at 1536 × 1024 to give the 180° wrap more detail. The final mix runs at 2384 × 1344 at the same 60 ticks per second. The headset tracks each eye independently.

I keep each finished pass in place until the next write. When that write is a clear, I can swap texture handles and skip copying the pixels. The last pass can stay there through the end of the tick. I compile each effect separately. That lets a simple sprite skip the code for the blur and displacement shaders. The two common final mixes have their own programs too. I batch consecutive masks with the same settings into a single draw, keeping their triangle order. I stop at a resolve or any draw that reads a light layer.

I keep the sky mesh on the GPU and update just the animated ribbons. Once the first scene is up, I draw the next feedback passes after submitting both eyes. A 60 Hz clock sets when to show each scene. The player can hold one early scene while the current one waits its turn, since the audio callbacks and the visualiser use different block sizes.

I split the light into three ranges before the additive draws overlap. The mix and warp shaders follow the original texture coordinates. I smooth each range's share of the final pixel over a few ticks and apply it to the current colour. That way a drum hit can light up straight away without moving the whole image towards you.

Each range now has its own shape. I keep a brightness-weighted measure of the original geometry's perspective depth in the two nearer layers. I carry it through the same warps as the picture, letting older echoes recede. The guest still gets its original alpha. I use local light levels for relief in all three layers, including the distant feedback where I don't have individual depths.

I update an 80 × 48 grid of inverse distances once per visualiser tick. Both eyes use the same grid and look up the full-resolution colours. I limit how far adjacent points can separate and how fast each point can change depth. At Depth 0 the three layers line up again. Even at half size the full picture stays at least 78 cm from the tracking origin. This is a reconstruction. I can't recover separate shapes once they've been mixed into a single flat input.

Near Lights takes a moving sample of the current preset's projected vertices. Their colours follow the original vertex colours. The corresponding music bands light them up as they travel past you. Set Near Lights and Ribbons to zero to inspect the stereo mix on its own.

## How I tested it

I checked all 69 VLM effects against silence and compared same-eye captures byte for byte. In Neon I used `tests/neon_relief.py` on the grid traces from five presets. The steepest foreground slope on preset 1 fell from 18.20 to 3.91 inverse metres per radian when I limited the difference between neighbours. I use `tests/neon_raster.py` to compare detail in two captures.
