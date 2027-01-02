struct Reflection {
    float3 first; float center;
    float3 second; float inverseRadius;
};
cbuffer Params : register(b0) {
    float2 size, center;
    float2 halfSize;
    float radius, alpha;
    float2 pointer;
    float thickness, frost;
    float dark, tint, live, scale;
    float separator, vertical, inward, pad;
    Reflection reflections[3];
};
Texture2D scene : register(t0);
SamplerState linearClamp : register(s0);
float4 vs(uint index : SV_VertexID) : SV_POSITION {
    return float4(index == 1 ? 3 : -1, index == 2 ? -3 : 1, 0, 1);
}
// G2-continuous Apple-style superellipse (squircle) signed distance.
// Calibrated to Apple CALayerCornerCurveContinuous (p ~= 1.525, n = 3.25) so both the tangent
// lead-in and 45-degree corner inset match nominal corner radius R without appearing overly square.
static const float SQUIRCLE_N = 3.25;
static const float SQUIRCLE_K = 1.524954; // (1 - sqrt(0.5)) / (1 - 2^(-1/3.25))
void squircleParams(out float reff, out float n) {
    float h = min(halfSize.x, halfSize.y);
    float r = min(radius, h);
    if (r <= 1e-4 || h <= 1e-4) {
        reff = 0.0;
        n = 2.0;
    } else if (r * SQUIRCLE_K <= h) {
        reff = r * SQUIRCLE_K;
        n = SQUIRCLE_N;
    } else {
        reff = h;
        n = max(2.0, -1.0 / log2(max(1.0 - 0.29289322 * (r / h), 1e-4)));
    }
}
float dist(float2 p) {
    float reff, sn;
    squircleParams(reff, sn);
    float2 q = abs(p) - halfSize + reff;
    if (max(q.x, q.y) <= 0.0 || reff <= 1e-4)
        return max(q.x, q.y) - reff;
    float2 c = max(q, 0.0);
    if (min(c.x, c.y) <= 1e-5)
        return max(c.x, c.y) - reff;
    float2 cn = pow(c, sn);
    float sum = cn.x + cn.y;
    float lp = pow(sum, 1.0 / sn);
    float2 g = pow(c, sn - 1.0);
    float gradMag = length(g) / max(pow(sum, (sn - 1.0) / sn), 1e-6);
    return (lp - reff) / max(gradMag, 0.5);
}
float3 sampleScene(float2 uv, float3 c) {
    [branch] if (frost > 0) {
        float2 r = frost * scale / size;
        c *= 0.16;
        [unroll] for (int i = 0; i < 12; ++i) {
            float a = i * 2.399963;
            c += scene.SampleLevel(linearClamp, uv + float2(cos(a), sin(a)) * r * sqrt((i + 1) / 12.), 0).rgb *
                 0.07;
        }
    }
    return c;
}
float4 ps(float4 pos : SV_POSITION) : SV_TARGET {
    float2 p = pos.xy - center;
    float d = dist(p);
    float mask = saturate(0.5 - d);
    if (d >= 6 * scale || alpha <= 0)
        return 0;
    float shade = 0;
    if (mask < 1) {
        float shift = dist(p - float2(0, 2.2 * scale));
        shade = .20 * exp2(-max(0., shift) / (2.65 * scale)) * (1 - smoothstep(3 * scale, 6 * scale, d));
    }
    if (mask == 0)
        return float4(0, 0, 0, shade * alpha);
    // Smooth analytic outward normal of the squircle, continuous across straight-to-corner transitions.
    float reff, sn;
    squircleParams(reff, sn);
    float2 q = abs(p) - halfSize + reff;
    float2 corner = max(q, 0.0);
    float2 n;
    if (min(corner.x, corner.y) > 1e-5 && reff > 1e-4) {
        float2 g = pow(corner, sn - 1.0);
        n = sign(p) * (g * rsqrt(max(dot(g, g), 1e-12)));
    } else {
        n = sign(p) * (q.x > q.y ? float2(1, 0) : float2(0, 1));
    }
    float edge = exp(min(0., d) / (8 * scale));
    float2 bend = n * thickness * scale * edge * (1.15 - .42 * edge) * smoothstep(0., .10, edge);
    float2 uv = (pos.xy - bend) / size;
    float2 spread = bend * .095 / size;
    float3 base = lerp(float3(.96, .96, .96), float3(.09, .09, .09), dark);
    float3 c = base;
    if (live > .5) {
        float3 source = scene.SampleLevel(linearClamp, uv, 0).rgb;
        c = sampleScene(uv, source);
        [branch] if (edge > .001 && thickness > 0) {
            c.r += .7 * (scene.SampleLevel(linearClamp, uv + spread, 0).r - source.r);
            c.b += .7 * (scene.SampleLevel(linearClamp, uv - spread, 0).b - source.b);
        }
        c = lerp(c, base, tint);
    }
    // The long facets reflect a broad light source,
    // while the key light follows the curvature around the upper left corner.
    float z = max(0., -d);
    float facet = smoothstep(.06, .98, abs(vertical > .5 ? n.x : n.y));
    float key = saturate(dot(n, float2(-.45, -.893)));
    float upper = saturate(-n.y);
    float2 delta = pointer - pos.xy;
    float dist2 = dot(delta, delta);
    float local = all(pointer > 0) ? saturate(1 - dist2 / (scale * scale * 16000)) : 0;
    float sparkle = local * local * smoothstep(-.4, .96, dot(-n, delta * rsqrt(max(1.,dist2))));
    float rim = 1 - smoothstep(.10, 1.1 + .10 * scale, abs(z - .48 * scale));
    float inner = exp2(-z / (2.45 * scale));
    float glint = rim * (.055 + .40 * facet + .27 * key * key + .32 * sparkle);
    c *= 1 - (.065 + .17 * (1 - facet) + .035 * (1 - upper)) * inner;
    c += .014 * (1 - p.y / halfSize.y) + inner * (.07 * facet + .08 * key + .12 * sparkle);
    // Local color sits under the neutral specular highlight, never outside the glass.
    [branch] if (reflections[0].inverseRadius > 0 && edge > .08) {
        float axis = vertical > .5 ? pos.y : pos.x;
        float facing = (vertical > .5 ? n.x : n.y) * inward;
        float3 reflected = 0;
        [unroll] for (int i = 0; i < 3; ++i) {
            Reflection r = reflections[i];
            float t = (axis - r.center) * r.inverseRadius;
            float falloff = saturate(1 - t * t);
            reflected += lerp(r.first, r.second, smoothstep(-.48, .48, t)) * falloff * falloff;
        }
        float peak = max(reflected.r, max(reflected.g, reflected.b));
        float strength = (.23 * inner + .10 * edge) * (.76 + .24 * facing);
        c += (reflected - c * peak) * strength * lerp(.86, 1., dark);
    }
    c = lerp(c, 1., saturate(glint));
    if(separator>0){
        float2 localAxis=vertical>.5?pos.yx:pos.xy;
        float along=abs(localAxis.x-separator);
        float across=vertical>.5?abs(p.x):abs(p.y);
        float stroke=(1-smoothstep(.25,1.05,along))*(1-smoothstep(-.7,.7,across-(vertical>.5?halfSize.x:halfSize.y)*.64));
        c=lerp(c,dark>.5?1.:0.,stroke*(dark>.5?.45:.32));
    }
    float a = mask * alpha;
    return float4(saturate(c) * a, a + (1 - mask) * shade * alpha);
}

// scRGB output duplication can supply linear FP16. Convert only the Dock crop.
float4 convertPS(float4 pos : SV_POSITION) : SV_TARGET {
    float3 v = saturate(scene.Load(int3(pos.xy, 0)).rgb * live);
    float3 hi = 1.055 * pow(v, 1./2.4) - .055;
    return float4(lerp(12.92*v,hi,step(.0031308,v)),1);
}
cbuffer SpriteParams : register(b1) {
    float2 origin; float extent, opacity;
    float4 ink;
};
struct Vertex {float4 pos : SV_POSITION; float2 uv : TEXCOORD0;};
Vertex iconVS(uint index : SV_VertexID) {
    Vertex v;
    v.uv = float2(index & 1, index >> 1);
    // Solid marks store rectangle height in the icon opacity slot.
    float2 screen = origin + v.uv * float2(extent, ink.a > 0 ? opacity : extent);
    v.pos = float4(screen / size * float2(2,-2) + float2(-1,1), 0, 1);
    return v;
}
float4 iconPS(Vertex v) : SV_TARGET {
    if (ink.a > 0) {
        float2 dims = float2(extent, opacity);
        float r = min(extent, opacity) * .5;
        float2 q = max(0., abs(v.uv - .5) * dims - dims * .5 + r);
        float coverage = saturate(.5 + r - length(q));
        return float4(ink.rgb,1) * (coverage * ink.a);
    }
    return scene.Sample(linearClamp, v.uv) * opacity;
}
