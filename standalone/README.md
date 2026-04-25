# AICraft Beta 1.7.3 Port

This directory contains the native standalone port bootstrap for Minecraft Beta 1.7.3.

Implementation choices:

- Target language: C++20
- Platform layer: Win32
- Renderer: OpenGL 1.x bootstrap with nearest-neighbor texture presentation
- Timing model: Beta 1.7.3 `Timer` ported directly from the deobfuscated client

Current milestone:

- Loads original texture/text assets from the provided Beta 1.7.3 jar
- Uses an external JSON config with uncapped FPS and VSync disabled by default
- Boots a standalone windowed executable with a Beta-derived tick loop
- Generates and renders a chunked terrain scene using Beta-style chunk dimensions and original block atlas textures
- Preserves a clean separation between config, timing, asset prep, and runtime code

Build:

```powershell
Set-Location C:\Users\bradl\Documents\aicraft\standalone
.\build.ps1
.\build\aicraft.exe
```

Headless smoke test:

```powershell
.\build\aicraft.exe --headless-test
```

Reference inputs:

- `C:\Users\bradl\Documents\aicraft\Beta 1.7.3 (1)\Beta 1.7.3\jars\minecraft.jar`
- `C:\Users\bradl\Documents\aicraft\Beta 1.7.3 (1)\Beta 1.7.3\minecraft\game\assets\indexes\b1.7.json`
- `C:\Users\bradl\Documents\aicraft\Beta 1.7.3 (1)\Beta 1.7.3\minecraft\source\...`

Next porting priorities:

1. Replace the interim terrain generator with a closer port of Beta 1.7.3 world generation and biome logic.
2. Port player physics, collision, and input handling against exact Beta constants.
3. Port lighting propagation, transparent block rendering rules, and chunk rebuild invalidation.
4. Port the original UI/gameplay stack and then move into block/entity behavior parity.
