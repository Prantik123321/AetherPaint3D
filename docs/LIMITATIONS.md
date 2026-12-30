# Known limitations (0.1.0)

## Not verified
- No Windows build has been compiled or run. MSVC or the newer library versions in
  vcpkg (Qt 6.11, Assimp 6, GLM 1.0) may need fixes; development used Qt 6.4,
  Assimp 5.2 and GLM 0.9.9 on Linux.
- No test on Intel HD/UHD hardware, a 4 GB machine, a touchpad or a pen tablet.
  Performance is unmeasured.
- FBX, DAE and 3DS import go through Assimp but have no test files here.
- The ZIP checks, dependency audit and clean-runner job exist but have never executed.

## Not implemented
- UV unwrapping (models must arrive with UVs); UDIMs
- Transform gizmos; selection outlines (the selected part gets a wireframe overlay)
- Viewport shadow maps currently support the first directional light only; ambient
  occlusion is not computed (the AO channel is painted or loaded, not baked)
- EXR; 16-bit texture export; a colour-space choice on export
- Import of embedded textures and of non-base-colour maps (a warning is shown)
- A separate "mask layer" type: masks belong to individual layers
- Smoothing groups, scene hierarchy (objects are listed flat), animation, skinning
- HDRI thumbnail browser; custom toolbar icons
- Texture streaming and lazy asset loading (layer tiles are sparse and copy-on-write)

## Behaviour to know about
- Smart materials, node baking, resizing, import, export and autosave run on the UI
  thread and block it, noticeably at 2048 px and above. Only rendering is in the background.
- Node baking evaluates every texel on one core.
- Blur and sharpen sample neighbours in UV space, so seams can remain visible.
- Point and spot lights always aim at the origin.
- A saved material's masks are UV-specific; on another model they will not line up.
- Lighting and camera edits are saved but not undoable.
- Undo keeps 15 steps (Low-End) or 40; changing texture size clears it.
- Two running instances share one autosave file.
- STL and PLY export do not preserve UVs reliably.
- The viewport uses an approximate real-time environment/PBR model; Render Studio
  uses the separate path tracer and can produce different results.
- The bundled Sunflowers Puresky preview is a compact 32x16 HDRI for low memory use;
  full-resolution OpenEXR import is not supported. Use a converted Radiance .hdr file
  for a higher-resolution custom environment.
