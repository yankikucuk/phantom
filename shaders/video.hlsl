/*
 * The video shader draws the pictures of cinematic videos, which dav1d
 * decodes into three planes: brightness (Y) at full size and two colour
 * differences (U and V) at half the width and height. Each plane is a
 * single-channel texture, and the fragment stage turns the three samples
 * into a colour with the BT.709 matrix of high-definition video, in the
 * limited range that video encoders write, where brightness runs from 16 to
 * 235 and the colour differences from 16 to 240 of 255.
 *
 * The vertices are the quads of the sprite batch, so a video is drawn in
 * its place among the other quads of a frame, below the subtitles that
 * follow it. The tint's alpha fades the picture; the result is
 * premultiplied like the sprites.
 */

cbuffer WindowTransform : register(b0, space1)
{
    float4x4 windowToClip;
};

Texture2D<float4> brightnessTexture : register(t0, space2);
Texture2D<float4> blueDifferenceTexture : register(t1, space2);
Texture2D<float4> redDifferenceTexture : register(t2, space2);
SamplerState brightnessSampler : register(s0, space2);
SamplerState blueDifferenceSampler : register(s1, space2);
SamplerState redDifferenceSampler : register(s2, space2);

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
    float brightness = brightnessTexture.Sample(brightnessSampler, input.textureCoordinate).r;
    float blue = blueDifferenceTexture.Sample(blueDifferenceSampler, input.textureCoordinate).r;
    float red = redDifferenceTexture.Sample(redDifferenceSampler, input.textureCoordinate).r;
    float y = (brightness - 16.0 / 255.0) * (255.0 / 219.0);
    float u = (blue - 128.0 / 255.0) * (255.0 / 224.0);
    float v = (red - 128.0 / 255.0) * (255.0 / 224.0);
    float3 color = float3(y + 1.5748 * v, y - 0.1873 * u - 0.4681 * v, y + 1.8556 * u);
    return float4(saturate(color) * input.tint.rgb, 1.0) * input.tint.a;
}
