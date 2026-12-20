# Soft Baking

[Français](README.fr.md) · English | Unreal Engine 5 · Editor · **0.3.0 alpha**

Turn opaque static props into individual Unlit surfaces in a new level. The source meshes, transforms, hierarchy, collisions and material assets stay shared. Each converted actor receives a separate HDR texture and a material override. No runtime plugin is required by these generated assets.

## Install on Windows

1. Close Unreal Editor. Place this repository in `<Project>/Plugins/SoftBaking`. The descriptor should be directly inside that folder.
2. Build your project's **Development Editor** target with the matching UE5 C++ toolchain. For a Blueprint-only project, build the plugin separately with Unreal Automation Tool, then copy the packaged folder to `Plugins/SoftBaking`. Use a **new, empty output directory outside the repository**.
3. Enable **Soft Baking** in **Edit → Plugins** and restart.

```powershell
& "$Engine/Build/BatchFiles/RunUAT.bat" BuildPlugin "-Plugin=$PWD/SoftBaking.uplugin" "-Package=$Output" -TargetPlatforms=Win64
```

Set `$Engine` to the engine's `Engine` directory and `$Output` to the new destination. Run from a clean checkout. Each engine build needs its own binaries.

## Bake a level

1. Start with a small, saved map under `/Game`. Save all assets, stop PIE and let shaders and textures finish loading. World Partition, external actors and streaming levels are blocked.
2. Add the **actor tag** `SoftBakeSkip` to props or native lights you want to preserve. Use it for moving, reflective, animated or vertex-displaced surfaces.
3. Open **Tools → Soft Baking → Analyze level**. The count is provisional. The plugin considers native static mesh actors with static mobility and opaque, single-sided materials. Blueprint subclasses, child actors and instanced foliage are outside the conversion.
4. Choose **Backup + Bake** at **256**, **512** or **1024** pixels per object. A single fixed size applies throughout the run. Confirm the new destination.
5. The editor opens the copy. If any candidate was skipped or a component still has a lit or unknown material slot, lights stay on. The Output Log lists affected components. Otherwise you can hide native root light components in the copy or keep them for hybrid use. Keep lights for spawned actors, effects, fog or other dependencies the material scan cannot detect. Environment settings, GI and post-processing remain unchanged.
6. Find the result in `/Game/SoftBaking/B_<UTC>_<id>/Baked`. Check the Output Log for skipped actors. Cancellation or an error can leave assets in this output folder.

## Backup and recovery

Before Save As, the plugin copies the saved map and recognized adjacent package files, including conventional `_BuiltData`, to `Saved/SoftBaking/Backups/<UTC>_<id>/`. It checks sizes and MD5 checksums and writes `verified.txt` last. A failed check blocks conversion. An unsaved or modified map must be saved first.

Normally, reopen the original level. For recovery, close the editor, preserve the current files separately, verify the manifest and restore the matching set to the original path in a **working copy** of the project. Open the map and verify its references. The backup shares the project disk and excludes referenced assets, configuration, plugins and unsaved changes. Keep a separate project backup.

## How it works and where it fails

The plugin rasterizes LOD0 triangles in the existing lightmap UV channel. It looks up HDR color and depth from six temporary scene captures per mesh. If at least 0.1% of valid UV texels are missing, eight diagonal views of the complete scene try to recover them with their shadows. An isolated pass fills remaining holes. It can miss shadows from other objects. Earlier samples are never overwritten by the next pass. The Output Log breaks down scene, isolated and dilated texels. Oblique samples are included in the scene total.

For hybrid levels, tag large surfaces that need dynamic cast shadows, such as a lawn under trees, with `SoftBakeSkip`. These surfaces stay lit and the plugin keeps the lights on. Neither level cameras nor Sequencer drive the bake.

A containment check tests the centre and corners of the object bounds against larger candidate meshes using signed solid angles. It is a heuristic for closed, outward-facing solids. Objects with no initial coverage, invalid UVs, detected overlaps, over 5% missing coverage after recovery or holes after eight dilation passes are skipped. UE 5.0–5.3 use half-float depth and skip bounds radii over 200 m.

This approximation can freeze reflections, miss indirect lighting or produce seams and color bleed. Check concave objects, thin surfaces, other LODs, Nanite fallback geometry and exposure. Moving a baked object leaves its captured lighting fixed. The plugin does not generate UVs, merge meshes, disable Lumen globally or reproduce a complete Lumen render. Individual textures and materials may raise memory and draw costs. Compare GPU time and memory on your target scene before deployment.

## Tested builds

The Win64 Development Editor build and the two-cube conversion test passed on UE 5.0.3, 5.1.1, 5.2.1, 5.3.2, 5.4.4, 5.5.4, 5.6.1, 5.7.4, 5.8.4, 5.9.0. For 5.3–5.6 the build environment excluded conflicting third-party plugins. The 5.1 test reported success but the unattended host had to be closed separately. Production performance has not been measured.

## Verification

In an isolated UAT **HostProject** with the plugin enabled, run the editor with a graphics device and the following arguments. The test creates temporary levels and changes the active map.

```text
-unattended -RenderOffscreen -SoftBakingScratch -ExecCmds="Automation RunTests SoftBaking.IsolatedCube" -TestExit="Automation Test Queue Empty"
```

Check for a successful test, a positive HDR peak and a converted count of 1/1. The test also covers a dirty map, refusal to overwrite a backup, source file integrity, a skipped cube and reloading both levels.

On UE 5.9, run `SoftBaking.StageLab` in the same disposable host. It saves PNGs in Saved, reloads the three results and temporarily forces lights off in memory for comparison. On a stage with 17 separate props, 13 of 14 candidates converted at each size. The enclosed cube was skipped. A Blueprint, a movable object and a tagged prop kept their materials. The guard retained the lights. At 512 px, the share of UV texels recovered in isolation fell from 30.1% to 18.2% compared to 0.2. Greater scene coverage does not guarantee better results everywhere. Check cast shadows at your delivery resolution.

### Architectural scene test

In a local UE 5.9 test using the ArchVis sample, native static mesh actors were set to Static in the test copy before all comparisons. The lawn was tagged `SoftBakeSkip` to preserve tree shadows. At 512 px, 0.3 converted 24 of 46 candidates versus 17 with 0.2. More surfaces changed, so the mean absolute RGB error against the source increased from 0.41 to 0.92 on a 0–255 scale. The best setting depends on the shot.

On an RTX 5070 Ti, median GPU timestamps for the 1080p offscreen capture were 2.209 ms before and 2.201 ms after the 0.3 bake. Three batches of 96 samples per state were measured after warm-up. This small difference falls within run-to-run variation. These numbers cover one fixed view in the editor and do not establish an FPS improvement.
