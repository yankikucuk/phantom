/*
 * The video shader draws the pictures of cinematic videos, which dav1d
 * decodes into planes: brightness (Y) at full size, two colour differences
 * (U and V) at half the width and height and, in a transparent video, an
 * opacity at full size. Each plane is a single-channel texture of 8 bits,
 * or of 16 bits for pictures of 10 and 12 bits, whose samples sit in the
 * low bits. The fragment stage turns every sample back into its code value
 * and the three colour samples into a colour with the BT.709 matrix of
 * high-definition video, in the limited range that video encoders write
 * (brightness from 16 to 235 and colour differences from 16 to 240 of 255,
 * four times that at 10 bits) or in the full range. The levels uniform
 * carries those numbers for the video's format (graphics.c, videoLevels).
 *
 * The vertices are the quads of the sprite batch, so a video is drawn in
 * its place among the other quads of a frame, below the subtitles that
 * follow it. The tint's alpha fades the picture; the result is
 * premultiplied like the sprites, by the opacity too.
 */

cbuffer WindowTransform : register(b0, space1)
{
    float4x4 windowToClip;
};

/*
 * levels: the scale from a sampled value to its code value, the code of
 * black and the span from black to white, and the code of no colour
 * difference. opacityLevels: the span of the colour differences, the code
 * of no opacity and the span to full opacity, and 1 when the opacity counts.
 */
cbuffer VideoLevels : register(b0, space3)
{
    float4 levels;
    float4 opacityLevels;
};

Texture2D<float4> brightnessTexture : register(t0, space2);
Texture2D<float4> blueDifferenceTexture : register(t1, space2);
Texture2D<float4> redDifferenceTexture : register(t2, space2);
Texture2D<float4> opacityTexture : register(t3, space2);
SamplerState brightnessSampler : register(s0, space2);
SamplerState blueDifferenceSampler : register(s1, space2);
SamplerState redDifferenceSampler : register(s2, space2);
SamplerState opacitySampler : register(s3, space2);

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
    float2 place = input.textureCoordinate;
    float brightness = brightnessTexture.Sample(brightnessSampler, place).r * levels.x;
    float blue = blueDifferenceTexture.Sample(blueDifferenceSampler, place).r * levels.x;
    float red = redDifferenceTexture.Sample(redDifferenceSampler, place).r * levels.x;
    float opacityCode = opacityTexture.Sample(opacitySampler, place).r * levels.x;
    float y = (brightness - levels.y) / levels.z;
    float u = (blue - levels.w) / opacityLevels.x;
    float v = (red - levels.w) / opacityLevels.x;
    float3 color = float3(y + 1.5748 * v, y - 0.1873 * u - 0.4681 * v, y + 1.8556 * u);
    float opacity = saturate((opacityCode - opacityLevels.y) / opacityLevels.z);
    opacity = lerp(1.0, opacity, opacityLevels.w);
    return float4(saturate(color) * input.tint.rgb * opacity, opacity) * input.tint.a;
}
