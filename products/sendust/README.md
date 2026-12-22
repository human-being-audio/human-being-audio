# Sendust

**Physical Jiles–Atherton WDF magnetic tape machine & 4-head sub-safe nonlinear dub echo matrix.**

Sendust models ferromagnetic magnetic tape from physical first principles: a zero-allocation Wave Digital Filter (WDF) record/play head network coupled directly to a Jiles–Atherton magnetic hysteresis core across four calibrated oxide formulations (**Ferric**, **Chrome**, **Metal**, **Worn**) and four tape speeds (**3.75**, **7.5**, **15**, **30 IPS**).

Behind the magnetic head sits a four-head fractional Catmull-Rom Hermite tape transport with capstan inertia Doppler pitch glide, quadrature wow/flutter/scrape-flutter, oxide wear, and four dub feedback topologies — including an exact 4×4 orthogonal **Kronecker** Givens scattering matrix stabilized by a passive energy tank.

## Key Features

- **Physical Jiles–Atherton WDF Core**: Solves ferromagnetic remanence and coercivity (`dM/dH`) with a passivity guard and DC-bias asymmetry inside a WDF head inductance/gap capacitance network.
- **Standalone Tape Bus Mode**: Switch **Tape Bus** on to saturate and color the dry signal through the WDF head and speed-coupled Head Bump / Gap Loss / 1 kHz Tilt chain while keeping low-end sub frequencies anchored in mono.
- **4-Head Fractional Hermite Echo Matrix**: Six rhythmic head patterns (**1/4**, **Dotted**, **Triplet**, **Golden**, **Cascade**, **Wide**), tempo-synced or free ms, with smooth capstan pitch glide and per-head level/pan distribution.
- **Kronecker 4×4 Dub Feedback & Passive Energy Tank**: Push feedback past 100% (up to 115%) or engage **Sound-on-Sound Freeze** without runaway clipping.
- **Sub-Safe Mixing Guardrails**: Linkwitz-Riley 4th-order **Mono Sub Anchor** keeps low frequencies out of the echo feedback loop, pure-wet **Transient Shield** tucks sharp drum attacks out of the delay send, and **Sidechain Ducking** + **Mix Lock (Send mode)** integrate cleanly on both inserts and aux returns.
- **32-Slot Modulation Matrix & Playable MIDI Door**: Four Motion modulators, per-route response curves with `via` scaling, 8 performance macros, and MIDI-triggered **Send Throw**, **Freeze**, **Choke**, **Brake**, **Spring Kick**, or **Reverse**.

## Playing the factory bank

The 100 programs each have eight named macros. The first is a different gesture on every sound. The original 48 retain their host program numbers and sound at zero. Reloading a factory program gives you its revised macro routes.

| Host programs (one-based) | Library category | Try this |
| --- | --- | --- |
| 49–61 | Steppers | Play a rimshot through **Bassbin SOS**. Raise **Blackout** to close the loop filter and pull the echoes to the centre. |
| 62–74 | Motor | On a piano stab, drag **Thumb on the Hub** down in speed with **Drag**. Release it into the next beat. |
| 75–87 | Choir | Play one chord into **Rewind Hymn**. Push **Ground** to bring the octave repeats back to unison and shorten the trail. |
| 88–100 | Spring | Send a snare into **Chapel Exit**. **Ascend** takes the fifth to an octave, speeds up the heads and shortens the spring. |

In these four categories the input envelope plays a route, the mod wheel controls another, and Macro 5 brings in Mod 1 through the matrix’s Via column. Every program leaves at least four matrix slots free.

Run `python3 tools/assign_macros.py --check` here to verify the bank. After changing a gesture in that script, use `--rewrite` to write it to the factory JSON. The offline renderer accepts `--source dub` (default), `mix`, `bass`, `drums` or `noise`.

## Building

```bash
cd products/sendust
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev --output-on-failure
```

## License

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
