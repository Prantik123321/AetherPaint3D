# AetherPaint3D

Native C++20 3D texture painting and PBR material authoring for Windows x64.
Qt 6 Widgets, OpenGL 3.3 Core, Assimp, GLM, stb. No Python, Node or Electron.

**Status: 0.1.0, early.** The core and UI are tested on Linux with software OpenGL.
The Windows build and packaging pipeline has **not been run yet**, and nothing has
been tried on real Intel graphics. See [docs/LIMITATIONS.md](docs/LIMITATIONS.md).

## Get the Windows build

1. Put the contents of this folder at the root of a GitHub repository (the workflow
   must be at `.github/workflows/`). Use a branch, not `main`, if you prefer.
2. Push. The first run compiles Qt statically and can take well over an hour.
3. Download the `AetherPaint3D-Portable-win64` artifact, extract it, run `AetherPaint3D.exe`.

A tag such as `v0.1.0` also publishes a GitHub Release.

## What works

- Painting on the model in UV space, continuous across seams; 20 brushes; pen pressure
- Paint, fill, group and image layers; masks; 8 blend modes; undo and redo
- Base colour, roughness, metallic, normal, height, AO, opacity and emissive
- Six procedural smart materials; save and load your own; node editor
- UV viewer with islands, overlap display and layout export
- Import OBJ, FBX, glTF, GLB, STL, PLY, DAE, 3DS; export OBJ, glTF, GLB, STL, PLY
- CPU path-traced Render Studio: soft environment light, shadows, depth of field,
  bloom, transparent background, progressive and cancellable
- Project files, autosave and recovery; texture export with naming patterns and ORM

## Controls

| Action | Input |
|---|---|
| Paint | Left drag |
| Orbit | Right drag, Alt+drag, Space+drag |
| Pan | Middle drag, Shift+right drag |
| Zoom | Wheel or two-finger scroll |
| Brush size | `[` `]` |
| Clone source | Ctrl+click |
| Focus / reset / ortho | `F` / `Home` / `O` |
| Workspaces | Ctrl+1 to Ctrl+5 |

## Build

See [docs/BUILD.md](docs/BUILD.md). Other documents:
[file formats](docs/FILE_FORMAT.md), [dependencies](docs/THIRD_PARTY.md),
[QA checklist](docs/QA_CHECKLIST.md).
