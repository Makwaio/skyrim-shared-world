#pragma once

// The colors on the land, see TerritoryPainter. The first block is TerritoryPainter::Look
constexpr const char kTerritoryShader[] = R"(
cbuffer Look : register(b0)
{
    row_major float4x4 ToWorld;
    float4 Map;     // left, bottom, 1 / width, 1 / height
    float4 View;    // time, strength, size of a pixel one unit away, how many glows
    float4 Aim;     // x, y: where the player points, in parts of the picture. z, w: how far the camera is shifted this time
    float4 Pointed; // the piece of land under the pointer, and how much that shows
    float4 Fill[160]; // a: how much of it
    float4 Edge[160]; // a: which side, and a half more when it gets stripes
    float4 Glow[12];  // x, y, reach, strength
};
Texture2D<float> Depth : register(t0);
Texture2D Picture : register(t1);
Texture2D<uint4> Land : register(t2); // see TerritoryField
Texture2D<float> Water : register(t3); // 1 where it is
SamplerState Smooth : register(s0);

static const float Point = 512.0;   // one point of the map in the world

float4 Corners(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 2 ? 3.0 : -1.0, id == 1 ? 3.0 : -1.0, 0.0, 1.0);
}

float Hash(float2 p)
{
    p = frac(p * float2(0.1031, 0.1030));
    p += dot(p, p.yx + 33.33);
    return frac((p.x + p.y) * p.x);
}

float Noise(float2 p)
{
    float2 i = floor(p), f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), f.x), lerp(Hash(i + float2(0, 1)), Hash(i + float2(1, 1)), f.x), f.y);
}

float Line(float away, float wide, float soft)
{
    return 1.0 - smoothstep(wide - soft, wide + soft, away);
}

// Where in the world a point of the picture lies. The depth is drawn with the camera shifted by a part of a pixel, another part every time
// (that is how the game smooths edges), the picture isn't. So the depth is read where the point went, between the four around that
bool Find(float2 uv, out float3 world, out float away)
{
    uint wide, high;
    Depth.GetDimensions(wide, high);
    float2 at = (uv + float2(Aim.z, -Aim.w) * 0.5) * float2(wide, high) - 0.5;
    int2 i = int2(floor(at));
    float2 f = at - i;
    int2 last = int2(wide, high) - 1;
    float d0 = Depth.Load(int3(clamp(i, 0, last), 0)), d1 = Depth.Load(int3(clamp(i + int2(1, 0), 0, last), 0));
    float d2 = Depth.Load(int3(clamp(i + int2(0, 1), 0, last), 0)), d3 = Depth.Load(int3(clamp(i + int2(1, 1), 0, last), 0));
    float depth = lerp(lerp(d0, d1, f.x), lerp(d2, d3, f.x), f.y);
    float4 there = mul(ToWorld, float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0));
    away = 1.0 / there.w;
    world = there.xyz * away;
    return max(max(d0, d1), max(d2, d3)) < 1.0; // no sky
}

float4 Paint(float4 at : SV_Position) : SV_Target
{
    uint picWide, picHigh, landWide, landHigh;
    Picture.GetDimensions(picWide, picHigh);
    float2 uv = at.xy / float2(picWide, picHigh);
    float3 world;
    float away;
    if (!Find(uv, world, away))
        discard;
    float2 spot = (world.xy - Map.xy) * Map.zw;
    if (any(spot < 0.0) || any(spot > 1.0))
        discard;

    // The border isn't drawn with a ruler
    float2 wave = float2(Noise(world.xy / 2600.0), Noise(world.yx / 2600.0 + 17.0)) - 0.5;
    Land.GetDimensions(landWide, landHigh);
    float2 p = spot * float2(landWide, landHigh) + wave * 1700.0 / Point - 0.5;
    int2 i = int2(floor(p));
    float2 f = p - i;
    uint4 near[4] = {Land.Load(int3(i, 0)), Land.Load(int3(i + int2(1, 0), 0)), Land.Load(int3(i + int2(0, 1), 0)), Land.Load(int3(i + int2(1, 1), 0))};
    float part[4] = {(1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y};

    // Which of the pieces around the spot it belongs to: how deep it lies inside of each, between the four points
    uint hold = 0;
    float best = -99.0;
    int k, j;
    [unroll] for (k = 0; k < 4; ++k)
    {
        float deep = 0.0;
        [unroll] for (j = 0; j < 4; ++j)
        {
            float to = near[j].y / 8.0 - 0.5;
            deep += part[j] * (near[j].x == near[k].x ? to : -to);
        }
        if (deep > best)
        {
            best = deep;
            hold = near[k].x;
        }
    }
    if (hold == 9)
        discard; // nobody's: outside of Skyrim
    // The same for the sides
    float side = floor(Edge[hold].a), other = 0.0;
    [unroll] for (j = 0; j < 4; ++j)
    {
        float to = near[j].z / 8.0 - 0.5;
        other += part[j] * (floor(Edge[near[j].x].a) == side ? to : -to);
    }

    // In points of the map: how far to somebody else's land, and to the next piece of it
    float border = max(other, 0.0), toHold = max(best, 0.0);
    float pixel = max(away * View.z / Point, 0.001);

    // Only the land is colored, never the sea, a lake or a river: waves and the shore's own height come and go in the depth, and the color
    // on them with those (31/12/2026). How large a pixel is on the ground says which size of the picture of the water to read
    float ground = 1.0 - smoothstep(0.22, 0.6, Water.SampleLevel(Smooth, spot, log2(max(pixel * 4.0, 1.0))));
    float3 scene = Picture.Load(int3(at.xy, 0)).rgb;
    float light = dot(scene, float3(0.30, 0.59, 0.11));

    // Dyed like cloth: strongest along the border, thinner in the middle, and never quite even
    float grain = Noise(world.xy / 5200.0) * 0.6 + Noise(world.xy / 1500.0) * 0.4;
    float edge = exp(-border / 5.5);
    float much = Fill[hold].a * lerp(0.50, 0.86, edge) * (0.86 + 0.28 * grain);
    float shade = hold >= 10 ? 0.86 + 0.07 * float((hold * 7u) % 5u) : 1.0; // every place its own shade of its side's color
    float3 dyed = Fill[hold].rgb * shade * (0.22 + 1.25 * light) + 0.10 * light;
    if (frac(Edge[hold].a) > 0.25)
    {
        // Whoever is an enemy: stripes, so that it doesn't take the color alone
        float band = abs(frac((world.x + world.y) / 7000.0) - 0.5) * 2.0;
        float fine = saturate(pixel * 512.0 / 2400.0) * 0.5 + 0.06;
        dyed *= lerp(0.42, 1.12, smoothstep(0.42 - fine, 0.42 + fine, band));
    }
    float3 color = lerp(scene, dyed, saturate(much));

    // Between two sides a dark line with the border color inside of it, between two pieces of one side a thinner one of the same kind
    float soft = pixel * 0.9;
    float thick = max(0.55, pixel * 2.6);
    float dark = Line(border, thick * 0.55, soft);
    float bright = Line(abs(border - thick * 1.25), thick * 0.62, soft);
    color = lerp(color, Edge[hold].rgb * (0.45 + 0.75 * light), bright * 0.92 * Fill[hold].a);
    color = lerp(color, float3(0.03, 0.025, 0.02), dark * 0.85);
    float inside = step(thick * 2.2, border); // between two pieces of one side
    float narrow = max(0.3, pixel * 0.8);
    float rim = Line(abs(toHold - narrow * 2.1), narrow * 0.9, soft) * inside;
    color = lerp(color, Edge[hold].rgb * (0.45 + 0.75 * light), rim * 0.8 * Fill[hold].a);
    color = lerp(color, float3(0.03, 0.025, 0.02), Line(toHold, narrow, soft) * inside * 0.82);

    // The land under the pointer is lighter and has its own bright hem
    if (hold == uint(Pointed.x) && Pointed.y > 0.0)
    {
        float hem = Line(abs(toHold - thick * 0.9), thick * 0.55, soft);
        color = lerp(color, saturate(color * 1.18 + 0.03), Pointed.y);
        color = lerp(color, Edge[hold].rgb, hem * 0.8 * Pointed.y);
    }

    float shown = ground * View.y;
    color = lerp(scene, color, shown);

    // Somebody is on their way there
    float3 red = 0.0;
    for (j = 0; j < int(View.w); ++j)
    {
        float r = length(world.xy - Glow[j].xy) / Glow[j].z;
        float beat = 0.5 + 0.5 * sin(View.x * 2.6);
        float ring = frac(View.x * 0.35);
        float around = exp(-r * r * 2.2) * (0.55 + 0.45 * beat) + 0.55 * exp(-pow((r - ring * 1.7) * 9.0, 2.0)) * (1.0 - ring);
        red += float3(1.0, 0.09, 0.03) * around * Glow[j].w;
    }
    red *= ground;
    color = lerp(color, float3(0.75, 0.05, 0.02) * (0.35 + light), saturate(red.r * 0.72)) + red * 0.34;
    return float4(saturate(color), 1.0);
}

// Drawn into a single point: where in the world the player points
float4 Under(float4 at : SV_Position) : SV_Target
{
    float3 world;
    float away;
    bool found = Find(Aim.xy, world, away);
    return float4(world.xy, found ? 1.0 : 0.0, 1.0);
}
)";
