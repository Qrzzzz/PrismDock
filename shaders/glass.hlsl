cbuffer Params : register(b0) {
    float2 size, center;
    float2 halfSize;
    float radius, alpha;
    float2 pointer;
    float thickness, frost;
    float dark, tint, live, scale;
    float separator, vertical; float2 pad;
};
Texture2D scene : register(t0);
SamplerState linearClamp : register(s0);
float4 vs(uint index : SV_VertexID) : SV_POSITION {
    return float4(index == 1 ? 3 : -1, index == 2 ? -3 : 1, 0, 1);
}
float dist(float2 p) {
    float2 d = abs(p) - halfSize + radius;
    return length(max(d, 0)) + min(max(d.x, d.y), 0) - radius;
}
float3 sampleScene(float2 uv) {
    float3 c = scene.SampleLevel(linearClamp, uv, 0).rgb;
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
    float shade = .24 * exp(-max(0., dist(p - float2(0, 3 * scale))) / (4 * scale));
    if (mask == 0)
        return float4(0, 0, 0, shade * alpha);
    // Exact outward normal of the rounded rectangle, including its straight segments.
    float2 q = abs(p) - halfSize + radius;
    float2 corner = max(q, 0);
    float2 n = sign(p) * (max(q.x, q.y) > 0
                       ? corner * rsqrt(max(dot(corner, corner), 1e-8))
                       : (q.x > q.y ? float2(1,0) : float2(0,1)));
    float edge = exp(min(0., d) / (8 * scale));
    float2 bend = n * thickness * scale * edge * (1.15 - .42 * edge) * smoothstep(0., .10, edge);
    float2 uv = (pos.xy - bend) / size;
    float2 spread = bend * .095 / size;
    float3 base = lerp(float3(.96, .96, .96), float3(.09, .09, .09), dark);
    float3 c = base;
    if (live > .5) {
        c = sampleScene(uv);
        c.r +=
            .7 * (scene.SampleLevel(linearClamp, uv + spread, 0).r - scene.SampleLevel(linearClamp, uv, 0).r);
        c.b +=
            .7 * (scene.SampleLevel(linearClamp, uv - spread, 0).b - scene.SampleLevel(linearClamp, uv, 0).b);
        c = lerp(c, base, tint);
    }
    // Narrow neutral reflection along horizontal facets. The walls reflect a darker environment.
    float z = max(0., -d);
    float horizontal = smoothstep(.08, .98, abs(n.y));
    float upper = saturate(-n.y);
    float2 delta = pointer - pos.xy;
    float local = saturate(1 - dot(delta, delta) / (scale * scale * 17500));
    float sparkle = local * local * smoothstep(-.3, .98, dot(-n, delta * rsqrt(max(1.,dot(delta,delta)))));
    float band = 1 - smoothstep(.13, 1.28, abs(z - .52 * scale));
    float core = exp2(-z / (2.5 * scale));
    float glint = band * (.065 + horizontal * (.48 + .17 * upper) + .3 * sparkle);
    float3 tintLight = lerp(.87,1.,upper);
    float sky = lerp(.56,.89,upper);
    c *= 1 - (.08 + .23 * (1-horizontal)) * core;
    c += .017 * (1 - p.y / halfSize.y) + sky * core * (.1 * horizontal + .13 * sparkle);
    c = lerp(c, max(c,tintLight), saturate(glint));
    c += band * (.065 * horizontal + .14 * sparkle);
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
    float2 screen = origin + v.uv * extent;
    v.pos = float4(screen / size * float2(2,-2) + float2(-1,1), 0, 1);
    return v;
}
float4 iconPS(Vertex v) : SV_TARGET {
    if (ink.a > 0) {
        float coverage = saturate(.5 + (.5-length(v.uv-.5))*extent);
        return float4(ink.rgb,1) * (coverage * ink.a);
    }
    return scene.SampleLevel(linearClamp, v.uv, 0) * opacity;
}
