# Soft Baking

[Français](README.fr.md) · English | Unreal Engine 5 · Editor · **0.1.0 alpha**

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
5. The editor opens the copy. After capture, choose **No** to keep lights for hybrid scenes or **Yes** to hide native root light components in the copy. This can darken excluded objects. Blueprint lights, environment settings, GI and post-processing can still affect the scene.
6. Find the result in `/Game/SoftBaking/B_<UTC>_<id>/Baked`. Check the Output Log for skipped actors. Cancellation or an error can leave assets in this output folder.

## Backup and recovery

Before Save As, the plugin copies the saved map and recognized adjacent package files, including conventional `_BuiltData`, to `Saved/SoftBaking/Backups/<UTC>_<id>/`. It checks sizes and MD5 checksums and writes `verified.txt` last. A failed check blocks conversion. An unsaved or modified map must be saved first.

Normally, reopen the original level. For recovery, close the editor, preserve the current files separately, verify the manifest and restore the matching set to the original path in a **working copy** of the project. Open the map and verify its references. The backup shares the project disk and excludes referenced assets, configuration, plugins and unsaved changes. Keep a separate project backup.

## How it works and where it fails

Six temporary scene captures around each object record HDR color and depth. The plugin projects those samples into the existing LOD0 lightmap UV channel. It rejects out-of-range UVs, detected overlaps, more than 5% missing coverage or holes left after eight dilation passes. Level cameras and Sequencer are never used. UE 5.0–5.3 use half-float depth and skip bounds radii over 200 m.

This approximation can freeze reflections, miss indirect lighting or produce seams and color bleed. Check concave objects, thin surfaces, other LODs, Nanite fallback geometry and exposure. Moving a baked object leaves its captured lighting fixed. The plugin does not generate UVs, merge meshes, disable Lumen globally or reproduce a complete Lumen render. Individual textures and materials may raise memory and draw costs. Compare GPU time and memory on your target scene before deployment.

## Tested builds

The Win64 Development Editor build and the two-cube conversion test passed on UE 5.0.3, 5.1.1, 5.2.1, 5.3.2, 5.4.4, 5.5.4, 5.6.1, 5.7.4, 5.8.4, 5.9.0. For 5.3–5.6 the build environment excluded conflicting third-party plugins. The 5.1 test reported success but the unattended host had to be closed separately. No production performance benchmark or visual comparison has been completed.

## Verification

In an isolated UAT **HostProject** with the plugin enabled, run the editor with a graphics device and the following arguments. The test creates temporary levels and changes the active map.

```text
-unattended -RenderOffscreen -SoftBakingScratch -ExecCmds="Automation RunTests SoftBaking.IsolatedCube" -TestExit="Automation Test Queue Empty"
```

Check for a successful test, a positive HDR peak and a converted count of 1/1. The test also covers a dirty map, refusal to overwrite a backup, source file integrity, a skipped cube and reloading both levels.
