/*
 * The text shader draws glyphs from the glyph atlas of the fonts, which
 * holds one byte per pixel: how much of the pixel the glyph covers. The
 * vertices are the quads of the sprite batch, so text is drawn in its
 * place among the other quads of a frame.
 *
 * The coverage counts as the alpha of a white glyph, and the tint gives
 * the colour and carries the alpha of the whole text. The result is
 * premultiplied like the sprites, so it is the same colour that the sprite
 * shader gave when the atlas held white glyphs with premultiplied alpha in
 * four channels (docs/decisions/tenthMilestoneDrawing.md).
 */

cbuffer WindowTransform : register(b0, space1)
{
    float4x4 windowToClip;
};

Texture2D<float4> coverageTexture : register(t0, space2);
SamplerState coverageSampler : register(s0, space2);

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
    float4 position : SV_Position;
};

VertexOutput vertexMain(VertexInput input)
{
    VertexOutput output;
    output.textureCoordinate = input.textureCoordinate;
    output.tint = input.tint;
    output.position = mul(windowToClip, float4(input.position, 0.0, 1.0));
    return output;
}

float4 fragmentMain(VertexOutput input) : SV_Target0
{
    /* A single-channel texture reads as its red channel. */
    float coverage = coverageTexture.Sample(coverageSampler, input.textureCoordinate).r;
    return float4(input.tint.rgb, 1.0) * (coverage * input.tint.a);
}
