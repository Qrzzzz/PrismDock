cbuffer LibCB : register(b0) {
    float4 rect;        // Quad: x, y, w, h (px). Kawase: texelSize.x, texelSize.y, offset, 0.
    float4 uvRect;      // u0, v0, u1, v1
    float4 viewport;    // vw, vh, dark (0/1), opacity
    float4 fillColor;   // rgba (straight RGB + alpha for cardPS/backdropPS; tint RGB + alpha for texPS)
    float4 borderColor; // rgba (straight RGB + alpha for card inner rim)
    float4 shape;       // cornerRadius, superN (3.25 Apple squircle / 2.0 round), shadowAlpha, shadowPad
    float4 clipRect;    // left, top, right, bottom (px); disabled if right <= left
    float4 extra;       // sheenStrength, blurMix, dimAmount, borderWidth
};

Texture2D tex0 : register(t0);
Texture2D tex1 : register(t1);
SamplerState samp : register(s0);

struct FullOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

struct QuadOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float2 localPos : TEXCOORD1;
};

FullOut libFullVS(uint id : SV_VertexID) {
    FullOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv = uv;
    o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    return o;
}

QuadOut libQuadVS(uint id : SV_VertexID) {
    QuadOut o;
    float2 c = float2(id & 1, (id >> 1) & 1);
    float pad = shape.w;
    float2 p = float2(rect.x - pad + c.x * (rect.z + 2.0 * pad),
                      rect.y - pad + c.y * (rect.w + 2.0 * pad));
    float2 center = rect.xy + rect.zw * 0.5;
    o.localPos = p - center;
    o.uv = lerp(uvRect.xy, uvRect.zw, c);
    o.pos = float4(p.x / viewport.x * 2.0 - 1.0, 1.0 - p.y / viewport.y * 2.0, 0.0, 1.0);
    return o;
}

float4 libKawaseDownPS(FullOut i) : SV_Target {
    float2 hp = rect.xy * rect.z;
    float4 sum = tex0.Sample(samp, i.uv) * 4.0;
    sum += tex0.Sample(samp, i.uv - hp);
    sum += tex0.Sample(samp, i.uv + hp);
    sum += tex0.Sample(samp, i.uv + float2(hp.x, -hp.y));
    sum += tex0.Sample(samp, i.uv - float2(hp.x, -hp.y));
    return sum * 0.125;
}

float4 libKawaseUpPS(FullOut i) : SV_Target {
    float2 hp = rect.xy * rect.z;
    float4 sum = 0.0;
    sum += tex0.Sample(samp, i.uv + float2(-hp.x * 2.0, 0.0));
    sum += tex0.Sample(samp, i.uv + float2(-hp.x, hp.y)) * 2.0;
    sum += tex0.Sample(samp, i.uv + float2(0.0, hp.y * 2.0));
    sum += tex0.Sample(samp, i.uv + float2(hp.x, hp.y)) * 2.0;
    sum += tex0.Sample(samp, i.uv + float2(hp.x * 2.0, 0.0));
    sum += tex0.Sample(samp, i.uv + float2(hp.x, -hp.y)) * 2.0;
    sum += tex0.Sample(samp, i.uv + float2(0.0, -hp.y * 2.0));
    sum += tex0.Sample(samp, i.uv + float2(-hp.x, -hp.y)) * 2.0;
    return sum / 12.0;
}

float4 libBackdropPS(FullOut i) : SV_Target {
    float3 src = tex0.Sample(samp, i.uv).rgb;
    float luma = dot(src, float3(0.2126, 0.7152, 0.0722));
    float2 centered = (i.uv - 0.5) * 2.0;
    float vig = saturate(1.0 - 0.12 * dot(centered, centered));
    float3 col;
    if (viewport.z > 0.5) {
        // Dark theme: tame bright desktop areas, keep rich frosted color harmony.
        float3 sat = lerp(luma.xxx, src, 1.12);
        float3 darkened = sat * 0.44;
        col = lerp(darkened, fillColor.rgb, fillColor.a) * vig;
    } else {
        // Light theme: airy frosted mist with soft desktop hue bleed-through.
        float3 soft = lerp(luma.xxx, src, 0.85);
        float3 lifted = lerp(soft, float3(0.96, 0.97, 0.99), 0.36);
        col = lerp(lifted, fillColor.rgb, fillColor.a) * lerp(0.95, 1.0, vig);
    }
    float a = saturate(viewport.w);
    return float4(col * a, a);
}

float4 libCompositePS(FullOut i) : SV_Target {
    float blurMix = saturate(extra.y);
    float scale = 1.0 - 0.055 * blurMix;
    float2 suv = (i.uv - 0.5) / max(scale, 0.5) + 0.5;
    float2 cuv = saturate(suv);
    float4 sharp = tex0.Sample(samp, cuv);
    float4 blurred = tex1.Sample(samp, cuv);
    float4 col = lerp(sharp, blurred, blurMix);
    float dim = saturate(extra.z) * col.a;
    float3 scrim = viewport.z > 0.5 ? float3(0.02, 0.03, 0.05) : float3(0.88, 0.91, 0.96);
    col.rgb = lerp(col.rgb, scrim * col.a, dim);
    return col;
}

float sdSquircle(float2 p, float2 halfExt, float r, float n) {
    float h = min(halfExt.x, halfExt.y);
    float rn = min(r, h);
    float reff = rn;
    float effN = n;
    if (n > 2.01 && rn > 1e-4 && h > 1e-4) {
        float k = 0.29289322 / max(1.0 - exp2(-1.0 / n), 1e-5);
        if (rn * k <= h) {
            reff = rn * k;
        } else {
            reff = h;
            effN = max(2.0, -1.0 / log2(max(1.0 - 0.29289322 * (rn / h), 1e-4)));
        }
    }
    float2 q = abs(p) - (halfExt - reff);
    float2 outside = max(q, 0.0);
    float res = max(q.x, q.y) - reff;
    if (min(outside.x, outside.y) > 1e-5) {
        float rr = max(reff, 1e-4);
        float2 u = outside / rr;
        float L = pow(pow(u.x, effN) + pow(u.y, effN), 1.0 / effN);
        float invL = 1.0 / max(L, 1e-5);
        float2 grad = float2(pow(u.x * invL, effN - 1.0), pow(u.y * invL, effN - 1.0));
        res = (L - 1.0) * rr / max(length(grad), 0.35);
    }
    return res;
}

float clipCoverage(float2 posPx) {
    if (clipRect.z <= clipRect.x || clipRect.w <= clipRect.y)
        return 1.0;
    float dx = min(posPx.x - clipRect.x, clipRect.z - posPx.x);
    float dy = min(posPx.y - clipRect.y, clipRect.w - posPx.y);
    return saturate(min(dx, dy) + 0.5);
}

float4 libCardPS(QuadOut i) : SV_Target {
    float clipA = clipCoverage(i.pos.xy);
    if (clipA <= 0.001)
        discard;
    float2 halfExt = rect.zw * 0.5;
    float r = min(shape.x, min(halfExt.x, halfExt.y));
    float n = max(shape.y, 2.0);
    float dist = sdSquircle(i.localPos, halfExt, r, n);
    float cover = saturate(0.5 - dist);

    float shadowA = 0.0;
    if (shape.z > 0.001 && shape.w > 0.5) {
        float shadowY = shape.w * 0.22;
        float sd = sdSquircle(i.localPos - float2(0.0, shadowY), halfExt, r, n);
        float sigma = max(shape.w * 0.38, 1.0);
        float fall = max(sd, 0.0) / sigma;
        shadowA = shape.z * exp(-0.5 * fall * fall) * (1.0 - cover);
    }
    if (cover <= 0.001 && shadowA <= 0.001)
        discard;

    float vNorm = saturate(i.localPos.y / max(rect.w, 1.0) + 0.5);
    float sheen = extra.x * pow(1.0 - vNorm, 1.8);
    float bw = max(extra.w, 1.0);
    float rim = saturate(dist + bw + 0.5) * cover;
    float rimShade = lerp(1.28, 0.68, vNorm);

    // Optional frosted backdrop sampling for cards/modals (extra.y > 0 mixes screen backdrop tint).
    float3 glassRgb = fillColor.rgb;
    if (extra.y > 0.001) {
        float2 suv = i.pos.xy / viewport.xy;
        float3 bg = tex0.Sample(samp, suv).rgb;
        float luma = dot(bg, float3(0.2126, 0.7152, 0.0722));
        bg = lerp(luma.xxx, bg, viewport.z > 0.5 ? 1.15 : 0.90);
        glassRgb = lerp(glassRgb, bg, extra.y);
    }
    glassRgb = saturate(glassRgb + sheen);
    float glassA = saturate(fillColor.a) * cover;
    float4 outCol = float4(glassRgb * glassA, glassA);

    // Inner specular rim over glass fill (premultiplied source-over).
    float rimA = saturate(borderColor.a * rimShade) * rim;
    float3 rimRgb = saturate(borderColor.rgb);
    outCol.rgb = rimRgb * rimA + outCol.rgb * (1.0 - rimA);
    outCol.a = rimA + outCol.a * (1.0 - rimA);

    // Soft drop shadow underneath glass.
    float3 shRgb = viewport.z > 0.5 ? float3(0.0, 0.0, 0.0) : float3(0.08, 0.12, 0.20);
    float4 shadowCol = float4(shRgb * shadowA, shadowA);
    outCol = outCol + shadowCol * (1.0 - outCol.a);

    float totalA = saturate(viewport.w) * clipA;
    return outCol * totalA;
}

float4 libTexPS(QuadOut i) : SV_Target {
    float clipA = clipCoverage(i.pos.xy);
    if (clipA <= 0.001)
        discard;
    float4 tex = tex0.Sample(samp, i.uv);
    float a = saturate(fillColor.a * viewport.w) * clipA;
    return float4(tex.rgb * fillColor.rgb * a, tex.a * a);
}
