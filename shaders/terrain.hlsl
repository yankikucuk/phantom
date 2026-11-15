/*
 * The terrain shader draws the height field of a map and blends its
 * materials, as terrain.md describes. The vertex stage places the corners
 * of the cells through the camera's matrix, so the same shader serves the
 * front and the isometric view.
 *
 * The fragment stage reads the blend weights of up to eight materials from
 * two layers of the weight texture, four materials per layer. Each weight
 * is disturbed by value noise and then sharpened, so the border between
 * two materials becomes an irregular, natural line instead of a smooth
 * gradient. Every material tiles over the world at its own scale.
 *
 * The ground is then shaded by its slope against a light from the
 * north-west and above. Every corner of the mesh brings the normal of the
 * ground around it, which the graphics card blends across the cells, so
 * hills are shaded smoothly instead of triangle by triangle. A material
 * may bring a normal map, whose directions are blended by the same weights
 * as the colours and lean the ground's normal; a material without one
 * leaves it as it is, so flat ground without normal maps keeps exactly its
 * colours. The normal maps follow the OpenGL convention, red toward the
 * image's right and green toward its top.
 */

static const uint MAX_MATERIALS = 8;

cbuffer TerrainTransform : register(b0, space1)
{
    float4x4 worldToClip;
};

Texture2DArray<float4> materialTextures : register(t0, space2);
Texture2DArray<float4> weightTextures : register(t1, space2);
Texture2DArray<float4> lightTexture : register(t2, space2);
Texture2DArray<float4> normalTextures : register(t3, space2);
SamplerState materialSampler : register(s0, space2);
SamplerState weightSampler : register(s1, space2);
SamplerState lightSampler : register(s2, space2);
SamplerState normalSampler : register(s3, space2);

cbuffer TerrainLook : register(b0, space3)
{
    /* The number of cells that one repeat of each material's texture covers. */
    float4 materialScales[2];
    float2 mapSize;
    float materialCount;
    /* How far the noise moves the borders between materials, from 0 to 1. */
    float noiseStrength;
    /* The frame's ambient light, which multiplies the ground as it does the lit sprites. */
    float4 ambient;
    /* One for each material that has a normal map, zero for the others. */
    float4 normalMapped[2];
};

struct VertexInput
{
    float3 position : TEXCOORD0;
    /* The corner's normal, x east, y north and z up; the fourth part is padding. */
    float4 normal : TEXCOORD1;
};

struct VertexOutput
{
    float2 world : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float4 position : SV_Position;
};

VertexOutput vertexMain(VertexInput input)
{
    VertexOutput output;
    output.world = input.position.xy;
    output.normal = input.normal.xyz;
    output.position = mul(worldToClip, float4(input.position, 1.0));
    return output;
}

/* The integer hash of Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020. */
uint permutedHash(uint value)
{
    uint state = value * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

/* Returns a value from 0 to 1 that belongs to one corner of the noise lattice. */
float latticeValue(int2 corner, uint seed)
{
    uint mixed = permutedHash(asuint(corner.x) ^ permutedHash(asuint(corner.y) ^ seed));
    return float(mixed & 0xffffu) / 65535.0;
}

/* Value noise: the lattice values are blended smoothly between the corners. */
float valueNoise(float2 position, uint seed)
{
    float2 lower = floor(position);
    float2 fraction = position - lower;
    float2 smoothed = fraction * fraction * (3.0 - 2.0 * fraction);
    int2 corner = int2(lower);
    float bottom = lerp(latticeValue(corner, seed), latticeValue(corner + int2(1, 0), seed),
                        smoothed.x);
    float top = lerp(latticeValue(corner + int2(0, 1), seed),
                     latticeValue(corner + int2(1, 1), seed), smoothed.x);
    return lerp(bottom, top, smoothed.y);
}

/* Two octaves of noise: coarse bays of about two cells and finer ragged edges. */
float borderNoise(float2 world, uint material)
{
    float coarse = valueNoise(world * 0.6, material * 2u + 1u);
    float fine = valueNoise(world * 2.3, material * 2u + 2u);
    return coarse * 0.7 + fine * 0.3;
}

/*
 * Returns how much brighter or darker the slope makes the ground: 1 on
 * flat ground, more on slopes facing the light and less on those facing
 * away, kept between a half and a quarter more.
 */
float slopeShade(float3 normal)
{
    float3 light = normalize(float3(-0.5, 0.6, 0.9));
    return clamp(dot(normal, light) / light.z, 0.5, 1.25);
}

/*
 * Leans the ground's normal by a direction of the normal maps. The
 * materials tile along the world's axes, so the image's right is east
 * along the ground and, since a texture's rows run down the image while
 * world y runs north, the image's top is south along the ground.
 */
float3 leanNormal(float3 ground, float3 detail)
{
    float3 east = normalize(float3(1.0, 0.0, 0.0) - ground * ground.x);
    float3 north = cross(ground, east);
    return normalize(east * detail.x - north * detail.y + ground * detail.z);
}

/* Returns the direction of a material's normal map, or straight up for a material without one. */
float3 detailNormal(float3 coordinate, float mapped)
{
    if (mapped < 0.5) {
        return float3(0.0, 0.0, 1.0);
    }
    return normalTextures.Sample(normalSampler, coordinate).rgb * 2.0 - 1.0;
}

float4 fragmentMain(VertexOutput input) : SV_Target0
{
    float2 weightCoordinate = input.world / mapSize;
    float4 firstLayer = weightTextures.Sample(weightSampler, float3(weightCoordinate, 0.0));
    float4 secondLayer = float4(0.0, 0.0, 0.0, 0.0);
    if (materialCount > 4.0) {
        secondLayer = weightTextures.Sample(weightSampler, float3(weightCoordinate, 1.0));
    }
    float weights[MAX_MATERIALS] = {
        firstLayer.r, firstLayer.g, firstLayer.b, firstLayer.a,
        secondLayer.r, secondLayer.g, secondLayer.b, secondLayer.a,
    };
    float scales[MAX_MATERIALS] = {
        materialScales[0].x, materialScales[0].y, materialScales[0].z, materialScales[0].w,
        materialScales[1].x, materialScales[1].y, materialScales[1].z, materialScales[1].w,
    };
    float mapped[MAX_MATERIALS] = {
        normalMapped[0].x, normalMapped[0].y, normalMapped[0].z, normalMapped[0].w,
        normalMapped[1].x, normalMapped[1].y, normalMapped[1].z, normalMapped[1].w,
    };

    float3 color = float3(0.0, 0.0, 0.0);
    float3 plainColor = float3(0.0, 0.0, 0.0);
    float3 detail = float3(0.0, 0.0, 0.0);
    float3 plainDetail = float3(0.0, 0.0, 0.0);
    float total = 0.0;
    for (uint material = 0; material < MAX_MATERIALS; material++) {
        if (float(material) >= materialCount || weights[material] <= 0.0) {
            continue;
        }
        float3 coordinate = float3(input.world / scales[material], float(material));
        float3 texel = materialTextures.Sample(materialSampler, coordinate).rgb;
        float3 direction = detailNormal(coordinate, mapped[material]);
        /*
         * The noise raises or lowers each weight, and the eighth power then
         * lets the strongest material win clearly, which leaves a narrow,
         * ragged seam where two materials meet.
         */
        float disturbed = weights[material] +
                          (borderNoise(input.world, material) - 0.5) * noiseStrength;
        float sharpened = pow(saturate(disturbed), 8.0);
        color += texel * sharpened;
        detail += direction * sharpened;
        total += sharpened;
        plainColor += texel * weights[material];
        plainDetail += direction * weights[material];
    }
    /* Where the noise has pushed every weight to zero, the plain blend is used. */
    float3 blended = total > 0.0001 ? color / total : plainColor;
    float3 blendedDetail = total > 0.0001 ? detail : plainDetail;
    /* Directions that cancel each other out leave the ground as it is. */
    blendedDetail = dot(blendedDetail, blendedDetail) > 0.000001 ? normalize(blendedDetail)
                                                                 : float3(0.0, 0.0, 1.0);
    float3 normal = leanNormal(normalize(input.normal), blendedDetail);
    /* The light texture has a texel at every corner, so its middles lie on the corners. */
    float2 lightCoordinate = (input.world + 0.5) / (mapSize + 1.0);
    float shadow = lightTexture.Sample(lightSampler, float3(lightCoordinate, 0.0)).r;
    float3 lit = blended * slopeShade(normal) * shadow * ambient.rgb;
    return float4(saturate(lit), 1.0);
}
