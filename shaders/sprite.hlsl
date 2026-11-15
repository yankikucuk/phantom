/*
 * The sprite shader draws batches of textured quads: sprites, placeholder
 * shapes, health bars, selection boxes, markers and shot lines. Every
 * vertex is already placed in window coordinates by the camera on the
 * processor, so the vertex stage only maps window coordinates to clip
 * space.
 *
 * The atlas has two textures of the same layout. The colour texture holds
 * premultiplied colours, and the red channel of the mask texture marks the
 * parts that take the owner's colour, as the team colour mask of a
 * rendered sprite will. Each vertex brings a tint, which also carries the
 * alpha of the quad, and the colour of the owner.
 *
 * Runs of the world are lit, as sprites.md's lighting describes. A sprite
 * sheet brings two more layers: the normals of its surfaces, x right, y up
 * and z toward the viewer, mapped to 0..1, and the light that its glowing
 * parts give off, premultiplied, which the colour already holds. The glow
 * is taken out of the colour, the rest is multiplied by the ambient light
 * and by the point lights that the surface faces, and the glow is added
 * back, so glowing parts shine in the dark. An ambient of one without
 * lights gives the colour unchanged. The point lights live in window
 * units, which the fragment's pixel position is divided into.
 */

cbuffer WindowTransform : register(b0, space1)
{
    float4x4 windowToClip;
};

#define MAX_LIGHTS 8

cbuffer Lighting : register(b0, space3)
{
    float4 ambient;
    /* Whether the run is lit, the target's pixels per window unit and the number of lights. */
    float4 settings;
    /* Each light's place in window units, its height above the picture and its radius. */
    float4 lightPlaces[MAX_LIGHTS];
    float4 lightColors[MAX_LIGHTS];
};

Texture2D<float4> colorTexture : register(t0, space2);
Texture2D<float4> maskTexture : register(t1, space2);
Texture2D<float4> normalTexture : register(t2, space2);
Texture2D<float4> glowTexture : register(t3, space2);
SamplerState colorSampler : register(s0, space2);
SamplerState maskSampler : register(s1, space2);
SamplerState normalSampler : register(s2, space2);
SamplerState glowSampler : register(s3, space2);

struct VertexInput
{
    float2 position : TEXCOORD0;
    float2 textureCoordinate : TEXCOORD1;
    float4 tint : TEXCOORD2;
    float4 ownerColor : TEXCOORD3;
};

struct VertexOutput
{
    float2 textureCoordinate : TEXCOORD0;
    float4 tint : TEXCOORD1;
    float4 ownerColor : TEXCOORD2;
    float4 position : SV_Position;
};

VertexOutput vertexMain(VertexInput input)
{
    VertexOutput output;
    output.textureCoordinate = input.textureCoordinate;
    output.tint = input.tint;
    output.ownerColor = input.ownerColor;
    output.position = mul(windowToClip, float4(input.position, 0.0, 1.0));
    return output;
}

/* Returns the light that falls on a surface of the normal at the window place. */
float3 lightAt(float2 place, float3 normal)
{
    float3 light = ambient.rgb;
    int count = (int)settings.z;
    for (int number = 0; number < MAX_LIGHTS; number++)
    {
        if (number >= count)
        {
            break;
        }
        float4 source = lightPlaces[number];
        /* Window y runs down and the normals' y up. */
        float3 toLight = float3(source.x - place.x, place.y - source.y, source.z);
        float distance = length(toLight);
        float reach = saturate(1.0 - distance / max(source.w, 0.001));
        float facing = saturate(dot(normal, toLight / max(distance, 0.001)));
        light += lightColors[number].rgb * facing * reach * reach;
    }
    return light;
}

float4 fragmentMain(VertexOutput input) : SV_Target0
{
    float4 color = colorTexture.Sample(colorSampler, input.textureCoordinate);
    float mask = maskTexture.Sample(maskSampler, input.textureCoordinate).r;
    /* The masked part is multiplied by the owner's colour, so its shading survives. */
    float3 owned = color.rgb * lerp(float3(1.0, 1.0, 1.0), input.ownerColor.rgb, mask);
    if (settings.x > 0.5)
    {
        float3 glow = glowTexture.Sample(glowSampler, input.textureCoordinate).rgb;
        float3 normal = normalTexture.Sample(normalSampler, input.textureCoordinate).rgb * 2.0 - 1.0;
        normal = normalize(normal + float3(0.0, 0.0, 0.0001));
        float2 place = input.position.xy / settings.y;
        owned = max(owned - glow, 0.0) * lightAt(place, normal) + glow;
    }
    /* The colours are premultiplied, so the tint's alpha scales all four channels. */
    return float4(owned * input.tint.rgb, color.a) * input.tint.a;
}
