# Render backend research for Experimental Remaster Mode

## Pinned engine revision

The project currently pins `gbarecomp` to
`d637d9897f52bfefa9525e0d200229de6e3ee63f`. Backend conclusions in this
document refer to that revision.

## Existing GPU path

The engine already contains `src/runtime/hd_gpu_renderer.h/.cpp`:

- It obtains the active SDL OpenGL context and loads GL functions through
  `SDL_GL_GetProcAddress`.
- It requires an SDL renderer with render-target support.
- It accepts desktop OpenGL 3.0+ and Android OpenGL ES 3.0+.
- The current implementation consumes GBA PPU presentation jobs
  (`GbaHighResolutionFrame::DrawFrame`) and, in the native draw build,
  `GbaNativeDrawFrame`.
- It composites those GBA layers into an SDL target texture and returns that
  texture to the existing host presentation path.

This proves that the pinned engine has a usable GPU-composition foundation. It
does **not** mean the engine already has a 3D scene graph, mesh loader, depth
buffered world renderer, material system, or scene camera suitable for the
remaster. Those pieces still need to be developed.

## Host backend selection matters

The ordinary Windows host prefers Direct3D 11 when no renderer is explicitly
selected. In the engine's GPU-HD experiment path, Windows can prefer the SDL
OpenGL renderer; Android explicitly looks for SDL's `opengles2` renderer.
The current host code also checks that the selected renderer supports the
expected render-target and GL context capabilities before using its GPU path.

Therefore, Experimental Remaster Mode must not assume that an OpenGL context
exists in every Original Mode session. It must request/initialize its own
compatible graphics path only when the experimental mode is selected, or use a
backend abstraction that can provide the equivalent capabilities. A failure to
create the experimental context must return to Original Mode without blocking
startup.

## Architecture decision

- Keep the current Original Mode host backend and renderer selection unchanged.
- Do not enable `GBARECOMP_GPU_HD_EXPERIMENT` globally just to obtain a GL
  context; that would change renderer selection for the stable game path.
- Build a game-owned scene renderer under `src/remaster/`, with a narrow
  presentation-only input/output boundary.
- Reuse the engine's window and presentation lifecycle where safe, but do not
  reach into the private implementation of `HdGpuRenderer` or rely on its
  internal shader/state structures.
- The experimental renderer owns its GPU resources and releases them when
  disabled. It never reads or writes mutable guest state directly; it receives
  a validated immutable scene snapshot.
- If desktop GL 3.0 / Android GLES 3.0 (or a later agreed backend) is not
  available, mark the remaster renderer unavailable and continue with the
  original framebuffer.

## Next renderer milestone

A CPU reference renderer now validates perspective projection, triangle
rasterization, depth testing, basic directional lighting, and integer-block
sprite output. It remains outside the stable game executable. See
[RENDERER_PROTOTYPE.md](RENDERER_PROTOTYPE.md) for the exact supported features
and known limitations.

The next technical milestone is an accelerated experimental host renderer that
can initialize only after Experimental Remaster Mode is selected, allocate
isolated color/depth targets, draw a test mesh and a pixel-perfect sprite,
compose through the host presentation boundary, and release all GPU resources.
It must not change the host backend used by Original Mode.

The first real remastered area still requires a live ROM capture and verified
scene manifest as described in [REMSTER_FIRST_SLICE.md](REMSTER_FIRST_SLICE.md).
