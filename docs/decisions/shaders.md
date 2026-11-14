# Shaders

## Context

The GPU interface of SDL3 expects shaders in the native format of each
platform. Metal on macOS needs Metal Shading Language, Direct3D 12 on
Windows needs DXIL, and Vulkan on Linux needs SPIR-V. We want to write
every shader only once.

We considered four approaches:

- **Writing each shader three times by hand.** No tools are needed, but
  every shader exists in three copies that have to be kept in step.
- **Slang.** It is a modern shading language with a single compiler, but
  its support for Metal is still marked as experimental.
- **Translating shaders while the game starts.** This needs no build
  step, but the game would have to ship the translation libraries,
  which makes it larger and slower to start.
- **HLSL translated offline with SDL_shadercross.** This is the
  approach that the SDL project itself provides for its GPU interface,
  and it is the one we chose.

## Decision

Shaders are written in HLSL and kept in the `shaders` folder. The script
`tools/compileShaders.sh` uses SDL_shadercross to translate them into
SPIR-V, Metal Shading Language and DXIL. SDL_shadercross relies on
Microsoft's DirectX Shader Compiler and on SPIRV-Cross for this work.

The script only needs to run when a shader changes. Its output is small,
it is committed to the repository, and the build embeds it in the
executable. The normal build, the Windows cross-build and the Linux
build therefore never need the shader tools, and the game ships without
any extra libraries. SDL_shadercross is only needed on the machine of
whoever edits a shader.

The entry points of shaders are named `vertexMain`, `fragmentMain` and
so on. A function named `main` would be renamed to `main0` during the
translation to Metal Shading Language.

## Consequences

Whoever changes a shader must run the script and commit its output
together with the change. A test checks that the committed output
matches the current sources, so a forgotten translation is noticed.

The script writes its output into `shaders/compiled`, together with a
manifest of SHA-256 hashes that the test compares. `tools/README.md`
describes how SDL_shadercross was obtained and how to refresh it, and
`thirdMilestoneFirstPart.md` describes how the build embeds the output.
