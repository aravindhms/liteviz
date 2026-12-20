# LiteViz

An ultra-lightweight (~581 KB standalone `.exe`, zero external runtime dependencies) system audio visualizer for Windows.

LiteViz captures whatever audio is playing on your default Windows playback device via **WASAPI Loopback** (Spotify, YouTube, browsers, VLC, games, etc.) and renders **77 GPU-accelerated reactive shaders** in **Direct3D 11**. Designed to run smoothly when your PC is idle or alongside daily work, with minimal CPU/memory footprint and an optional 30 FPS Eco Mode.

## Download

Grab the latest standalone `liteviz.exe` from [Releases](https://github.com/aravindhms/liteviz/releases/latest) — no installer, DLLs, or runtime packages needed.

## Screenshots

### Visual Settings & 77-Scene Selector (`M` / `Tab`)
![LiteViz Settings UI](assets/settings.png)

### Visualizer Gallery
| Ring of Fire | Retro Waves |
| :---: | :---: |
| ![Ring of Fire](assets/ring-of-fire.png) | ![Retro Waves](assets/retro-waves.png) |
| **Chroma Beats** | **Polyrhythm** |
| ![Chroma Beats](assets/chroma-beats.png) | ![Polyrhythm](assets/polyrhythm.png) |

## Features

- **System-Wide Audio Capture**: WASAPI loopback capture with a 2048-point Hann-windowed FFT, 64 logarithmic frequency bands, waveform capture, onset/beat detection, and automatic gain control (AGC).
- **77 Built-In Visualizers**: From neon waveform mosaics, LED equalizers, MIDI pads, and polyrhythmic rings to volumetric fire, cosmic tunnels, fractal grids, and ambient night skies.
- **Tabbed Scrollable Settings UI (`M` / `Tab` / Right-Click)**: Spacious Windows-style two-tab interface with a large scrollable **Visualizers (77)** preview browser (mouse wheel, `PgUp`/`PgDn`, `< Prev` / `Next >`, scrollbar), quick **Auto/Shuffle/Random** bar, and a dedicated **Playback & Settings** tab with descriptions and automatic saving to `liteviz.ini`.
- **Flexible Display Modes**: Fullscreen (`F` / `F11` / Double-Click), borderless window (`B`), Always-on-Top (`T`), Eco Mode 30 FPS cap (`E`), Keep-Screen-Awake toggle (`K`), and auto-hiding HUD + cursor after 2.5 seconds of inactivity.

## Scenes

1. **Glow Cubes** — Radial glowing wireframe cube wheel
2. **Monster Spectrum** — Wide pink mirrored equalizer with space bokeh
3. **Top & Bottom** — Mirrored vertical neon light pillars
4. **Ring of Fire** — Volumetric turbulent blackbody fire ring
5. **PlaneState** — Swirling electropaint 5-petal helix
6. **Starburst** — Volumetric cyan radial light rays
7. **LineBounce** — Bouncing neon laser polyline
8. **Spider's Web** — Crisscrossing 3D neon web strands
9. **Line of Fire** — Airy turbulent blackbody flame wall
10. **Trinity** — Swirling 3-lobed electropaint loop
11. **Ribbon Dance** — Interlocking rainbow spirograph crown
12. **Particle Star** — 6-arm swirling cyan particle turbine
13. **Information Flow** — Digital matrix data stream grid
14. **Beyond the Stars** — Sweeping green-to-blue harmonic harp
15. **Turn Table** — Twin tilted glowing green vinyl discs
16. **Disco Ball** — Golden faceted mirror sphere and god rays
17. **Block Spectrum** — Green LED block equalizer matrix
18. **Color Blocks** — Multicolor rainbow LED equalizer with peak-hold caps
19. **Nebula Tunnel** — 3D audio-warped space vortex
20. **Plasma Ribbon** — Layered harmonic waves and orbital halo
21. **Kaleido Mandala** — Symmetrical geometric pulse
22. **Aurora Drift** — Calm ambient northern-lights screensaver
23. **Basic Visualizer** — Center-mirrored B2-spline spectrum flame and wave halo
24. **Retro Waves** — 80s skewed neon mosaic waveform on CRT phosphor mesh
25. **Pulse Waves** — Five glowing horizontal harmonic pulse filaments
26. **Chroma Beats** — Arching rainbow vertical pinstripes and rising wisps
27. **Audiosurf III** — Mirrored polar optical eclipse corona ring
28. **Circular Dots** — 80-dot colorful circular FFT ring
29. **Spectrum Wheel** — Segmented cyan radial FFT wheel and violet pulse ring
30. **Polyrhythm** — 21 concentric pentatonic orbital rings with radial chime flashes
31. **Arcane Reactor** — Swirling cyan vortex core with stippled concentric interference arcs
32. **Radial Spectrum** — 72-bar rainbow equalizer ring on a starry night backdrop
33. **Fiber Optics** — Spinning glowing fiber-optic cable tunnel with racing data pulses
34. **MIDI Pad Matrix** — 3D bevel-lit 8×8 translucent silicone MIDI pad grid with diffused RGB LED hotspots
35. **Cathode Scope** — Sweeping phosphor-green CRT electron beam oscilloscope with etched graticule
36. **Polar Arcs** — 32 concentric polar rainbow frequency arcs with glossy floor reflections
37. **Bouncing Bars** — Horizon-mirrored rainbow capsule frequency bars over a deep blue floor
38. **Neon Ripples** — Concentric wavy neon cyan and magenta glowing rings
39. **Neon Pulse** — Kaleidoscopic shape-morphing mandala with ribbons and shatter rings
40. **Radial Vortex** — 30 concentric segmented rainbow equalizer cones inside cosmic noise mist
41. **Losange Fractal** — Recursive rotating glowing diamond tiling
42. **Neon Ring EQ** — Radial dashed cyan-to-pink neon ring with sweeping orbit arc
43. **Jellify** — Liquid 10-fold kaleidoscopic warping neon orbs
44. **Cyber HUD Ring** — Orbiting frosted-glass dual telemetry ring over deep space
45. **Singularity Bars** — Gravity-warped inward starfield with 48-bar FFT event horizon
46. **Spectral Mosaic** — Palette-shifted symmetrical kaleidoscopic FFT grid
47. **LED Matrix** — Full-screen glowing rainbow circular LED equalizer dots
48. **Fractal Beat Grid** — 3D raymarched folding box lattice with beat strobe waves
49. **Snowflake Fractal** — Koch snowflake fractal contour with radial spectral glow
50. **Polar Wave Scope** — Polar FFT starburst with glowing oscilloscope overlay
51. **HexaFFT** — Layered multi-scale hexagonal tiling modulated by FFT bands
52. **Cyan Gold Ring** — Rotating 32-bar cyan, rose, and gold sunburst spectrum
53. **Prism Singularity** — 8-scene audio-reactive tunnel and kaleidoscope medley
54. **Infernal Spectrum** — 128-bar blazing fire-gradient equalizer with peak dots
55. **Polar Ring Scope** — Split rainbow FFT and inner waveform contour ring
56. **Fractal Music** — Quantized-angle fractal concentric bloom chain
57. **Chromatic Waves** — 5-layer pastel sine and cosine-noise horizon waves
58. **Sound Flower** — Waveform-deformed golden lotus flower
59. **Particles Dance** — Polar orbiting rainbow bokeh and interference mesh
60. **Crimson Aura** — Mirrored ruby-magenta polar spectral burst
61. **All Night** — Radial plasma interference ripples
62. **Halo Rainbow** — 7-tap smoothed rainbow angular FFT halo
63. **Synesthetic Rings** — Rotating overlapping orbital circle interference
64. **LED Disco Globe** — 3D beveled mirrored grid globe with glowing EQ ring
65. **Teal Segment EQ** — 24-bar teal segmented equalizer matrix with peak hold
66. **Brain Core** — Folded kaleidoscopic neural ray-marching mosaic
67. **Wiggly Ring** — RGB-diverged audio-wiggling circular waveform
68. **Neural Lava** — Molten amber multi-octave cellular interference glow
69. **MusicBoy EQ** — Retro olive monochrome handheld LCD spectrum matrix
70. **Lissajous Beam** — Glowing blue-gold Lissajous ribbon with beat dispersion
71. **Music Tunnel** — 3D neon cube tunnel with traveling polar frequency waves
72. **12-EDO Spiral** — Musical pitch chromatic spiral across 12 semitone steps
73. **Bass Speaker** — Rippling metallic hex speaker grill with acoustic waves
74. **Cosmic Disc** — Volumetric 36-ring tilted filament accretion disc
75. **Dot Globe** — 3D white Voronoi dot-matrix rotating sphere
76. **My Beat Ring** — Shaking neon beat ring, 40 radial bars, and cosmic starfield
77. **Pixel Frequencies** — Circular rainbow dot-lattice spectrum visualizer

## Usage & CLI Flags

```bat
liteviz.exe
```

Optional command-line flags:

| Flag | Description |
| --- | --- |
| `-f`, `--fullscreen` | Start in fullscreen |
| `-b`, `--borderless` | Start in borderless window mode |
| `-t`, `--top` | Keep window always on top |
| `-e`, `--eco` | Eco mode (30 FPS cap for minimal GPU/battery usage) |
| `-s <1..77>`, `--scene <1..77>` | Start on a specific scene number |
| `--no-auto` | Disable 30-second automatic scene cycling |
| `--shuffle` / `--no-shuffle` | Enable (default) or disable random scene shuffling |

## Controls

| Input | Action |
| --- | --- |
| `M` / `Tab` / Right-Click | Open/Close Settings Menu (or click `Settings [M]`) |
| `Space` / `Right` / `Left` | Next scene (random when Shuffle is ON) / Previous scene |
| `1` – `9`, `0`, `-`, `=` | Jump directly to scenes 1–12 |
| `F` / `F11` / Double-Click | Toggle fullscreen |
| `B` | Toggle borderless window |
| `T` | Toggle Always-on-Top |
| `A` | Toggle Auto-Cycle |
| `R` | Toggle Random / Shuffle mode |
| `S` | Toggle Punchy / Chill audio smoothing |
| `G` | Toggle Auto-Gain Control (AGC) |
| `Up` / `Down` | Adjust audio sensitivity |
| `E` | Toggle Eco Mode (30 FPS) |
| `K` | Toggle Keep-Screen-Awake |
| `H` / `F1` | Toggle keyboard shortcut help overlay |
| `Esc` / `Q` | Exit fullscreen / Quit |

*(Mouse cursor and bottom HUD auto-hide after 2.5 seconds of inactivity.)*

## Building from Source

Requires MinGW-w64 (`g++` with C++17 and `windres`) on `PATH`:

```bat
build.bat
```

## Acknowledgments

Built with native Win32, Direct3D 11, DXGI, and WASAPI. Scenes 23–77 incorporate HLSL adaptations inspired by community Shadertoy visualizers (`lsdGR8`, `XsGBzK`, `4tS3W3`, `lsffWX`, `MsBXRK`, `ldKSDh`, `wsjXzD`, `XXjXzz`, `fcBGzc`, `NXVXDz`, `33yyDd`, `NcdXW4`, `XfVyDK`, `4lySzy`, `W3y3Wy`, `tlf3R8`, `33dfzr`, `lcjBzt`, `dlfcWS`, `f3jSDV`, `4fVcDK`, `sXtSDS`, `wXfcDl`, `fcyGRV`, `dtlfDl`, `NttSRS`, `msVBRc`, `4sKBDW`, `3tsczj`, `tccXR2`, `fXV3zd`, `WfyczG`, `WXGBDm`, `Xs3yDH`, `tlySzm`, `Msf3Dn`, `MdfBz7`, `XdfcWl`, `3lsXRf`, `fsK3RD`, `Wt2cWR`, `dstyRl`, `wfdGW8`, `ft3yzN`, `4sK3WG`, `WfsSWl`, `WXdBD8`, `NcSGDD`, `s3jSWz`, `X3jXDw`, `sflXz4`, `NX2Szy`, `tf3fDf`, `t3ScRD`, `tfV3WG`).
