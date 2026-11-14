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
 */

cbuffer WindowTransform : register(b0, space1)
{
    float4x4 windowToClip;
};

Texture2D<float4> colorTexture : register(t0, space2);
Texture2D<float4> maskTexture : register(t1, space2);
SamplerState colorSampler : register(s0, space2);
SamplerState maskSampler : register(s1, space2);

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

float4 fragmentMain(VertexOutput input) : SV_Target0
{
    float4 color = colorTexture.Sample(colorSampler, input.textureCoordinate);
    float mask = maskTexture.Sample(maskSampler, input.textureCoordinate).r;
    /* The masked part is multiplied by the owner's colour, so its shading survives. */
    float3 owned = color.rgb * lerp(float3(1.0, 1.0, 1.0), input.ownerColor.rgb, mask);
    /* The colours are premultiplied, so the tint's alpha scales all four channels. */
    return float4(owned * input.tint.rgb, color.a) * input.tint.a;
}
