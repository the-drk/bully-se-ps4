# Checking the persistent scene overlay on PS4

Load an outdoor save and rotate the camera past buildings and trees. Check for
stationary silhouettes as the skyline moves, especially below the horizon.
Also check the loading screen, pause menu, HUD and fades.

The default mode is 7. Look for `scene-clear:` in `bully-boot.log` to see
the mode and which surfaces received a first-use clear. To compare modes on
the same build, put a single digit in `/data/bully-se-ps4/scene-clear.txt`
and restart the game. Remove the file to restore the default.

| Bit | Surface cleared before first use |
| --- | --- |
| 1 | 640×384 tiled scene color |
| 2 | 640×384 tiled scene depth and stencil |
| 4 | 1280×720 composite color |

Add the bits to combine them. Mode 0 disables these extra clears. Compare 3
and 4 to isolate the tiled scene from the composite. The existing
`BULLY_RESOLVE_HISTORY` switch controls destination images independently.

The detailed `ft` section of `cdstream-trace.txt` starts at the first tiled
color resolve with at least 250 color draws on the source that frame.
On color resolves, `clr` and `zclr` are the guest's color and depth clear
requests. `ztile` identifies the depth surface paired with that resolve.

## Isolating the full-screen effects

The renderer reads the first digit of `/data/bully-se-ps4/scene-view.txt`
at startup. This setting is independent of `scene-clear.txt`.

| Digit | Output |
| --- | --- |
| 1 (default) | Restore the current four-tile scene at the third full-screen color draw's resolve. Later draws, including the HUD, still run. This can change lighting, grading and blur. |
| 2 | Present the four-tile image directly for comparison. HUD and other later draws will be absent on matching frames. |
| 0 | Use the game's full post-processing chain. |

The workaround requires all four tiles from one frame and destination.
Mode 1 also checks for the full-size resolve sequence observed in gameplay.
Look for `scene-view: restored before HUD` or `scene-view: presenting raw scene`
in the boot log to confirm the selected path ran. The mode line alone only
reports configuration. Remove the file and restart to return to mode 1.

If the overlay survives mode 1, compare the same outdoor camera pan in mode 2.
If it survives there too, the tiled scene itself or the display path needs
investigation. The trace includes `post` lines with shader and input addresses.
For resolved inputs, compare `wf` (last written frame) with the draw's `f`.
