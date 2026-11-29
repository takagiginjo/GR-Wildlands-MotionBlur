# Ghost Recon Wildlands — Vector Motion Blur research

Initial DX11 diagnostic probe. Dumps DXBC and disassembly, records shader bind counts and native resource binding signatures by phase. No shader replacement or motion modification. Based on the Unity/Syndicate probe infrastructure, not a presumed identical shader ABI. ReShade 6.8 full add-on support. Use offline solo only, with no protected multiplayer session; do not bypass anti-cheat. If add-on loading is blocked, stop.

Install WildlandsShaderProbe.addon64 alongside GRW.exe. Open Wildlands Shader Probe overlay. Choose phases with corresponding in-game settings, close overlay, play briefly. Stop and save; exit. Zip %LOCALAPPDATA%\\WildlandsShaderProbe-v0.1\\GRW. If sharpening/grain toggles are absent, skip those comparisons. Shader dumps may be large; capture signatures are bounded. Compilation and runtime unverified. No assumption of identical engine versions or native object vectors.

## v0.2 targeted RG16F diagnostic
Capture t5 of actual native pixel shader B7909055_4164 before the immediate draw, once per armed phase after 60 presents. Query-gated raw half-float XY readback. The shader multiplies XY by 0.5 and uses it in reprojection; candidate semantic coverage still unknown. Original archive shows geometry passes with RT5 bound but many do not declare o5, so binding alone does not establish a writer. Output %LOCALAPPDATA%\\WildlandsShaderProbe-v0.2\\GRW. No rendering modifications. Build/runtime unverified.

## Renderer v0.1 (experimental)
Native PS B7909055 (4164 bytes) immediate direct draws only, RG16F t5 times 0.5 and optional sky reprojection using native PS CB5 slice. Depth t2. Native MRT resolve first, blur RT0 only, RT1 unchanged (assumed history; verify). RGB10 typed UAV store required. 32 centered taps, alpha unchanged, default rejection 0, live settings not persisted. Native zero velocity preserved; no synthetic camera fallback. TAA required. No sharpening/grain changes. Remove probe when testing. Offline solo only, no anti-cheat bypass. Compile/gameplay unverified.

## v0.2 native camera shutter
Replaces exact PS 00D4397A (1748 bytes), recorded in AA-off and TAA-on phases. Preserves t0 scene, t1 depth green, s10, b1[160].x, b2[39..42], b5[0,1,3], and depth-derived output alpha. New b13 settings. Native shutter multiplier optional, alpha protection adjustable (default 0), 32 centered jittered taps. No TAA output modifications, no object-vector integration yet. Keep stock MB on for pass scheduling; AA-off behavior and live draw coverage still need runtime verification. Build unverified.

## v0.3 hybrid experiment
Same native camera shader replacement. Captures the RG16F t5 SRV at the known temporal consumer on the immediate context; only uses it if observed earlier in the same present interval, same device and dimensions. No history output modification. Alpha-region mode chooses native total displacement (including zeros) for alpha>0.5; nonzero mode tests the alternative. Camera-only mode retains v0.2 with translation boost 100%. Translation boost extrapolates the difference from depth-zero reprojection, an unverified depth convention, not a corrected camera matrix. Native vectors assumed total UV displacement after 0.5 scaling; sign/coverage unverified. TAA off or later consumer order may leave native motion unavailable; fallback camera only. No sharpening changes. Build/runtime unverified.

## v0.4
Corrected DXBC destination-mask swizzle: t1.yzxw written to r0.z selects source x, not y. Red depth default; green comparison retained. Private RG16F snapshot at temporal consumer prevents later resource reuse from changing sampled motion. Optional alpha/depth boundary rejection (50% default). Depth debug. Native geometry semantics and TAA-off capture remain unverified. Build/runtime unverified.
