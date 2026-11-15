#include "engine/platform/graphics.h"

#include "engine/platform/platformState.h"
#include "engine/platform/shaderCode.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The graphics layer owns five pipelines. The terrain pipeline draws the
 * map's mesh of cell corners and blends its materials, and the sprite,
 * text, video and shadow pipelines draw the frame's quads from one buffer,
 * switching pipelines and textures between runs of quads. Every frame is
 * recorded into one command buffer: a copy pass uploads the quads, a
 * render pass gathers the frame's shadows in the shadow mask when it has
 * any, and a last render pass clears the target, draws the terrain and
 * then the quads, the mask among them.
 */

/*
 * The four planes of a video: brightness at full size, two colour
 * differences at half and the opacity at full size, or of one sample in an
 * opaque video, whose shader ignores it.
 */
enum {
    VIDEO_PLANES = 4,
    VIDEO_OPACITY_PLANE = 3,
    /* The largest sample of the sixteen-bit textures that hold more than 8 bits. */
    SIXTEEN_BIT_MAXIMUM = 65535,
};

struct GraphicsTexture {
    SDL_GPUTexture* texture;
    Uint32 width;
    Uint32 height;
};

/* The fragment uniforms of the terrain shader, laid out as its TerrainLook buffer. */
typedef struct TerrainLook {
    float materialScales[GRAPHICS_MAX_MATERIALS];
    float mapSize[2];
    float materialCount;
    float noiseStrength;
    /* The frame's ambient light, which falls on the ground as on the lit sprites. */
    float ambient[4];
    /* One for each material whose normal map the shader reads, zero for those without one. */
    float normalMapped[GRAPHICS_MAX_MATERIALS];
} TerrainLook;

/*
 * A corner of the terrain's mesh as the vertex buffer holds it: its place
 * in world units and its normal, each part a signed byte from -127 to 127
 * for -1 to 1, which the graphics card turns back into numbers; the fourth
 * byte only pads the vertex to sixteen bytes.
 */
typedef struct TerrainVertex {
    float position[3];
    int8_t normal[4];
} TerrainVertex;

struct GraphicsTerrain {
    SDL_GPUBuffer* vertices;
    SDL_GPUBuffer* indices;
    uint32_t indexCount;
    /*
     * The cells are laid into the index buffer chunk by chunk, each chunk a
     * square of TERRAIN_CHUNK_EDGE cells or less at the map's edges, from
     * the south-western one row by row, so a chunk is one range of indices.
     */
    Uint32 chunkColumns;
    Uint32 chunkRows;
    Uint32* chunkFirstIndex;
    Uint32* chunkIndexCount;
    SDL_GPUTexture* materials;
    /* The materials' normal maps, one layer each, or one texel each when no material has one. */
    SDL_GPUTexture* normalMaps;
    SDL_GPUTexture* weights;
    /* The light of every corner, one texel each, which the shadows of hills leave. */
    SDL_GPUTexture* light;
    /* The corners along each edge of the mesh. */
    Uint32 cornerColumns;
    Uint32 cornerRows;
    /* The weight samples along each edge, and the layers of four materials. */
    Uint32 weightWidth;
    Uint32 weightHeight;
    Uint32 weightLayers;
    Uint32 weightsPerCell;
    TerrainLook look;
};

enum {
    BYTES_PER_PIXEL = 4,
    VERTICES_PER_QUAD = 4,
    INDICES_PER_QUAD = 6,
    /* The quad buffers start with room for this many quads and double when a frame needs more. */
    FIRST_QUAD_CAPACITY = 4096,
};

/* The shadow mask only needs the strength of the shadow, in its alpha. */
static const SDL_GPUTextureFormat SHADOW_MASK_FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

/* Picks the shader format that the device's backend reads natively. */
static SDL_GPUShader* createShader(Platform* platform, const ShaderCode* code,
                                   SDL_GPUShaderStage stage, Uint32 samplerCount,
                                   Uint32 uniformBufferCount) {
    SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(platform->device);
    SDL_GPUShaderCreateInfo info = {
        .entrypoint = stage == SDL_GPU_SHADERSTAGE_VERTEX ? "vertexMain" : "fragmentMain",
        .stage = stage,
        .num_samplers = samplerCount,
        .num_uniform_buffers = uniformBufferCount,
    };
    if (formats & SDL_GPU_SHADERFORMAT_SPIRV) {
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.code = code->spirv;
        info.code_size = code->spirvSize;
    } else if (formats & SDL_GPU_SHADERFORMAT_DXIL) {
        info.format = SDL_GPU_SHADERFORMAT_DXIL;
        info.code = code->dxil;
        info.code_size = code->dxilSize;
    } else {
        info.format = SDL_GPU_SHADERFORMAT_MSL;
        info.code = code->msl;
        info.code_size = code->mslSize;
    }
    SDL_GPUShader* shader = SDL_CreateGPUShader(platform->device, &info);
    if (shader == NULL) {
        platformPrintError("SDL_CreateGPUShader");
    }
    return shader;
}

/*
 * Creates a pipeline from the two stages of a shader that draws triangle
 * lists from one vertex buffer into the platform's target format.
 */
static SDL_GPUGraphicsPipeline*
createPipeline(Platform* platform, SDL_GPUGraphicsPipelineCreateInfo* info,
               const ShaderCode* vertexCode, const ShaderCode* fragmentCode,
               Uint32 fragmentSamplers, Uint32 fragmentUniformBuffers) {
    info->vertex_shader = createShader(platform, vertexCode, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    info->fragment_shader = createShader(platform, fragmentCode, SDL_GPU_SHADERSTAGE_FRAGMENT,
                                         fragmentSamplers, fragmentUniformBuffers);
    info->primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info->rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    SDL_GPUGraphicsPipeline* pipeline = NULL;
    if (info->vertex_shader != NULL && info->fragment_shader != NULL) {
        pipeline = SDL_CreateGPUGraphicsPipeline(platform->device, info);
        if (pipeline == NULL) {
            platformPrintError("SDL_CreateGPUGraphicsPipeline");
        }
    }
    /* A pipeline keeps what it needs of its shaders, so they are released at once. */
    SDL_ReleaseGPUShader(platform->device, info->vertex_shader);
    SDL_ReleaseGPUShader(platform->device, info->fragment_shader);
    return pipeline;
}

/*
 * Creates a pipeline that draws the quads of the sprite batch into a
 * target of the description with the shader's two stages, which the
 * sprites, the videos and the shadow mask share.
 */
static SDL_GPUGraphicsPipeline*
createQuadPipelineFor(Platform* platform, const SDL_GPUColorTargetDescription* target,
                      const ShaderCode* vertexCode, const ShaderCode* fragmentCode,
                      Uint32 fragmentSamplers, Uint32 fragmentUniformBuffers) {
    SDL_GPUVertexBufferDescription buffer = {.slot = 0, .pitch = sizeof(GraphicsVertex)};
    SDL_GPUVertexAttribute attributes[] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(GraphicsVertex, x)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(GraphicsVertex, u)},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(GraphicsVertex, tint)},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(GraphicsVertex, owner)},
    };
    SDL_GPUGraphicsPipelineCreateInfo info = {
        .vertex_input_state = {&buffer, 1, attributes, sizeof attributes / sizeof attributes[0]},
        .target_info = {.color_target_descriptions = target, .num_color_targets = 1},
    };
    return createPipeline(platform, &info, vertexCode, fragmentCode, fragmentSamplers,
                          fragmentUniformBuffers);
}

/*
 * Creates a pipeline that draws the quads of the sprite batch over the
 * window's picture with the shader's two stages, which the sprites and the
 * videos share.
 */
static SDL_GPUGraphicsPipeline* createQuadPipeline(Platform* platform, const ShaderCode* vertexCode,
                                                   const ShaderCode* fragmentCode,
                                                   Uint32 fragmentSamplers,
                                                   Uint32 fragmentUniformBuffers) {
    /* The atlas holds premultiplied colours, so the source counts fully and covers by its alpha. */
    SDL_GPUColorTargetDescription target = {
        .format = platform->targetFormat,
        .blend_state =
            {
                .enable_blend = true,
                .src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .color_blend_op = SDL_GPU_BLENDOP_ADD,
                .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .alpha_blend_op = SDL_GPU_BLENDOP_ADD,
            },
    };
    return createQuadPipelineFor(platform, &target, vertexCode, fragmentCode, fragmentSamplers,
                                 fragmentUniformBuffers);
}

/*
 * Creates the pipeline that draws shadows into the shadow mask. Each pixel
 * keeps the strongest shadow that falls on it, so shadows that overlap,
 * such as a turret's and its hull's, darken the ground once and not twice.
 * The blend operations take the larger value and ignore the factors.
 */
static SDL_GPUGraphicsPipeline* createShadowPipeline(Platform* platform) {
    SDL_GPUColorTargetDescription target = {
        .format = SHADOW_MASK_FORMAT,
        .blend_state =
            {
                .enable_blend = true,
                .src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                .color_blend_op = SDL_GPU_BLENDOP_MAX,
                .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                .alpha_blend_op = SDL_GPU_BLENDOP_MAX,
            },
    };
    return createQuadPipelineFor(platform, &target, &SPRITE_VERTEX_SHADER, &SPRITE_FRAGMENT_SHADER,
                                 4, 1);
}

static SDL_GPUGraphicsPipeline* createTerrainPipeline(Platform* platform) {
    SDL_GPUVertexBufferDescription buffer = {.slot = 0, .pitch = sizeof(TerrainVertex)};
    SDL_GPUVertexAttribute attributes[] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(TerrainVertex, position)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, offsetof(TerrainVertex, normal)},
    };
    SDL_GPUColorTargetDescription target = {.format = platform->targetFormat};
    SDL_GPUGraphicsPipelineCreateInfo info = {
        .vertex_input_state = {&buffer, 1, attributes, sizeof attributes / sizeof attributes[0]},
        .target_info = {.color_target_descriptions = &target, .num_color_targets = 1},
    };
    return createPipeline(platform, &info, &TERRAIN_VERTEX_SHADER, &TERRAIN_FRAGMENT_SHADER, 4, 1);
}

static SDL_GPUSampler* createSampler(Platform* platform, SDL_GPUSamplerAddressMode addressMode) {
    SDL_GPUSamplerCreateInfo info = {
        .min_filter = SDL_GPU_FILTER_LINEAR,
        .mag_filter = SDL_GPU_FILTER_LINEAR,
        .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
        .address_mode_u = addressMode,
        .address_mode_v = addressMode,
        .address_mode_w = addressMode,
        .max_lod = 1000.0F,
    };
    return SDL_CreateGPUSampler(platform->device, &info);
}

/* Uploads a texture of one pixel of the colour. */
static GraphicsTexture* createPixel(Platform* platform, uint8_t red, uint8_t green, uint8_t blue,
                                    uint8_t alpha) {
    uint8_t pixel[4] = {red, green, blue, alpha};
    GraphicsImage image = {pixel, 1, 1};
    return graphicsCreateTexture(platform, &image);
}

bool graphicsStart(Platform* platform) {
    platform->spritePipeline =
        createQuadPipeline(platform, &SPRITE_VERTEX_SHADER, &SPRITE_FRAGMENT_SHADER, 4, 1);
    platform->flatNormals = createPixel(platform, 128, 128, 255, 255);
    platform->noGlow = createPixel(platform, 0, 0, 0, 0);
    platform->videoPipeline =
        createQuadPipeline(platform, &VIDEO_VERTEX_SHADER, &VIDEO_FRAGMENT_SHADER, VIDEO_PLANES, 1);
    platform->textPipeline =
        createQuadPipeline(platform, &TEXT_VERTEX_SHADER, &TEXT_FRAGMENT_SHADER, 1, 0);
    platform->terrainPipeline = createTerrainPipeline(platform);
    platform->shadowPipeline = createShadowPipeline(platform);
    platform->spriteSampler = createSampler(platform, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
    platform->materialSampler = createSampler(platform, SDL_GPU_SAMPLERADDRESSMODE_REPEAT);
    platform->weightSampler = createSampler(platform, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
    return platform->spritePipeline != NULL && platform->videoPipeline != NULL &&
           platform->textPipeline != NULL && platform->terrainPipeline != NULL &&
           platform->shadowPipeline != NULL && platform->spriteSampler != NULL &&
           platform->materialSampler != NULL && platform->weightSampler != NULL &&
           platform->flatNormals != NULL && platform->noGlow != NULL;
}

static void releaseQuadBuffers(Platform* platform) {
    SDL_ReleaseGPUBuffer(platform->device, platform->quadVertices);
    SDL_ReleaseGPUBuffer(platform->device, platform->quadIndices);
    SDL_ReleaseGPUTransferBuffer(platform->device, platform->quadUpload);
    platform->quadVertices = NULL;
    platform->quadIndices = NULL;
    platform->quadUpload = NULL;
    platform->quadCapacity = 0;
}

/*
 * Waits until the last offscreen frame is drawn and lets its fence go, so
 * at most one offscreen frame is ever in flight.
 */
static void awaitOffscreenFrame(Platform* platform) {
    if (platform->offscreenFrameFence == NULL) {
        return;
    }
    if (!SDL_WaitForGPUFences(platform->device, true, &platform->offscreenFrameFence, 1)) {
        platformPrintError("waiting for the last offscreen frame");
    }
    SDL_ReleaseGPUFence(platform->device, platform->offscreenFrameFence);
    platform->offscreenFrameFence = NULL;
}

void graphicsStop(Platform* platform) {
    awaitOffscreenFrame(platform);
    releaseQuadBuffers(platform);
    SDL_ReleaseGPUGraphicsPipeline(platform->device, platform->spritePipeline);
    SDL_ReleaseGPUGraphicsPipeline(platform->device, platform->terrainPipeline);
    SDL_ReleaseGPUGraphicsPipeline(platform->device, platform->videoPipeline);
    SDL_ReleaseGPUGraphicsPipeline(platform->device, platform->textPipeline);
    SDL_ReleaseGPUGraphicsPipeline(platform->device, platform->shadowPipeline);
    SDL_ReleaseGPUTexture(platform->device, platform->shadowMask);
    platform->shadowMask = NULL;
    SDL_ReleaseGPUSampler(platform->device, platform->spriteSampler);
    SDL_ReleaseGPUSampler(platform->device, platform->materialSampler);
    SDL_ReleaseGPUSampler(platform->device, platform->weightSampler);
    graphicsDestroyTexture(platform, platform->flatNormals);
    graphicsDestroyTexture(platform, platform->noGlow);
    platform->flatNormals = NULL;
    platform->noGlow = NULL;
}

/*
 * Copies data into a GPU buffer through a temporary transfer buffer and
 * waits for nothing, because later command buffers run after this one.
 */
static bool uploadToBuffer(Platform* platform, SDL_GPUBuffer* buffer, const void* data,
                           Uint32 size) {
    SDL_GPUTransferBufferCreateInfo info = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                            .size = size};
    SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(platform->device, &info);
    void* mapped =
        transfer == NULL ? NULL : SDL_MapGPUTransferBuffer(platform->device, transfer, false);
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(platform->device);
    bool ready = mapped != NULL && commands != NULL;
    if (ready) {
        memcpy(mapped, data, size);
        SDL_UnmapGPUTransferBuffer(platform->device, transfer);
        SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
        SDL_GPUTransferBufferLocation source = {.transfer_buffer = transfer};
        SDL_GPUBufferRegion destination = {.buffer = buffer, .size = size};
        SDL_UploadToGPUBuffer(pass, &source, &destination, false);
        SDL_EndGPUCopyPass(pass);
        ready = SDL_SubmitGPUCommandBuffer(commands);
    } else if (commands != NULL) {
        SDL_CancelGPUCommandBuffer(commands);
    }
    SDL_ReleaseGPUTransferBuffer(platform->device, transfer);
    if (!ready) {
        platformPrintError("uploading a buffer");
    }
    return ready;
}

/*
 * Copies the bytes of one image per layer, each of the layer size, into
 * the first level of a texture of the size in pixels, and fills the smaller
 * levels from it when the texture has them. The bytes are packed tightly,
 * pixels or compressed blocks as the texture's format has them.
 */
static bool uploadLayers(Platform* platform, SDL_GPUTexture* texture, Uint32 width, Uint32 height,
                         Uint32 layerCount, const uint8_t* const* layers, Uint32 layerSize,
                         bool fillMipmaps) {
    SDL_GPUTransferBufferCreateInfo info = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                            .size = layerSize * layerCount};
    SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(platform->device, &info);
    uint8_t* mapped =
        transfer == NULL ? NULL : SDL_MapGPUTransferBuffer(platform->device, transfer, false);
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(platform->device);
    bool ready = mapped != NULL && commands != NULL;
    if (ready) {
        for (Uint32 layer = 0; layer < layerCount; layer++) {
            memcpy(mapped + (size_t)layer * layerSize, layers[layer], layerSize);
        }
        SDL_UnmapGPUTransferBuffer(platform->device, transfer);
        SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
        for (Uint32 layer = 0; layer < layerCount; layer++) {
            SDL_GPUTextureTransferInfo source = {.transfer_buffer = transfer,
                                                 .offset = layer * layerSize};
            SDL_GPUTextureRegion destination = {
                .texture = texture, .layer = layer, .w = width, .h = height, .d = 1};
            SDL_UploadToGPUTexture(pass, &source, &destination, false);
        }
        SDL_EndGPUCopyPass(pass);
        if (fillMipmaps) {
            SDL_GenerateMipmapsForGPUTexture(commands, texture);
        }
        ready = SDL_SubmitGPUCommandBuffer(commands);
    } else if (commands != NULL) {
        SDL_CancelGPUCommandBuffer(commands);
    }
    SDL_ReleaseGPUTransferBuffer(platform->device, transfer);
    if (!ready) {
        platformPrintError("uploading a texture");
    }
    return ready;
}

/* Copies one image of plain pixels per layer into a texture, as uploadLayers does. */
static bool uploadToTexture(Platform* platform, SDL_GPUTexture* texture, Uint32 width,
                            Uint32 height, Uint32 layerCount, const uint8_t* const* layers,
                            bool fillMipmaps) {
    return uploadLayers(platform, texture, width, height, layerCount, layers,
                        width * height * BYTES_PER_PIXEL, fillMipmaps);
}

/* Returns the number of levels down to one pixel, for a texture with mipmaps. */
static Uint32 levelCount(Uint32 width, Uint32 height) {
    Uint32 levels = 1;
    for (Uint32 size = width > height ? width : height; size > 1; size /= 2) {
        levels++;
    }
    return levels;
}

static SDL_GPUTexture* createArrayTexture(Platform* platform, Uint32 width, Uint32 height,
                                          Uint32 layerCount, bool mipmaps) {
    SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D_ARRAY,
        .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        /* Filling the smaller levels draws into them, so such a texture is also a target. */
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | (mipmaps ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0),
        .width = width,
        .height = height,
        .layer_count_or_depth = layerCount,
        .num_levels = mipmaps ? levelCount(width, height) : 1,
    };
    return SDL_CreateGPUTexture(platform->device, &info);
}

GraphicsTexture* graphicsCreateTexture(Platform* platform, const GraphicsImage* image) {
    GraphicsTexture* texture = calloc(1, sizeof *texture);
    if (texture == NULL) {
        return NULL;
    }
    SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)image->width,
        .height = (Uint32)image->height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
    };
    texture->texture = SDL_CreateGPUTexture(platform->device, &info);
    texture->width = info.width;
    texture->height = info.height;
    const uint8_t* layers[1] = {image->pixels};
    if (texture->texture == NULL ||
        !uploadToTexture(platform, texture->texture, info.width, info.height, 1, layers, false)) {
        platformPrintError("creating a texture");
        graphicsDestroyTexture(platform, texture);
        return NULL;
    }
    return texture;
}

GraphicsTexture* graphicsCreateCoverageTexture(Platform* platform,
                                               const GraphicsCoverage* coverage) {
    GraphicsTexture* texture = calloc(1, sizeof *texture);
    if (texture == NULL) {
        return NULL;
    }
    /* SDL_gpu.h lists R8_UNORM among the formats that every back end samples. */
    SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)coverage->width,
        .height = (Uint32)coverage->height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
    };
    texture->texture = SDL_CreateGPUTexture(platform->device, &info);
    texture->width = info.width;
    texture->height = info.height;
    const uint8_t* layers[1] = {coverage->values};
    if (texture->texture == NULL ||
        !uploadLayers(platform, texture->texture, info.width, info.height, 1, layers,
                      info.width * info.height, false)) {
        platformPrintError("creating a coverage texture");
        graphicsDestroyTexture(platform, texture);
        return NULL;
    }
    return texture;
}

bool graphicsSupportsBc7(Platform* platform) {
    return SDL_GPUTextureSupportsFormat(platform->device, SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM,
                                        SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER);
}

GraphicsTexture* graphicsCreateBc7Texture(Platform* platform, uint32_t width, uint32_t height,
                                          const uint8_t* blocks) {
    if (width % 4 != 0 || height % 4 != 0 || !graphicsSupportsBc7(platform)) {
        return NULL;
    }
    GraphicsTexture* texture = calloc(1, sizeof *texture);
    if (texture == NULL) {
        return NULL;
    }
    SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = width,
        .height = height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
    };
    texture->texture = SDL_CreateGPUTexture(platform->device, &info);
    texture->width = width;
    texture->height = height;
    /* A BC7 block of sixteen bytes holds four by four pixels, so a pixel takes one byte. */
    const uint8_t* layers[1] = {blocks};
    if (texture->texture == NULL || !uploadLayers(platform, texture->texture, width, height, 1,
                                                  layers, width * height, false)) {
        platformPrintError("creating a BC7 texture");
        graphicsDestroyTexture(platform, texture);
        return NULL;
    }
    return texture;
}

bool graphicsUpdateTexture(Platform* platform, GraphicsTexture* texture,
                           const GraphicsImage* image) {
    if ((Uint32)image->width != texture->width || (Uint32)image->height != texture->height) {
        return false;
    }
    const uint8_t* layers[1] = {image->pixels};
    return uploadToTexture(platform, texture->texture, texture->width, texture->height, 1, layers,
                           false);
}

void graphicsDestroyTexture(Platform* platform, GraphicsTexture* texture) {
    if (texture != NULL) {
        SDL_ReleaseGPUTexture(platform->device, texture->texture);
        free(texture);
    }
}

/*
 * How the video shader turns a sampled texel into a code value and the
 * code values into brightness, colour differences and opacity from 0 to 1,
 * pushed as the fragment stage's uniform. Each range is the span of code
 * values from black to white, or from the lowest to the highest
 * difference, and the opacity counts only when alphaUsed is 1. The layout
 * is two float4 of the shader's VideoLevels.
 */
typedef struct VideoLevelsUniform {
    float codeScale;
    float lumaBlack;
    float lumaRange;
    float chromaMiddle;
    float chromaRange;
    float alphaBlack;
    float alphaRange;
    float alphaUsed;
} VideoLevelsUniform;

struct GraphicsVideo {
    SDL_GPUTexture* planes[VIDEO_PLANES];
    Uint32 widths[VIDEO_PLANES];
    Uint32 heights[VIDEO_PLANES];
    Uint32 bytesPerSample;
    bool hasAlpha;
    VideoLevelsUniform levels;
    /* The upload buffer holds one picture, its planes one after another without gaps. */
    SDL_GPUTransferBuffer* upload;
    Uint32 uploadSize;
};

/* Works out the levels of the shader for the format, as GraphicsVideoFormat describes them. */
static VideoLevelsUniform videoLevels(const GraphicsVideoFormat* format) {
    float step = (float)(1U << (format->bitDepth - 8));
    float maximum = (float)((1U << format->bitDepth) - 1);
    VideoLevelsUniform levels = {
        .codeScale = format->bitDepth > 8 ? (float)SIXTEEN_BIT_MAXIMUM : 255.0F,
        .lumaBlack = format->fullRange ? 0.0F : 16.0F * step,
        .lumaRange = format->fullRange ? maximum : 219.0F * step,
        .chromaMiddle = 128.0F * step,
        .chromaRange = format->fullRange ? maximum : 224.0F * step,
        .alphaBlack = format->alphaFullRange ? 0.0F : 16.0F * step,
        .alphaRange = format->alphaFullRange ? maximum : 219.0F * step,
        .alphaUsed = format->hasAlpha ? 1.0F : 0.0F,
    };
    return levels;
}

static bool createVideoPlanes(Platform* platform, GraphicsVideo* video,
                              const GraphicsVideoFormat* format) {
    SDL_GPUTextureFormat textureFormat = video->bytesPerSample == 2
                                             ? SDL_GPU_TEXTUREFORMAT_R16_UNORM
                                             : SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    if (!SDL_GPUTextureSupportsFormat(platform->device, textureFormat, SDL_GPU_TEXTURETYPE_2D,
                                      SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
        return false;
    }
    bool created = true;
    for (uint32_t plane = 0; plane < VIDEO_PLANES; plane++) {
        bool half = plane == 1 || plane == 2;
        bool single = plane == VIDEO_OPACITY_PLANE && !format->hasAlpha;
        video->widths[plane] = single ? 1 : (half ? format->width / 2 : format->width);
        video->heights[plane] = single ? 1 : (half ? format->height / 2 : format->height);
        SDL_GPUTextureCreateInfo info = {
            .type = SDL_GPU_TEXTURETYPE_2D,
            .format = textureFormat,
            .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
            .width = video->widths[plane],
            .height = video->heights[plane],
            .layer_count_or_depth = 1,
            .num_levels = 1,
        };
        video->planes[plane] = SDL_CreateGPUTexture(platform->device, &info);
        created &= video->planes[plane] != NULL;
        video->uploadSize += video->widths[plane] * video->heights[plane] * video->bytesPerSample;
    }
    return created;
}

GraphicsVideo* graphicsCreateVideo(Platform* platform, const GraphicsVideoFormat* format) {
    bool depthKnown = format->bitDepth == 8 || format->bitDepth == 10 || format->bitDepth == 12;
    if (format->width == 0 || format->height == 0 || format->width % 2 != 0 ||
        format->height % 2 != 0 || !depthKnown) {
        return NULL;
    }
    GraphicsVideo* video = calloc(1, sizeof *video);
    if (video == NULL) {
        return NULL;
    }
    video->bytesPerSample = format->bitDepth > 8 ? 2 : 1;
    video->hasAlpha = format->hasAlpha;
    video->levels = videoLevels(format);
    bool created = createVideoPlanes(platform, video, format);
    SDL_GPUTransferBufferCreateInfo uploadInfo = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                                  .size = video->uploadSize};
    video->upload = created ? SDL_CreateGPUTransferBuffer(platform->device, &uploadInfo) : NULL;
    if (video->upload == NULL) {
        platformPrintError("creating a video");
        graphicsDestroyVideo(platform, video);
        return NULL;
    }
    return video;
}

/*
 * Copies the planes into the mapped upload buffer, row by row without the
 * gaps of the strides, and writes where each begins. The single sample of
 * an opaque video's opacity is written full. It returns how many planes it
 * copied: a transparent video whose opacity is missing copies three.
 */
static uint32_t copyVideoPlanes(const GraphicsVideo* video, uint8_t* mapped,
                                const uint8_t* const planes[4], const ptrdiff_t strides[4],
                                Uint32 offsets[VIDEO_PLANES]) {
    Uint32 offset = 0;
    uint32_t copied = 0;
    for (uint32_t plane = 0; plane < VIDEO_PLANES; plane++) {
        offsets[plane] = offset;
        Uint32 rowBytes = video->widths[plane] * video->bytesPerSample;
        if (plane == VIDEO_OPACITY_PLANE && !video->hasAlpha) {
            memset(mapped + offset, 0xFF, rowBytes);
        } else if (planes[plane] == NULL) {
            break;
        } else {
            for (Uint32 row = 0; row < video->heights[plane]; row++) {
                memcpy(mapped + offset + (size_t)row * rowBytes,
                       planes[plane] + (ptrdiff_t)row * strides[plane], rowBytes);
            }
        }
        offset += rowBytes * video->heights[plane];
        copied++;
    }
    return copied;
}

bool graphicsUpdateVideo(Platform* platform, GraphicsVideo* video, const uint8_t* const planes[4],
                         const ptrdiff_t strides[4]) {
    /* Cycling lets the card keep reading the last picture while this one is written. */
    uint8_t* mapped = SDL_MapGPUTransferBuffer(platform->device, video->upload, true);
    SDL_GPUCommandBuffer* commands =
        mapped == NULL ? NULL : SDL_AcquireGPUCommandBuffer(platform->device);
    if (commands == NULL) {
        if (mapped != NULL) {
            SDL_UnmapGPUTransferBuffer(platform->device, video->upload);
        }
        platformPrintError("uploading a video picture");
        return false;
    }
    Uint32 offsets[VIDEO_PLANES];
    uint32_t copied = copyVideoPlanes(video, mapped, planes, strides, offsets);
    SDL_UnmapGPUTransferBuffer(platform->device, video->upload);
    SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
    for (uint32_t plane = 0; plane < copied; plane++) {
        SDL_GPUTextureTransferInfo source = {.transfer_buffer = video->upload,
                                             .offset = offsets[plane]};
        SDL_GPUTextureRegion destination = {.texture = video->planes[plane],
                                            .w = video->widths[plane],
                                            .h = video->heights[plane],
                                            .d = 1};
        SDL_UploadToGPUTexture(pass, &source, &destination, true);
    }
    SDL_EndGPUCopyPass(pass);
    return SDL_SubmitGPUCommandBuffer(commands);
}

void graphicsDestroyVideo(Platform* platform, GraphicsVideo* video) {
    if (video == NULL) {
        return;
    }
    for (uint32_t plane = 0; plane < VIDEO_PLANES; plane++) {
        SDL_ReleaseGPUTexture(platform->device, video->planes[plane]);
    }
    SDL_ReleaseGPUTransferBuffer(platform->device, video->upload);
    free(video);
}

/* Creates a buffer of the given usage and fills it. */
static SDL_GPUBuffer* createFilledBuffer(Platform* platform, SDL_GPUBufferUsageFlags usage,
                                         const void* data, Uint32 size) {
    SDL_GPUBufferCreateInfo info = {.usage = usage, .size = size};
    SDL_GPUBuffer* buffer = SDL_CreateGPUBuffer(platform->device, &info);
    if (buffer != NULL && !uploadToBuffer(platform, buffer, data, size)) {
        SDL_ReleaseGPUBuffer(platform->device, buffer);
        return NULL;
    }
    return buffer;
}

/* The terrain is cut into square chunks of this many cells along each edge, culled as wholes. */
enum {
    TERRAIN_CHUNK_EDGE = 32,
};

/*
 * Writes the triangles of every cell into the indices chunk by chunk and
 * notes where each chunk's range begins and how long it is.
 */
static void layChunks(GraphicsTerrain* terrain, const GraphicsTerrainInfo* info,
                      uint32_t* indices) {
    uint32_t columns = info->width + 1;
    uint32_t written = 0;
    for (Uint32 chunkRow = 0; chunkRow < terrain->chunkRows; chunkRow++) {
        for (Uint32 chunkColumn = 0; chunkColumn < terrain->chunkColumns; chunkColumn++) {
            Uint32 chunk = chunkRow * terrain->chunkColumns + chunkColumn;
            terrain->chunkFirstIndex[chunk] = written;
            uint32_t lastRow = (chunkRow + 1) * TERRAIN_CHUNK_EDGE;
            uint32_t lastColumn = (chunkColumn + 1) * TERRAIN_CHUNK_EDGE;
            lastRow = lastRow < info->height ? lastRow : info->height;
            lastColumn = lastColumn < info->width ? lastColumn : info->width;
            for (uint32_t row = chunkRow * TERRAIN_CHUNK_EDGE; row < lastRow; row++) {
                for (uint32_t column = chunkColumn * TERRAIN_CHUNK_EDGE; column < lastColumn;
                     column++) {
                    uint32_t southWest = row * columns + column;
                    uint32_t northWest = southWest + columns;
                    uint32_t quad[INDICES_PER_QUAD] = {southWest, southWest + 1, northWest + 1,
                                                       southWest, northWest + 1, northWest};
                    memcpy(indices + written, quad, sizeof quad);
                    written += INDICES_PER_QUAD;
                }
            }
            terrain->chunkIndexCount[chunk] = written - terrain->chunkFirstIndex[chunk];
        }
    }
}

/* Returns a part of a normal, from -1 to 1, as a signed byte from -127 to 127. */
static int8_t packNormalPart(float part) {
    float clamped = part < -1.0F ? -1.0F : (part > 1.0F ? 1.0F : part);
    float scaled = clamped * 127.0F;
    return (int8_t)(scaled < 0.0F ? scaled - 0.5F : scaled + 0.5F);
}

/* Returns the corner at a column and row with its height and its normal packed into bytes. */
static TerrainVertex terrainVertex(Uint32 column, Uint32 row, float height, const float* normal) {
    return (TerrainVertex){
        .position = {(float)column, (float)row, height},
        .normal = {packNormalPart(normal[0]), packNormalPart(normal[1]), packNormalPart(normal[2]),
                   0},
    };
}

/* Builds the mesh of cell corners with their heights, and two triangles per cell. */
static bool createTerrainMesh(Platform* platform, GraphicsTerrain* terrain,
                              const GraphicsTerrainInfo* info) {
    uint32_t columns = info->width + 1;
    uint32_t cornerCount = columns * (info->height + 1);
    terrain->cornerColumns = columns;
    terrain->cornerRows = info->height + 1;
    terrain->indexCount = info->width * info->height * INDICES_PER_QUAD;
    terrain->chunkColumns = (info->width + TERRAIN_CHUNK_EDGE - 1) / TERRAIN_CHUNK_EDGE;
    terrain->chunkRows = (info->height + TERRAIN_CHUNK_EDGE - 1) / TERRAIN_CHUNK_EDGE;
    size_t chunkCount = (size_t)terrain->chunkColumns * terrain->chunkRows;
    terrain->chunkFirstIndex = malloc(sizeof(Uint32) * chunkCount);
    terrain->chunkIndexCount = malloc(sizeof(Uint32) * chunkCount);
    TerrainVertex* corners = malloc(sizeof(TerrainVertex) * cornerCount);
    uint32_t* indices = malloc(sizeof(uint32_t) * terrain->indexCount);
    bool built = corners != NULL && indices != NULL && terrain->chunkFirstIndex != NULL &&
                 terrain->chunkIndexCount != NULL;
    for (uint32_t corner = 0; built && corner < cornerCount; corner++) {
        corners[corner] =
            terrainVertex(corner % columns, corner / columns, info->cornerHeights[corner],
                          info->cornerNormals + (size_t)corner * 3);
    }
    if (built) {
        layChunks(terrain, info, indices);
    }
    if (built) {
        terrain->vertices = createFilledBuffer(platform, SDL_GPU_BUFFERUSAGE_VERTEX, corners,
                                               (Uint32)(sizeof(TerrainVertex) * cornerCount));
        terrain->indices = createFilledBuffer(platform, SDL_GPU_BUFFERUSAGE_INDEX, indices,
                                              (Uint32)(sizeof(uint32_t) * terrain->indexCount));
        built = terrain->vertices != NULL && terrain->indices != NULL;
    }
    free(corners);
    free(indices);
    return built;
}

/* Uploads the material images as the layers of one texture, with mipmaps. */
static bool createMaterialTexture(Platform* platform, GraphicsTerrain* terrain,
                                  const GraphicsTerrainInfo* info) {
    Uint32 width = (Uint32)info->materialImages[0].width;
    Uint32 height = (Uint32)info->materialImages[0].height;
    const uint8_t* layers[GRAPHICS_MAX_MATERIALS];
    for (uint32_t material = 0; material < info->materialCount; material++) {
        layers[material] = info->materialImages[material].pixels;
    }
    terrain->materials = createArrayTexture(platform, width, height, info->materialCount, true);
    return terrain->materials != NULL && uploadToTexture(platform, terrain->materials, width,
                                                         height, info->materialCount, layers, true);
}

/* Tells whether any material of the terrain brings a normal map. */
static bool hasNormalMaps(const GraphicsTerrainInfo* info) {
    for (uint32_t material = 0; info->normalImages != NULL && material < info->materialCount;
         material++) {
        if (info->normalImages[material].pixels != NULL) {
            return true;
        }
    }
    return false;
}

/* Tells whether every normal map has the size of the material images. */
static bool normalMapsFit(const GraphicsTerrainInfo* info) {
    for (uint32_t material = 0; info->normalImages != NULL && material < info->materialCount;
         material++) {
        const GraphicsImage* image = &info->normalImages[material];
        if (image->pixels != NULL && (image->width != info->materialImages[0].width ||
                                      image->height != info->materialImages[0].height)) {
            return false;
        }
    }
    return true;
}

/*
 * Uploads the normal maps as the layers of one texture, with mipmaps. A
 * material without one gets a layer that faces straight up, which the
 * shader does not read, and a terrain whose materials have none gets a
 * texture of one texel per layer, so it costs nothing.
 */
static bool createNormalTexture(Platform* platform, GraphicsTerrain* terrain,
                                const GraphicsTerrainInfo* info) {
    static const uint8_t upward[BYTES_PER_PIXEL] = {128, 128, 255, 255};
    bool mapped = hasNormalMaps(info);
    Uint32 width = mapped ? (Uint32)info->materialImages[0].width : 1;
    Uint32 height = mapped ? (Uint32)info->materialImages[0].height : 1;
    uint8_t* flat = malloc((size_t)width * height * BYTES_PER_PIXEL);
    if (flat == NULL) {
        return false;
    }
    for (size_t pixel = 0; pixel < (size_t)width * height; pixel++) {
        memcpy(flat + pixel * BYTES_PER_PIXEL, upward, BYTES_PER_PIXEL);
    }
    const uint8_t* layers[GRAPHICS_MAX_MATERIALS];
    for (uint32_t material = 0; material < info->materialCount; material++) {
        const GraphicsImage* image = mapped ? &info->normalImages[material] : NULL;
        bool own = image != NULL && image->pixels != NULL;
        layers[material] = own ? image->pixels : flat;
        terrain->look.normalMapped[material] = own ? 1.0F : 0.0F;
    }
    terrain->normalMaps = createArrayTexture(platform, width, height, info->materialCount, mapped);
    bool uploaded =
        terrain->normalMaps != NULL && uploadToTexture(platform, terrain->normalMaps, width, height,
                                                       info->materialCount, layers, mapped);
    free(flat);
    return uploaded;
}

static bool createWeightTexture(Platform* platform, GraphicsTerrain* terrain,
                                const GraphicsTerrainInfo* info) {
    Uint32 width = info->width * info->weightsPerCell;
    Uint32 height = info->height * info->weightsPerCell;
    Uint32 layerCount =
        (info->materialCount + GRAPHICS_MATERIALS_PER_LAYER - 1) / GRAPHICS_MATERIALS_PER_LAYER;
    const uint8_t* layers[GRAPHICS_MAX_MATERIALS / GRAPHICS_MATERIALS_PER_LAYER];
    for (Uint32 layer = 0; layer < layerCount; layer++) {
        layers[layer] = info->weights + (size_t)layer * width * height * BYTES_PER_PIXEL;
    }
    terrain->weightWidth = width;
    terrain->weightHeight = height;
    terrain->weightLayers = layerCount;
    terrain->weightsPerCell = info->weightsPerCell;
    terrain->weights = createArrayTexture(platform, width, height, layerCount, false);
    return terrain->weights != NULL &&
           uploadToTexture(platform, terrain->weights, width, height, layerCount, layers, false);
}

bool graphicsUpdateTerrainLight(Platform* platform, GraphicsTerrain* terrain,
                                const uint8_t* cornerLight) {
    size_t count = (size_t)terrain->cornerColumns * terrain->cornerRows;
    uint8_t* pixels = malloc(count * BYTES_PER_PIXEL);
    if (pixels == NULL) {
        return false;
    }
    for (size_t corner = 0; corner < count; corner++) {
        uint8_t value = cornerLight != NULL ? cornerLight[corner] : 255;
        pixels[corner * BYTES_PER_PIXEL] = value;
        pixels[corner * BYTES_PER_PIXEL + 1] = value;
        pixels[corner * BYTES_PER_PIXEL + 2] = value;
        pixels[corner * BYTES_PER_PIXEL + 3] = 255;
    }
    const uint8_t* layers[1] = {pixels};
    bool uploaded = uploadToTexture(platform, terrain->light, terrain->cornerColumns,
                                    terrain->cornerRows, 1, layers, false);
    free(pixels);
    return uploaded;
}

/* Creates the texture of the corners' light and fills it. */
static bool createLightTexture(Platform* platform, GraphicsTerrain* terrain,
                               const GraphicsTerrainInfo* info) {
    terrain->light =
        createArrayTexture(platform, terrain->cornerColumns, terrain->cornerRows, 1, false);
    return terrain->light != NULL &&
           graphicsUpdateTerrainLight(platform, terrain, info->cornerLight);
}

GraphicsTerrain* graphicsCreateTerrain(Platform* platform, const GraphicsTerrainInfo* info) {
    if (info->materialCount == 0 || info->materialCount > GRAPHICS_MAX_MATERIALS ||
        !normalMapsFit(info)) {
        return NULL;
    }
    GraphicsTerrain* terrain = calloc(1, sizeof *terrain);
    if (terrain == NULL) {
        return NULL;
    }
    memcpy(terrain->look.materialScales, info->materialScales, sizeof info->materialScales);
    terrain->look.mapSize[0] = (float)info->width;
    terrain->look.mapSize[1] = (float)info->height;
    terrain->look.materialCount = (float)info->materialCount;
    terrain->look.noiseStrength = info->noiseStrength;
    if (!createTerrainMesh(platform, terrain, info) ||
        !createMaterialTexture(platform, terrain, info) ||
        !createNormalTexture(platform, terrain, info) ||
        !createWeightTexture(platform, terrain, info) ||
        !createLightTexture(platform, terrain, info)) {
        platformPrintError("creating the terrain");
        graphicsDestroyTerrain(platform, terrain);
        return NULL;
    }
    return terrain;
}

bool graphicsUpdateTerrainHeights(Platform* platform, GraphicsTerrain* terrain,
                                  const float* heights, const float* normals,
                                  GraphicsCellRegion cells) {
    Uint32 columns = cells.width + 1;
    Uint32 rows = cells.height + 1;
    if (cells.width == 0 || cells.height == 0 || cells.left + columns > terrain->cornerColumns ||
        cells.bottom + rows > terrain->cornerRows) {
        return false;
    }
    Uint32 rowBytes = columns * (Uint32)sizeof(TerrainVertex);
    SDL_GPUTransferBufferCreateInfo info = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                            .size = rowBytes * rows};
    SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(platform->device, &info);
    TerrainVertex* mapped =
        transfer == NULL ? NULL : SDL_MapGPUTransferBuffer(platform->device, transfer, false);
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(platform->device);
    bool ready = mapped != NULL && commands != NULL;
    if (ready) {
        /* The corners are written whole, with their places, as createTerrainMesh lays them out. */
        for (Uint32 row = 0; row < rows; row++) {
            for (Uint32 column = 0; column < columns; column++) {
                size_t corner = (size_t)row * columns + column;
                mapped[corner] = terrainVertex(cells.left + column, cells.bottom + row,
                                               heights[corner], normals + corner * 3);
            }
        }
        SDL_UnmapGPUTransferBuffer(platform->device, transfer);
        SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
        for (Uint32 row = 0; row < rows; row++) {
            Uint32 firstCorner = (cells.bottom + row) * terrain->cornerColumns + cells.left;
            SDL_GPUTransferBufferLocation source = {.transfer_buffer = transfer,
                                                    .offset = row * rowBytes};
            SDL_GPUBufferRegion destination = {.buffer = terrain->vertices,
                                               .offset =
                                                   firstCorner * (Uint32)sizeof(TerrainVertex),
                                               .size = rowBytes};
            SDL_UploadToGPUBuffer(pass, &source, &destination, false);
        }
        SDL_EndGPUCopyPass(pass);
        ready = SDL_SubmitGPUCommandBuffer(commands);
    } else if (commands != NULL) {
        SDL_CancelGPUCommandBuffer(commands);
    }
    SDL_ReleaseGPUTransferBuffer(platform->device, transfer);
    if (!ready) {
        platformPrintError("updating the terrain heights");
    }
    return ready;
}

/* Packs the rows of a region of every weight layer one after another, for the transfer buffer. */
static void packWeightRegion(const GraphicsTerrain* terrain, const uint8_t* weights,
                             SDL_GPUTextureRegion region, uint8_t* packed) {
    size_t layerBytes = (size_t)terrain->weightWidth * terrain->weightHeight * BYTES_PER_PIXEL;
    size_t rowBytes = (size_t)region.w * BYTES_PER_PIXEL;
    for (Uint32 layer = 0; layer < terrain->weightLayers; layer++) {
        for (Uint32 row = 0; row < region.h; row++) {
            size_t sample = (size_t)(region.y + row) * terrain->weightWidth + region.x;
            memcpy(packed, weights + layer * layerBytes + sample * BYTES_PER_PIXEL, rowBytes);
            packed += rowBytes;
        }
    }
}

bool graphicsUpdateTerrainWeights(Platform* platform, GraphicsTerrain* terrain,
                                  const uint8_t* weights, GraphicsCellRegion cells) {
    Uint32 perCell = terrain->weightsPerCell;
    SDL_GPUTextureRegion region = {.texture = terrain->weights,
                                   .x = cells.left * perCell,
                                   .y = cells.bottom * perCell,
                                   .w = cells.width * perCell,
                                   .h = cells.height * perCell,
                                   .d = 1};
    if (cells.width == 0 || cells.height == 0 || region.x + region.w > terrain->weightWidth ||
        region.y + region.h > terrain->weightHeight) {
        return false;
    }
    Uint32 layerSize = region.w * region.h * BYTES_PER_PIXEL;
    SDL_GPUTransferBufferCreateInfo info = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                            .size = layerSize * terrain->weightLayers};
    SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(platform->device, &info);
    uint8_t* mapped =
        transfer == NULL ? NULL : SDL_MapGPUTransferBuffer(platform->device, transfer, false);
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(platform->device);
    bool ready = mapped != NULL && commands != NULL;
    if (ready) {
        packWeightRegion(terrain, weights, region, mapped);
        SDL_UnmapGPUTransferBuffer(platform->device, transfer);
        SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
        for (Uint32 layer = 0; layer < terrain->weightLayers; layer++) {
            SDL_GPUTextureTransferInfo source = {.transfer_buffer = transfer,
                                                 .offset = layer * layerSize};
            region.layer = layer;
            SDL_UploadToGPUTexture(pass, &source, &region, false);
        }
        SDL_EndGPUCopyPass(pass);
        ready = SDL_SubmitGPUCommandBuffer(commands);
    } else if (commands != NULL) {
        SDL_CancelGPUCommandBuffer(commands);
    }
    SDL_ReleaseGPUTransferBuffer(platform->device, transfer);
    if (!ready) {
        platformPrintError("updating the terrain weights");
    }
    return ready;
}

void graphicsDestroyTerrain(Platform* platform, GraphicsTerrain* terrain) {
    if (terrain != NULL) {
        SDL_ReleaseGPUBuffer(platform->device, terrain->vertices);
        SDL_ReleaseGPUBuffer(platform->device, terrain->indices);
        SDL_ReleaseGPUTexture(platform->device, terrain->materials);
        SDL_ReleaseGPUTexture(platform->device, terrain->normalMaps);
        SDL_ReleaseGPUTexture(platform->device, terrain->weights);
        SDL_ReleaseGPUTexture(platform->device, terrain->light);
        free(terrain->chunkFirstIndex);
        free(terrain->chunkIndexCount);
        free(terrain);
    }
}

/* Makes the quad buffers hold at least the given number of quads. */
static bool reserveQuads(Platform* platform, uint32_t quadCount) {
    if (quadCount <= platform->quadCapacity) {
        return true;
    }
    uint32_t capacity = platform->quadCapacity > 0 ? platform->quadCapacity : FIRST_QUAD_CAPACITY;
    while (capacity < quadCount) {
        capacity *= 2;
    }
    releaseQuadBuffers(platform);
    uint32_t* indices = malloc(sizeof(uint32_t) * INDICES_PER_QUAD * capacity);
    if (indices == NULL) {
        return false;
    }
    for (uint32_t quad = 0; quad < capacity; quad++) {
        uint32_t first = quad * VERTICES_PER_QUAD;
        uint32_t corners[INDICES_PER_QUAD] = {first, first + 1, first + 2,
                                              first, first + 2, first + 3};
        memcpy(indices + (size_t)quad * INDICES_PER_QUAD, corners, sizeof corners);
    }
    Uint32 vertexBytes = (Uint32)(sizeof(GraphicsVertex) * VERTICES_PER_QUAD * capacity);
    SDL_GPUBufferCreateInfo vertexInfo = {.usage = SDL_GPU_BUFFERUSAGE_VERTEX, .size = vertexBytes};
    SDL_GPUTransferBufferCreateInfo uploadInfo = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                                  .size = vertexBytes};
    platform->quadVertices = SDL_CreateGPUBuffer(platform->device, &vertexInfo);
    platform->quadUpload = SDL_CreateGPUTransferBuffer(platform->device, &uploadInfo);
    platform->quadIndices =
        createFilledBuffer(platform, SDL_GPU_BUFFERUSAGE_INDEX, indices,
                           (Uint32)(sizeof(uint32_t) * INDICES_PER_QUAD * capacity));
    free(indices);
    if (platform->quadVertices == NULL || platform->quadUpload == NULL ||
        platform->quadIndices == NULL) {
        platformPrintError("creating the quad buffers");
        releaseQuadBuffers(platform);
        return false;
    }
    platform->quadCapacity = capacity;
    return true;
}

/* Copies the frame's quads into the vertex buffer. It returns false when there are none to draw. */
static bool uploadQuads(Platform* platform, SDL_GPUCommandBuffer* commands,
                        const GraphicsFrame* frame) {
    if (frame->quadCount == 0 || !reserveQuads(platform, frame->quadCount)) {
        return false;
    }
    Uint32 size = (Uint32)(sizeof(GraphicsVertex) * VERTICES_PER_QUAD * frame->quadCount);
    /* Cycling lets the graphics card finish reading last frame's quads while these are written. */
    void* mapped = SDL_MapGPUTransferBuffer(platform->device, platform->quadUpload, true);
    if (mapped == NULL) {
        return false;
    }
    memcpy(mapped, frame->vertices, size);
    SDL_UnmapGPUTransferBuffer(platform->device, platform->quadUpload);
    SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTransferBufferLocation source = {.transfer_buffer = platform->quadUpload};
    SDL_GPUBufferRegion destination = {.buffer = platform->quadVertices, .size = size};
    SDL_UploadToGPUBuffer(pass, &source, &destination, true);
    SDL_EndGPUCopyPass(pass);
    return true;
}

/*
 * Draws the chunks of the terrain that meet the region of cells, or all of
 * it when the region is empty. Neighbouring chunks of a row follow each
 * other in the index buffer, so each row of them is one draw.
 */
static void drawVisibleChunks(SDL_GPURenderPass* pass, const GraphicsTerrain* terrain,
                              GraphicsCellRegion view) {
    if (view.width == 0 || view.height == 0) {
        SDL_DrawGPUIndexedPrimitives(pass, terrain->indexCount, 1, 0, 0, 0);
        return;
    }
    Uint32 firstColumn = view.left / TERRAIN_CHUNK_EDGE;
    Uint32 lastColumn = (view.left + view.width - 1) / TERRAIN_CHUNK_EDGE;
    Uint32 firstRow = view.bottom / TERRAIN_CHUNK_EDGE;
    Uint32 lastRow = (view.bottom + view.height - 1) / TERRAIN_CHUNK_EDGE;
    lastColumn = lastColumn < terrain->chunkColumns ? lastColumn : terrain->chunkColumns - 1;
    lastRow = lastRow < terrain->chunkRows ? lastRow : terrain->chunkRows - 1;
    for (Uint32 row = firstRow; row <= lastRow && firstColumn <= lastColumn; row++) {
        Uint32 first = row * terrain->chunkColumns + firstColumn;
        Uint32 last = row * terrain->chunkColumns + lastColumn;
        Uint32 count = terrain->chunkFirstIndex[last] + terrain->chunkIndexCount[last] -
                       terrain->chunkFirstIndex[first];
        SDL_DrawGPUIndexedPrimitives(pass, count, 1, terrain->chunkFirstIndex[first], 0, 0);
    }
}

/*
 * Draws the terrain into the map area. The viewport is given in pixels of
 * the target, which may be denser than window coordinates, and it is set
 * back to the whole target for the quads that follow.
 */
static void drawTerrain(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass,
                        const Platform* platform, const GraphicsFrame* frame,
                        const float targetSize[2]) {
    const GraphicsTerrain* terrain = frame->terrain;
    float scaleX = targetSize[0] / frame->viewWidth;
    float scaleY = targetSize[1] / frame->viewHeight;
    SDL_GPUViewport mapArea = {0.0F, 0.0F, frame->mapWidth * scaleX, frame->mapHeight * scaleY,
                               0.0F, 1.0F};
    SDL_SetGPUViewport(pass, &mapArea);
    SDL_BindGPUGraphicsPipeline(pass, platform->terrainPipeline);
    SDL_GPUBufferBinding vertices = {.buffer = terrain->vertices};
    SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
    SDL_GPUBufferBinding indices = {.buffer = terrain->indices};
    SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_GPUTextureSamplerBinding samplers[4] = {
        {terrain->materials, platform->materialSampler},
        {terrain->weights, platform->weightSampler},
        {terrain->light, platform->weightSampler},
        {terrain->normalMaps, platform->materialSampler},
    };
    SDL_BindGPUFragmentSamplers(pass, 0, samplers, 4);
    SDL_PushGPUVertexUniformData(commands, 0, frame->worldToClip, sizeof frame->worldToClip);
    TerrainLook look = terrain->look;
    look.ambient[0] = frame->lighting.ambient[0];
    look.ambient[1] = frame->lighting.ambient[1];
    look.ambient[2] = frame->lighting.ambient[2];
    look.ambient[3] = 1.0F;
    SDL_PushGPUFragmentUniformData(commands, 0, &look, sizeof look);
    drawVisibleChunks(pass, terrain, frame->terrainView);
    SDL_GPUViewport whole = {0.0F, 0.0F, targetSize[0], targetSize[1], 0.0F, 1.0F};
    SDL_SetGPUViewport(pass, &whole);
}

/*
 * The lighting as the sprite shader's fragment stage reads it, in rows of
 * four numbers: the ambient light, then whether the run is lit, how many
 * pixels of the target make a window unit, and the number of lights, then
 * every light's place, height and radius, and its colour.
 */
typedef struct LightingUniform {
    float ambient[4];
    float settings[4];
    float places[GRAPHICS_MAX_LIGHTS][4];
    float colors[GRAPHICS_MAX_LIGHTS][4];
} LightingUniform;

static LightingUniform lightingUniform(const GraphicsLighting* lighting, float pixelsPerUnit) {
    LightingUniform uniform = {
        .ambient = {lighting->ambient[0], lighting->ambient[1], lighting->ambient[2], 1.0F},
        .settings = {1.0F, pixelsPerUnit, 0.0F, 0.0F},
    };
    uint32_t count =
        lighting->lightCount < GRAPHICS_MAX_LIGHTS ? lighting->lightCount : GRAPHICS_MAX_LIGHTS;
    uniform.settings[2] = (float)count;
    for (uint32_t number = 0; number < count; number++) {
        const GraphicsLight* light = &lighting->lights[number];
        uniform.places[number][0] = light->x;
        uniform.places[number][1] = light->y;
        uniform.places[number][2] = light->height;
        uniform.places[number][3] = light->radius;
        uniform.colors[number][0] = light->color[0];
        uniform.colors[number][1] = light->color[1];
        uniform.colors[number][2] = light->color[2];
    }
    return uniform;
}

/* Binds the four layers of a run of sprites, standing in the defaults for the missing ones. */
static void bindSpriteLayers(SDL_GPURenderPass* pass, const Platform* platform,
                             const GraphicsDraw* draw) {
    const GraphicsTexture* normals = draw->normals != NULL ? draw->normals : platform->flatNormals;
    const GraphicsTexture* emissions = draw->emissions != NULL ? draw->emissions : platform->noGlow;
    SDL_GPUTextureSamplerBinding samplers[4] = {
        {draw->colors->texture, platform->spriteSampler},
        {draw->masks->texture, platform->spriteSampler},
        {normals->texture, platform->spriteSampler},
        {emissions->texture, platform->spriteSampler},
    };
    SDL_BindGPUFragmentSamplers(pass, 0, samplers, 4);
}

/* Binds the shadow mask as the colours of the overlay run; its red channel, zero, owns nothing. */
static void bindShadowMask(SDL_GPURenderPass* pass, const Platform* platform) {
    SDL_GPUTextureSamplerBinding samplers[4] = {
        {platform->shadowMask, platform->spriteSampler},
        {platform->shadowMask, platform->spriteSampler},
        {platform->flatNormals->texture, platform->spriteSampler},
        {platform->noGlow->texture, platform->spriteSampler},
    };
    SDL_BindGPUFragmentSamplers(pass, 0, samplers, 4);
}

/*
 * Tells whether a run is drawn in this pass: the shadow runs in the pass
 * into the shadow mask, every other run in the pass over the picture, and
 * only when it has what it samples.
 */
static bool drawsRun(const Platform* platform, const GraphicsDraw* draw, bool shadowPass) {
    if (draw->quadCount == 0 || (draw->kind == GRAPHICS_RUN_SHADOW) != shadowPass) {
        return false;
    }
    if (draw->kind == GRAPHICS_RUN_SHADOW_OVERLAY) {
        return platform->shadowMaskReady;
    }
    return draw->video != NULL || draw->coverage != NULL ||
           (draw->colors != NULL && draw->masks != NULL);
}

/* Returns the pipeline of a run: the video's, the text's, the shadow mask's or the sprites'. */
static SDL_GPUGraphicsPipeline* pipelineOf(const Platform* platform, const GraphicsDraw* draw) {
    if (draw->video != NULL) {
        return platform->videoPipeline;
    }
    if (draw->coverage != NULL) {
        return platform->textPipeline;
    }
    return draw->kind == GRAPHICS_RUN_SHADOW ? platform->shadowPipeline : platform->spritePipeline;
}

/*
 * Binds what the run's pipeline samples: the video's planes, the glyphs,
 * the shadow mask or the sprite layers.
 */
static void bindRunTextures(SDL_GPURenderPass* pass, const Platform* platform,
                            const GraphicsDraw* draw) {
    if (draw->video != NULL) {
        SDL_GPUTextureSamplerBinding samplers[VIDEO_PLANES];
        for (uint32_t plane = 0; plane < VIDEO_PLANES; plane++) {
            samplers[plane] =
                (SDL_GPUTextureSamplerBinding){draw->video->planes[plane], platform->spriteSampler};
        }
        SDL_BindGPUFragmentSamplers(pass, 0, samplers, VIDEO_PLANES);
    } else if (draw->coverage != NULL) {
        SDL_GPUTextureSamplerBinding glyphs = {draw->coverage->texture, platform->spriteSampler};
        SDL_BindGPUFragmentSamplers(pass, 0, &glyphs, 1);
    } else if (draw->kind == GRAPHICS_RUN_SHADOW_OVERLAY) {
        bindShadowMask(pass, platform);
    } else {
        bindSpriteLayers(pass, platform, draw);
    }
}

static void drawQuads(SDL_GPUCommandBuffer* commands, SDL_GPURenderPass* pass,
                      const Platform* platform, const GraphicsFrame* frame,
                      const float targetSize[2], bool shadowPass) {
    LightingUniform lit = lightingUniform(&frame->lighting, targetSize[0] / frame->viewWidth);
    LightingUniform unlit = lit;
    unlit.settings[0] = 0.0F;
    int pushedLit = -1;
    /* Window coordinates run right and down from the top left, clip space right and up. */
    float windowToClip[16] = {0};
    windowToClip[0] = 2.0F / frame->viewWidth;
    windowToClip[5] = -2.0F / frame->viewHeight;
    windowToClip[10] = 1.0F;
    windowToClip[12] = -1.0F;
    windowToClip[13] = 1.0F;
    windowToClip[15] = 1.0F;
    SDL_GPUBufferBinding vertices = {.buffer = platform->quadVertices};
    SDL_GPUBufferBinding indices = {.buffer = platform->quadIndices};
    SDL_GPUGraphicsPipeline* bound = NULL;
    for (uint32_t number = 0; number < frame->drawCount; number++) {
        const GraphicsDraw* draw = &frame->draws[number];
        if (!drawsRun(platform, draw, shadowPass)) {
            continue;
        }
        /* The runs share the vertices, so only the pipeline changes between runs. */
        SDL_GPUGraphicsPipeline* pipeline = pipelineOf(platform, draw);
        if (pipeline != bound) {
            SDL_BindGPUGraphicsPipeline(pass, pipeline);
            SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
            SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            SDL_PushGPUVertexUniformData(commands, 0, windowToClip, sizeof windowToClip);
            bound = pipeline;
            pushedLit = -1;
        }
        /* The sprite shader hears of the lighting only when a run changes it. */
        bool isLit = draw->lit && draw->kind == GRAPHICS_RUN_PICTURE;
        bool usesSpriteShader =
            pipeline == platform->spritePipeline || pipeline == platform->shadowPipeline;
        if (usesSpriteShader && pushedLit != (int)isLit) {
            const LightingUniform* lighting = isLit ? &lit : &unlit;
            SDL_PushGPUFragmentUniformData(commands, 0, lighting, sizeof *lighting);
            pushedLit = (int)isLit;
        }
        bindRunTextures(pass, platform, draw);
        if (draw->video != NULL) {
            /* The video shader scales the samples of 8-, 10- and 12-bit pictures to full range. */
            SDL_PushGPUFragmentUniformData(commands, 0, &draw->video->levels,
                                           sizeof draw->video->levels);
        }
        SDL_DrawGPUIndexedPrimitives(pass, draw->quadCount * INDICES_PER_QUAD, 1,
                                     draw->firstQuad * INDICES_PER_QUAD, 0, 0);
    }
}

/*
 * Returns the texture to draw into, the window's next image or the
 * offscreen image, and writes its size in pixels.
 */
static SDL_GPUTexture* acquireTarget(Platform* platform, SDL_GPUCommandBuffer* commands,
                                     float size[2]) {
    if (platform->window == NULL) {
        size[0] = (float)platform->offscreenWidth;
        size[1] = (float)platform->offscreenHeight;
        return platform->offscreenTarget;
    }
    SDL_GPUTexture* target = NULL;
    Uint32 width = 0;
    Uint32 height = 0;
    bool acquired =
        SDL_WaitAndAcquireGPUSwapchainTexture(commands, platform->window, &target, &width, &height);
    size[0] = (float)width;
    size[1] = (float)height;
    if (!acquired) {
        platformPrintError("SDL_WaitAndAcquireGPUSwapchainTexture");
    }
    /* There is no target while the window is minimised. */
    return target;
}

/* Tells whether the frame has shadows to gather in the shadow mask. */
static bool hasShadowRuns(const GraphicsFrame* frame) {
    for (uint32_t number = 0; number < frame->drawCount; number++) {
        if (frame->draws[number].kind == GRAPHICS_RUN_SHADOW &&
            frame->draws[number].quadCount > 0) {
            return true;
        }
    }
    return false;
}

/* Makes the shadow mask as large as the target, creating it anew when the target's size changed. */
static bool prepareShadowMask(Platform* platform, const float targetSize[2]) {
    Uint32 width = (Uint32)targetSize[0];
    Uint32 height = (Uint32)targetSize[1];
    if (platform->shadowMask != NULL && platform->shadowMaskWidth == width &&
        platform->shadowMaskHeight == height) {
        return true;
    }
    SDL_ReleaseGPUTexture(platform->device, platform->shadowMask);
    SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SHADOW_MASK_FORMAT,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
        .width = width,
        .height = height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
    };
    platform->shadowMask = SDL_CreateGPUTexture(platform->device, &info);
    platform->shadowMaskWidth = width;
    platform->shadowMaskHeight = height;
    if (platform->shadowMask == NULL) {
        platformPrintError("SDL_CreateGPUTexture of the shadow mask");
    }
    return platform->shadowMask != NULL;
}

/*
 * Draws the frame's shadow runs into the shadow mask, cleared to no shadow,
 * in a pass of its own before the picture's pass. It returns false when
 * there is no mask; the overlay is then left out and the frame has no
 * shadows.
 */
static bool drawShadowMask(SDL_GPUCommandBuffer* commands, Platform* platform,
                           const GraphicsFrame* frame, const float targetSize[2]) {
    if (!prepareShadowMask(platform, targetSize)) {
        return false;
    }
    SDL_GPUColorTargetInfo maskInfo = {
        .texture = platform->shadowMask,
        .clear_color = {0.0F, 0.0F, 0.0F, 0.0F},
        .load_op = SDL_GPU_LOADOP_CLEAR,
        .store_op = SDL_GPU_STOREOP_STORE,
    };
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &maskInfo, 1, NULL);
    drawQuads(commands, pass, platform, frame, targetSize, true);
    SDL_EndGPURenderPass(pass);
    return true;
}

void graphicsDrawFrame(Platform* platform, const GraphicsFrame* frame) {
    awaitOffscreenFrame(platform);
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(platform->device);
    if (commands == NULL) {
        platformPrintError("SDL_AcquireGPUCommandBuffer");
        return;
    }
    bool hasQuads = frame->drawCount > 0 && uploadQuads(platform, commands, frame);
    float targetSize[2] = {0.0F, 0.0F};
    SDL_GPUTexture* target = acquireTarget(platform, commands, targetSize);
    /* A mask of an earlier frame must never be laid over this one. */
    platform->shadowMaskReady = target != NULL && hasQuads && hasShadowRuns(frame) &&
                                drawShadowMask(commands, platform, frame, targetSize);
    if (target != NULL) {
        SDL_GPUColorTargetInfo targetInfo = {
            .texture = target,
            .clear_color = {(float)frame->clearColor[0] / 255.0F,
                            (float)frame->clearColor[1] / 255.0F,
                            (float)frame->clearColor[2] / 255.0F, 1.0F},
            .load_op = SDL_GPU_LOADOP_CLEAR,
            .store_op = SDL_GPU_STOREOP_STORE,
        };
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &targetInfo, 1, NULL);
        if (frame->terrain != NULL) {
            drawTerrain(commands, pass, platform, frame, targetSize);
        }
        if (hasQuads) {
            drawQuads(commands, pass, platform, frame, targetSize, false);
        }
        SDL_EndGPURenderPass(pass);
    }
    if (platform->window == NULL) {
        platform->offscreenFrameFence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
    } else {
        SDL_SubmitGPUCommandBuffer(commands);
    }
}

bool graphicsReadFrame(Platform* platform, GraphicsImage* image) {
    *image = (GraphicsImage){0};
    if (platform->window != NULL) {
        return false;
    }
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(platform->device);
    if (commands == NULL) {
        platformPrintError("SDL_AcquireGPUCommandBuffer");
        return false;
    }
    SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureRegion source = {.texture = platform->offscreenTarget,
                                   .w = platform->offscreenWidth,
                                   .h = platform->offscreenHeight,
                                   .d = 1};
    SDL_GPUTextureTransferInfo destination = {.transfer_buffer = platform->offscreenDownload};
    SDL_DownloadFromGPUTexture(pass, &source, &destination);
    SDL_EndGPUCopyPass(pass);
    /* The copy must be complete before the buffer is read, so the fence is awaited. */
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
    if (fence == NULL || !SDL_WaitForGPUFences(platform->device, true, &fence, 1)) {
        platformPrintError("reading the frame back");
        SDL_ReleaseGPUFence(platform->device, fence);
        return false;
    }
    SDL_ReleaseGPUFence(platform->device, fence);
    size_t size = (size_t)platform->offscreenWidth * platform->offscreenHeight * BYTES_PER_PIXEL;
    const void* mapped =
        SDL_MapGPUTransferBuffer(platform->device, platform->offscreenDownload, false);
    image->pixels = mapped == NULL ? NULL : malloc(size);
    if (image->pixels != NULL) {
        memcpy(image->pixels, mapped, size);
        image->width = (int)platform->offscreenWidth;
        image->height = (int)platform->offscreenHeight;
    }
    if (mapped != NULL) {
        SDL_UnmapGPUTransferBuffer(platform->device, platform->offscreenDownload);
    }
    return image->pixels != NULL;
}

bool graphicsLoadImage(const char* path, GraphicsImage* image) {
    *image = (GraphicsImage){0};
    SDL_Surface* loaded = SDL_LoadSurface(path);
    /* RGBA32 names the byte order red, green, blue, alpha on every machine. */
    SDL_Surface* converted =
        loaded == NULL ? NULL : SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(loaded);
    if (converted == NULL) {
        fprintf(stderr, "phantom: the image %s cannot be read: %s\n", path, SDL_GetError());
        return false;
    }
    size_t rowSize = (size_t)converted->w * BYTES_PER_PIXEL;
    image->pixels = malloc(rowSize * (size_t)converted->h);
    if (image->pixels != NULL) {
        for (int row = 0; row < converted->h; row++) {
            memcpy(image->pixels + rowSize * (size_t)row,
                   (const uint8_t*)converted->pixels + (size_t)converted->pitch * (size_t)row,
                   rowSize);
        }
        image->width = converted->w;
        image->height = converted->h;
    }
    SDL_DestroySurface(converted);
    return image->pixels != NULL;
}

bool graphicsSaveImage(const char* path, const GraphicsImage* image) {
    SDL_Surface* surface =
        SDL_CreateSurfaceFrom(image->width, image->height, SDL_PIXELFORMAT_RGBA32, image->pixels,
                              image->width * BYTES_PER_PIXEL);
    bool saved = surface != NULL && SDL_SavePNG(surface, path);
    if (!saved) {
        fprintf(stderr, "phantom: the image %s cannot be written: %s\n", path, SDL_GetError());
    }
    SDL_DestroySurface(surface);
    return saved;
}

void graphicsFreeImage(GraphicsImage* image) {
    free(image->pixels);
    *image = (GraphicsImage){0};
}
