# Ghost Recon Wildlands — Vector Motion Blur

A native Direct3D 11 ReShade add-on that replaces Wildlands' camera motion blur with a centered 32-sample shutter, combining depth-based camera reprojection with the game's available geometry motion vectors.

## Features

- Camera rotation and translation blur, including running and driving.
- Hybrid native RG16F object motion, with a limited camera fallback for weak vectors.
- Live intensity and maximum blur length, plus advanced motion/depth rejection and foliage controls.
- Native HUD and temporal history left untouched.
- Settings saved to ReShade.ini.

## Installation

1. Install ReShade 6.8 with full add-on support for the DX11 game.
2. Download the **Wildlands-VectorMotionBlur-v1.0** artifact from [Actions](https://github.com/takagiginjo/GR-Wildlands-MotionBlur/actions).
3. Extract WildlandsVectorMotionBlur.addon64 beside GRW.exe. Remove old versions and the shader probe.
4. Enable the game's own motion blur so the native pass is scheduled. Keep temporal AA enabled if available for hybrid vectors.
5. Open the Vector Motion Blur overlay.

Use offline solo only. Do not bypass anti-cheat; if loading is blocked, stop.

## Defaults

| Control | Default |
|---|---:|
| Motion blur intensity | 100% |
| Maximum blur length | 3% of screen height |
| Object motion scale | 100% |
| Motion edge protection | 35% |
| Motion rejection | 30% |
| Thin geometry recovery | 60% |
| Foliage edge refinement | 65% |
| Zero-vector camera fallback | 35% |

The camera path falls back automatically when the same-frame temporal vector input is unavailable. Native object vector coverage is not universal. The foliage refinement is a depth-based heuristic, not a material-specific filter.

## Compatibility

This add-on does not modify sharpening, film grain, or implement DLSS. A separate DLSS mod was reported to work well with the tested renderer and resolve sharpening; its compatibility depends on the particular version and configuration. The v1.0 final cleanup and small silhouette adjustment require final build and gameplay validation.

## Build

Use the Windows GitHub Actions workflow, which compiles HLSL with FXC and the add-on with MSVC using ReShade 6.8. The diagnostic source and workflow are retained in the archived v0.6 branch, not main.

## Development

Based on iterative in-game testing, shader analysis and AI-assisted implementation. v0.6 is archived as `known-good/hybrid-v0.6-foliage`. v1.0 preserves the red-depth reconstruction and hybrid selection, tidies the overlay and adds a small cross-depth silhouette refinement.
