# Ghost Recon Wildlands — Vector Motion Blur research

Initial DX11 diagnostic probe. Dumps DXBC and disassembly, records shader bind counts and native resource binding signatures by phase. No shader replacement or motion modification. Based on the Unity/Syndicate probe infrastructure, not a presumed identical shader ABI. ReShade 6.8 full add-on support. Use offline solo only, with no protected multiplayer session; do not bypass anti-cheat. If add-on loading is blocked, stop.

Install WildlandsShaderProbe.addon64 alongside GRW.exe. Open Wildlands Shader Probe overlay. Choose phases with corresponding in-game settings, close overlay, play briefly. Stop and save; exit. Zip %LOCALAPPDATA%\\WildlandsShaderProbe-v0.1\\GRW. If sharpening/grain toggles are absent, skip those comparisons. Shader dumps may be large; capture signatures are bounded. Compilation and runtime unverified. No assumption of identical engine versions or native object vectors.
