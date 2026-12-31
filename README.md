# Street Boxing 3D (`glut-boxing-3d`)

A 1v1 3D boxing game built in a single C++ file using **OpenGL** and **GLUT/freeglut** — with zero external textures, models, or audio files. Every visual element is rendered from OpenGL primitives, and all sound effects are synthesized in code at startup.

<!-- Add a screenshot or GIF later by uploading it to the repo and uncommenting the line below: -->
<!-- ![Street Boxing 3D Gameplay](screenshot.png) -->

---

## Features

- **100% Procedural 3D Graphics:** Fighters, referee, ring, ropes, arena, tiered stands, and crowd are built entirely from OpenGL primitives (`glutSolidCube`, `glutSolidSphere`, cylinders, quads, and stroke fonts).
- **Two-Bone IK Animation:** Jointed skeleton with inverse kinematics for arms and legs, head snapping on impact, breathing, exhaustion posture, and knockdown/get-up animations.
- **Dynamic Combat System:**
  - 1-2 combos (Jab → Cross), guard-breaking Uppercuts, and a charge-timed **Power Hook** with a green-zone sweet spot.
  - **Parry** (tap guard right before impact) and **Slip** mechanics that open counter-punch windows.
  - Hit-stop freeze frames, glove trails, impact starbursts, sweat particles, and dynamic facial bruising/cuts as health drops.
- **Full Match Flow:** Three 60-second rounds, 8-second corner breaks with recovery stools, a referee 10-count, TKO stoppages, points decisions, and sudden-death **Overtime** on ties.
- **Smart 3-Difficulty AI:** Choose between *Easy*, *Normal*, and *Hard* with adaptive footwork, combo queueing, guarding, slipping, and parrying.
- **Live 3D Arena:** Animated LED ribbon boards, cheering crowd with camera flashes, live jumbotron scoreboard, volumetric lighting beams, physics-driven spring ropes, and stencil-buffer planar shadows.
- **Synthesized Audio (Windows):** Procedural WAV sound effects (jabs, heavy hits, blocks, bell, crowd, countdown, whooshes) generated in memory and played via `winmm.dll` — no extra linker libraries needed.

---

## Controls

| Key | Action |
| :--- | :--- |
| `W` `A` `S` `D` / `Arrow Keys` | Footwork (camera-relative) |
| `J` or `Z` | Jab (press again quickly for Cross 1-2 combo) |
| `K` or `X` *(hold & release)* | Power Hook (release in the green zone for a Perfect Hook) |
| `L` or `C` | Uppercut (goes through guard) |
| `SPACE` *(hold)* | Guard |
| `SPACE` *(tap before impact)* | Parry |
| `E` or `SHIFT` | Slip a punch (opens a counter window) |
| `SPACE` *(tap rapidly)* | Get up when knocked down |
| `P` or `ESC` | Pause |
| `M` | Toggle sound on/off |
| `F` | Toggle fullscreen |

---

## Scoring & Rules

- **Clean Jab / Cross:** `+1` point
- **Clean Hook / Uppercut:** `+2` points
- **Knockdown:** `+3` points
- **Bonus:** `+1` for Counters, Parries, or Perfect Hooks
- **Round Length:** 3 rounds × 60 seconds (ties go to a 30-second sudden-death Overtime)
- **Win Conditions:** Knockout (10-count), TKO (3 knockdowns or referee stoppage), Overtime knockdown, or Points decision

---

## Building & Running

### Windows (Code::Blocks / MinGW + freeglut)
1. Open or create a GLUT/C++ project containing `main.cpp`.
2. Go to **Project → Build options → Linker settings → Link libraries** and add:
   ```text
   freeglut
   opengl32
   glu32
