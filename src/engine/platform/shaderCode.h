#pragma once

#include <stddef.h>

/*
 * The translated shaders that the executable carries. Each shader stage
 * exists in the three formats of shaders.md: SPIR-V for Vulkan, Metal
 * Shading Language for Metal and DXIL for Direct3D 12. The build generates
 * the definitions from shaders/compiled with cmake/embedShaders.cmake.
 */
typedef struct ShaderCode {
    const unsigned char* spirv;
    size_t spirvSize;
    const unsigned char* msl;
    size_t mslSize;
    const unsigned char* dxil;
    size_t dxilSize;
} ShaderCode;

/* The stages of shaders/sprite.hlsl. */
extern const ShaderCode SPRITE_VERTEX_SHADER;
extern const ShaderCode SPRITE_FRAGMENT_SHADER;
extern const ShaderCode VIDEO_VERTEX_SHADER;
extern const ShaderCode VIDEO_FRAGMENT_SHADER;

/* The stages of shaders/text.hlsl. */
extern const ShaderCode TEXT_VERTEX_SHADER;
extern const ShaderCode TEXT_FRAGMENT_SHADER;

/* The stages of shaders/terrain.hlsl. */
extern const ShaderCode TERRAIN_VERTEX_SHADER;
extern const ShaderCode TERRAIN_FRAGMENT_SHADER;
