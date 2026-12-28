# Wakefield

**GPU-compute 2D nonlinear wavefield continuum, Mach-wake automation synthesizer & moving-clamp acoustic FX.**

Wakefield solves a real-time 2D nonlinear continuum PDE (`64²` to `256²` coupled cells at 48 kHz) directly on the host GPU (**Metal** on macOS, **Direct3D 11** `cs_5_0` on Windows, **Vulkan 1.1 SPIR-V** on Linux, with a bit-aligned exact **CPU Reference** solver for fallback and deterministic testing).

## Core Capabilities

- **Self-Adjoint Nonlinear Surface & Biharmonic Plate**: 9-point isotropic divergence $\nabla \cdot (c^2(|\Delta u|^2, \mathbf{x}, t)\nabla u)$ with 13-point von Kármán biharmonic stiffness, cubic buckling, and an analytic tangent-CFL stability clamp.
- **Kinetic & Supersonic Mach-Wake Automation**: Dragging or automating the 2D Exciter generates audible Stribeck stick-slip bow friction at low velocities and supersonic Mach-cone shockwaves when velocity exceeds local wave speed (`Mach >= 1.0`), even with zero audio input.
- **Moving Clamps & 2D Chiral Floquet Vortices**: Semi-implicit moving boundaries (*Sliding Vice*, *Iris Ring*, *Parabolic Mirror*, *Double Slit*) squeeze cavity pitch or create acoustic diffraction fringes in real time, paired with rotating space-time wave-speed modulation.
- **Zero-Wait Audio Thread Architecture**: Lock-free SPSC batch handoff to a dedicated high-priority GPU worker thread during live playback, and synchronous GPU pumping during offline DAW bounces for sample-identical renders.
- **Sub-Safe Stereo Output**: Dual bicubic Catmull-Rom pickups with LR4 Sub Pivot mono protection, 1 kHz Tilt EQ, 4 musical Motion lanes, 32-slot Modulation Matrix with per-route response curves, and 8 push-ready Macros per preset.

## Build & Test

```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev --output-on-failure
```

Offline render CLI:

```bash
./build/dev/tools/wk-render --preset presets/05_mach_cone_whip.json --out out.wav
```
