#pragma once

struct SceneDef {
    const char* name;
    const char* subtitle;
    const char* fragSrc;
};

inline constexpr const char* kSceneVertexShaderHLSL = R"HLSL(
struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut main(uint id : SV_VertexID) {
    VSOut o;
    float2 p = float2((id << 1) & 2, id & 2);
    o.pos = float4(p * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = float2(p.x, 1.0 - p.y);
    return o;
}
)HLSL";

inline constexpr const char* kHlslPreamble = R"HLSL(
cbuffer SceneCB : register(b0) {
    float2 uRes;
    float  uTime;
    float  uAudioTime;
    float4 uAudio; // x=bass, y=mid, z=treble, w=beat
    float4 uMeta;  // x=energy, y=centroid, z=signalLevel, w=unused
};

Texture2D uAudioTex : register(t0);
SamplerState uAudioSamp : register(s0);

struct PSIn {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

float sampleSpec(float x) {
    return uAudioTex.SampleLevel(uAudioSamp, float2(clamp(x, 0.004, 0.996), 0.25), 0).r;
}

float sampleSpecSlow(float x) {
    return uAudioTex.SampleLevel(uAudioSamp, float2(clamp(x, 0.004, 0.996), 0.25), 0).g;
}

float sampleWave(float x) {
    return uAudioTex.SampleLevel(uAudioSamp, float2(clamp(x, 0.004, 0.996), 0.75), 0).r * 2.0 - 1.0;
}

float3 palette(float t, float3 a, float3 b, float3 c, float3 d) {
    return a + b * cos(6.2831853 * (c * t + d));
}

float2 rot2v(float2 v, float a) {
    float c = cos(a);
    float s = sin(a);
    return float2(c * v.x - s * v.y, s * v.x + c * v.y);
}

float glmod(float x, float y) {
    return x - y * floor(x / y);
}

float safeAtan2(float y, float x) {
    bool z = (abs(x) < 1e-6 && abs(y) < 1e-6);
    return z ? 0.0 : atan2(y, z ? 1.0 : x);
}

float hash21(float2 p) {
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}

float invstep(float lo, float hi, float x) {
    return 1.0 - smoothstep(lo, hi, x);
}

float vnoise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float fbm(float2 p) {
    float v = 0.0;
    float a = 0.52;
    for (int i = 0; i < 4; ++i) {
        v += a * vnoise(p);
        p = rot2v(p * 2.04, 0.44) + float2(13.7, 29.3);
        a *= 0.50;
    }
    return v;
}

float3 fireBlackbody(float t) {
    t = clamp(t, 0.0, 1.65);
    float3 c0 = float3(0.0, 0.0, 0.0);
    float3 c1 = float3(0.58, 0.03, 0.00);
    float3 c2 = float3(1.00, 0.24, 0.01);
    float3 c3 = float3(1.00, 0.68, 0.08);
    float3 c4 = float3(1.00, 0.97, 0.78);
    float3 c = lerp(c0, c1, smoothstep(0.00, 0.22, t));
    c = lerp(c, c2, smoothstep(0.18, 0.54, t));
    c = lerp(c, c3, smoothstep(0.48, 0.88, t));
    c = lerp(c, c4, smoothstep(0.84, 1.38, t));
    return c;
}
)HLSL";

// Scene 1: Glow Cubes
inline constexpr const char* kSceneGlowCubes = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    uv *= 1.0 - 0.09 * beat;
    uv = rot2v(uv, uAudioTime * 0.18 + 0.08 * sin(uTime * 0.35));

    float r = length(uv);
    float ang = safeAtan2(uv.y, uv.x);
    float numSpokes = 10.0;
    float sector = 6.2831853 / numSpokes;

    float spokeId = floor((ang + 3.14159265) / sector);
    float localAng = glmod(ang + 3.14159265, sector) - sector * 0.5;
    float2 sp = float2(cos(localAng), sin(localAng)) * r;

    float3 col = float3(0.0, 0.0, 0.0);
    float rStart = 0.145 + 0.020 * bass;
    float rStep = 0.068 + 0.007 * beat;
    if (r > 0.08 && r < 0.50) {
        float spokeBand = sampleSpec(frac(spokeId * 0.1));
        for (int i = 0; i < 5; ++i) {
            float fi = (float)i;
            float centerR = rStart + fi * rStep;
            if (abs(r - centerR) > 0.048) continue;
            float2 cp = sp - float2(centerR, 0.0);

            float sVal = clamp(spokeBand * (0.88 + 0.18 * sin(fi * 1.3 + uAudioTime)), 0.0, 1.2);
            cp = rot2v(cp, 0.16 * sin(uAudioTime * 0.8 + fi * 0.6 + spokeId) * (0.25 + 0.75 * sig));

            float halfSize = (0.0155 + 0.0012 * fi) * (0.90 + 0.24 * sVal + 0.10 * beat);
            float2 d = abs(cp) - float2(halfSize, halfSize);
            float boxDist = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);

            float outerCrisp = invstep(0.0012, 0.0042, abs(boxDist));
            float outerBloom = 0.0045 / (abs(boxDist) + 0.0040);

            float2 dInner = abs(cp) - float2(halfSize * 0.44, halfSize * 0.44);
            float innerBox = length(max(dInner, 0.0)) + min(max(dInner.x, dInner.y), 0.0);
            float innerCrisp = invstep(0.0010, 0.0036, abs(innerBox));
            float innerBloom = 0.0028 / (abs(innerBox) + 0.0034);

            float diag = abs(abs(cp.x) - abs(cp.y));
            float cornerMask = smoothstep(halfSize * 0.38, halfSize * 0.50, max(abs(cp.x), abs(cp.y)))
                             * invstep(halfSize * 0.94, halfSize * 1.06, max(abs(cp.x), abs(cp.y)));
            float struts = (invstep(0.0012, 0.0045, diag) + 0.0022 / (diag + 0.0032)) * cornerMask;

            float idlePulse = (0.5 + 0.5 * sin(uTime * 2.0 - fi * 0.55 + spokeId * 0.6)) * (1.0 - sig);
            float brightness = 0.68 + 1.15 * sVal + 0.45 * beat + 0.25 * idlePulse;

            float3 amberGlow = float3(1.0, 0.70, 0.04);
            float3 hotGold = lerp(float3(1.0, 0.88, 0.18), float3(1.0, 0.98, 0.65), clamp(sVal * 0.65 + treble * 0.35, 0.0, 1.0));
            float sectorFade = invstep(sector * 0.28, sector * 0.50, abs(localAng));

            col += hotGold * (outerCrisp * 0.85 + innerCrisp * 0.65 + struts * 0.45) * brightness;
            col += amberGlow * (outerBloom * 0.55 + innerBloom * 0.38) * brightness * exp(-abs(boxDist) * 18.0) * sectorFade;
        }
    }

    col += float3(0.22, 0.14, 0.01) * exp(-r * 5.2) * (0.35 + 0.85 * bass);
    col = col / (1.0 + col * 0.32);
    return float4(col, 1.0);
}
)HLSL";

// Scene 2: Monster Spectrum
inline constexpr const char* kSceneMonsterSpectrum = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float bass = uAudio.x;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 col = float3(0.008, 0.005, 0.014);

    for (int layer = 0; layer < 2; ++layer) {
        float fl = (float)layer;
        float scale = (layer == 0) ? 6.5 : 11.5;
        float2 drift = float2(uTime * (0.04 + fl * 0.03), sin(uTime * 0.12 + fl) * 0.08);
        float2 sg = (p + drift) * scale;
        float2 id = floor(sg);
        float2 f = frac(sg) - 0.5;
        float h = hash21(id + fl * 37.0);
        if (h > 0.78) {
            float2 offset = float2(hash21(id + 11.3), hash21(id + 27.9)) - 0.5;
            float d = length(f - offset * 0.42);
            float radius = (layer == 0) ? (0.11 + 0.11 * frac(h * 17.0)) : (0.06 + 0.07 * frac(h * 29.0));
            float star = invstep(radius * 0.10, radius, d) * 0.85 + exp(-d * 14.0) * 0.70;
            float tw = 0.55 + 0.45 * sin(uTime * 1.8 + h * 40.0) * 0.5 + 0.45 * treble;
            float3 starCol = lerp(float3(0.88, 0.93, 1.0), float3(1.0, 0.78, 0.94), frac(h * 7.0) * 0.35);
            col += starCol * star * tw * (layer == 0 ? 0.75 : 0.48);
        }
    }

    float halfSpan = 1.0 * aspect;
    float uBar = (p.x / halfSpan) + 0.5;

    if (uBar >= 0.0 && uBar <= 1.0) {
        float numBars = 76.0;
        float barPos = uBar * numBars;
        float barId = floor(barPos);
        float barCell = abs(frac(barPos) - 0.5);

        float freqU = barId / (numBars - 1.0);
        float sVal = sampleSpec(freqU * 0.90);
        float sPeak = sampleSpecSlow(freqU * 0.90);

        float idleWave = (0.042 + 0.026 * sin(freqU * 14.0 - uTime * 2.2)) * (1.0 - sig);
        float barH = 0.032 + 0.34 * sVal + 0.08 * beat * (1.0 - freqU * 0.35) + idleWave;

        float absY = abs(p.y);
        float centerGap = smoothstep(0.002, 0.006, absY);
        float horizMask = invstep(0.22, 0.43, barCell);
        float segMask = 0.82 + 0.18 * smoothstep(-0.2, 0.5, sin(absY * 220.0));

        float body = invstep(barH - 0.004, barH + 0.006, absY) * horizMask * centerGap * segMask;
        float peakGlow = exp(-abs(absY - (0.032 + 0.34 * sPeak + idleWave)) * 50.0) * horizMask * (0.28 + 0.72 * sig);
        float halo = exp(-max(absY - barH, 0.0) * 16.0) * invstep(0.0, barH + 0.18, absY) * (0.28 + 0.65 * sVal);

        float3 pinkCore = lerp(float3(1.0, 0.12, 0.58), float3(1.0, 0.55, 0.88), clamp(sVal * 0.75 + bass * 0.25, 0.0, 1.0));
        col += pinkCore * body * (1.15 + 0.75 * sVal);
        col += float3(1.0, 0.68, 0.92) * peakGlow * 0.75;
        col += float3(0.95, 0.08, 0.54) * halo * 0.75;
    }

    col = col / (1.0 + col * 0.30);
    return float4(col, 1.0);
}
)HLSL";

// Scene 3: Top & Bottom (Mirrored vertical neon light pillars)
inline constexpr const char* kSceneTopAndBottom = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 col = float3(0.0, 0.0, 0.0);
    float absY = abs(p.y);

    float gap = 0.018;
    if (absY > gap) {
        float y = absY - gap;
        float span = 1.0 * aspect;
        float ux = (p.x / span) + 0.5;

        if (ux >= 0.0 && ux <= 1.0) {
            float numLanes = 32.0;
            float lanePos = ux * numLanes;
            float baseLane = floor(lanePos);

            for (int dl = -1; dl <= 1; ++dl) {
                float laneId = baseLane + (float)dl;
                if (laneId < 0.0 || laneId >= numLanes) continue;
                float dx = lanePos - (laneId + 0.5);

                float freqU = laneId / (numLanes - 1.0);
                float sVal = sampleSpec(clamp(freqU * 0.94, 0.01, 0.98));
                float sL = sampleSpec(clamp(freqU * 0.94 - 0.07, 0.01, 0.98));
                float sR = sampleSpec(clamp(freqU * 0.94 + 0.07, 0.01, 0.98));
                float localAvg = 0.5 * (sL + sR);

                // Emphasize standout peaks with clean dark gaps between inactive lanes
                float peak = max(0.0, sVal - localAvg * 0.62) * 2.1 + pow(max(sVal, 1e-4), 1.65) * 0.45;
                float idle = pow(max(0.0, sin(laneId * 2.1 + uTime * 1.2)), 6.0) * 0.48 * (1.0 - sig);
                float intensity = clamp(peak * sig + idle, 0.0, 1.45);

                if (intensity > 0.02) {
                    float height = 0.06 + 0.42 * intensity + 0.08 * beat * intensity;
                    float vertFade = exp(-y / max(height * 0.55, 0.03)) * invstep(height * 1.2, height * 2.2, y);
                    float coreBeam = exp(-dx * dx * 44.0) * vertFade;
                    float softHalo = exp(-dx * dx * 12.0) * exp(-y / max(height * 0.72, 0.04)) * invstep(height * 1.4, height * 2.6, y);

                    float3 pillarCol = palette(freqU * 0.85 + uTime * 0.02,
                                               float3(0.48, 0.50, 0.62),
                                               float3(0.48, 0.46, 0.46),
                                               float3(1.0, 1.0, 0.9),
                                               float3(0.20, 0.42, 0.75));

                    float3 hotCore = lerp(pillarCol, float3(1.0, 0.99, 1.0), clamp(vertFade * 0.90, 0.0, 1.0));
                    col += hotCore * coreBeam * (0.55 + 1.55 * intensity);
                    col += pillarCol * softHalo * (0.20 + 0.75 * intensity);
                }
            }
        }
    }

    col = col / (1.0 + col * 0.32);
    return float4(col, 1.0);
}
)HLSL";

// Scene 4: Ring of Fire (Volumetric turbulent blackbody fire ring)
inline constexpr const char* kSceneRingOfFire = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float r = length(uv);
    float ang = safeAtan2(uv.y, uv.x);
    float2 dir = uv / max(r, 1e-4);

    // Smooth periodic spectrum modulation around 360 degrees
    float bandU = 0.06 + 0.65 * (0.5 + 0.5 * cos(ang * 3.0 + uTime * 0.2));
    float sVal = sampleSpec(bandU);
    float uniformE = 0.50 * sVal + 0.30 * bass + 0.25 * mid;

    float ringR = 0.225 + 0.018 * bass;
    float outerReach = 0.115 + 0.135 * uniformE + 0.045 * beat + 0.025 * (1.0 - sig);
    float innerReach = 0.048 + 0.022 * bass;
    float normDist = (r >= ringR) ? (r - ringR) / max(outerReach, 0.04)
                                  : (ringR - r) / max(innerReach, 0.03);

    float fuelProfile = exp(-normDist * normDist * 1.95) * smoothstep(0.03, 0.12, r);
    float3 col = float3(0.0, 0.0, 0.0);
    if (fuelProfile > 0.015) {
        float flow = uAudioTime * 1.45 + uTime * 1.85;
        // Swirl + outward advection for realistic rising/licking flame tongues
        float2 tang = float2(-dir.y, dir.x);
        float2 fp = uv * 7.8 - dir * flow + tang * (0.35 * sin(uTime * 0.4) * r);
        float2 q = float2(fbm(fp), fbm(fp + float2(5.2, 1.3)));
        float turb = fbm(fp + 1.95 * q);

        float temp = fuelProfile * (0.42 + 1.38 * turb) * (0.80 + 0.65 * uniformE + 0.50 * beat);

        // Subtle glowing sparks drifting outward from the fire ring
        if (r > ringR && r < ringR + 0.34) {
            float2 spGrid = uv * 26.0 - dir * (flow * 1.8);
            float sparkNoise = vnoise(spGrid + q * 1.5);
            float sparkMask = smoothstep(0.84, 0.96, sparkNoise) * exp(-max(r - ringR, 0.0) * 5.0) * smoothstep(ringR, ringR + 0.05, r);
            temp += sparkMask * (0.55 + 0.85 * treble + 0.55 * beat);
        }
        col = fireBlackbody(temp);
    }
    // Warm ambient smoke/ember glow around the ring
    col += float3(0.28, 0.04, 0.00) * exp(-abs(r - ringR) * 9.0) * (0.25 + 0.45 * bass + 0.30 * beat);

    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 5: PlaneState (Swirling electropaint 5-petal helix)
inline constexpr const char* kScenePlaneState = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    uv *= 1.0 - 0.08 * beat;
    float r = length(uv);
    float3 col = float3(0.0, 0.0, 0.0);
    if (r > 0.022 && r < 0.56) {
        float ang = safeAtan2(uv.y, uv.x);
        float spiralSpin = uAudioTime * 0.32 + uTime * 0.14;
        float baseSwirl = ang + r * (2.6 + 0.8 * sin(uTime * 0.25)) - spiralSpin;
        float sVal = sampleSpec(clamp(0.10 + 0.72 * (0.5 + 0.5 * cos(5.0 * baseSwirl)), 0.02, 0.95));
        float energyBoost = 0.95 + 0.85 * mid + 0.55 * treble + 0.55 * beat;

        // 7 layered twisting electropaint silk ribbons forming the 5-lobed vortex
        for (int i = 0; i < 7; ++i) {
            float fi = (float)i;
            float tNorm = fi / 6.0;

            float swirl = baseSwirl + fi * 0.125;
            float lobe = 0.5 + 0.5 * cos(5.0 * swirl + 0.35 * sin(uAudioTime * 0.45 + fi * 0.25));
            float sqLobe = sqrt(max(lobe, 1e-4));

            float maxR = (0.28 + 0.09 * bass + 0.05 * beat) * (0.82 + 0.26 * tNorm);
            float rEdge = 0.045 + maxR * lerp(lobe, sqLobe, 0.55) * (0.80 + 0.35 * sVal * sig);

            float distEdge = abs(r - rEdge);
            float rimGlow = (0.0046 / (distEdge + 0.0040)) * smoothstep(0.025, 0.075, r);
            float ratioR = clamp(r / max(rEdge, 0.05), 0.0, 1.0);
            float silkFill = invstep(rEdge - 0.012, rEdge + 0.006, r)
                           * smoothstep(0.035, 0.095, r)
                           * (ratioR * sqrt(max(ratioR, 1e-4)));

            float3 pCol = palette(tNorm * 0.22 + uTime * 0.025 + lobe * 0.18 + 0.74,
                                  float3(0.48, 0.36, 0.62),
                                  float3(0.36, 0.32, 0.38),
                                  float3(1.0, 1.0, 1.0),
                                  float3(0.08, 0.22, 0.52));

            col += pCol * silkFill * 0.25 * energyBoost;
            col += lerp(pCol, float3(0.98, 0.92, 1.0), 0.55) * rimGlow * 0.34 * energyBoost;
        }

        // Dark vortex eye at very center
        col *= smoothstep(0.022, 0.068, r);
        col = col / (1.0 + col * 0.34);
    }
    return float4(col, 1.0);
}
)HLSL";

// Scene 6: Starburst (Volumetric cyan radial rays)
inline constexpr const char* kSceneStarburst = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float r = length(uv);
    float ang = safeAtan2(uv.y, uv.x);
    float rotA = ang + uAudioTime * 0.22 + 0.12 * sin(uTime * 0.35);

    // Multi-frequency radial beams modulated by spectrum around the circle
    float uAng = glmod(rotA, 6.2831853) / 6.2831853;
    float sAng = sampleSpec(abs(uAng * 2.0 - 1.0) * 0.92);

    float ray1 = 0.5 + 0.5 * cos(rotA * 22.0 + sin(uTime * 0.7) * 1.4);
    float ray2 = 0.5 + 0.5 * cos(rotA * 37.0 - uAudioTime * 0.9);
    float ray3 = 0.5 + 0.5 * cos(rotA * 13.0 + uTime * 0.45);

    float rays = pow(max(ray1, 1e-4), 2.4) * 0.55
               + pow(max(ray2, 1e-4), 3.2) * 0.35
               + pow(max(ray3, 1e-4), 1.8) * 0.30;

    float radialFalloff = exp(-r * (1.55 - 0.55 * bass - 0.30 * beat));
    float beamPower = (0.45 + 0.85 * sAng + 0.45 * mid + 0.50 * beat) * (0.65 + 0.35 * sig + 0.25 * (1.0 - sig));

    float coreSize = 0.014 + 0.010 * bass + 0.010 * beat;
    float centerStar = coreSize / (r + 0.008);

    float3 deepBlue = float3(0.0, 0.26, 0.46);
    float3 electricCyan = float3(0.04, 0.68, 0.98);
    float3 rayCol = lerp(deepBlue, electricCyan, clamp(rays * 0.75 + sAng * 0.4 + treble * 0.25, 0.0, 1.0));

    float3 col = float3(0.0, 0.02, 0.04);
    col += rayCol * (0.25 + rays) * radialFalloff * beamPower;
    col += float3(0.55, 0.94, 1.0) * pow(max(centerStar, 1e-4), 1.35) * (0.55 + 0.55 * beat);

    // Subtle outer vignette
    col *= invstep(0.65, 1.35, r) * 0.80 + 0.20;
    col = col / (1.0 + col * 0.35);
    return float4(col, 1.0);
}
)HLSL";

// Scene 7: LineBounce (Bouncing neon laser polyline)
inline constexpr const char* kSceneLineBounce = R"HLSL(
float segDist(float2 p, float2 a, float2 b) {
    float2 pa = p - a;
    float2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
    return length(pa - ba * h);
}

float2 bouncePt(float t, float sx, float sy, float px, float py, float aspect) {
    float x = abs(frac(t * sx + px) * 2.0 - 1.0) * 2.0 - 1.0;
    float y = abs(frac(t * sy + py) * 2.0 - 1.0) * 2.0 - 1.0;
    return float2(x * 0.49 * aspect, y * 0.48);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;

    float3 col = float3(0.0, 0.0, 0.0);
    float tNow = uAudioTime * 0.22 + uTime * 0.08;
    float sPeak = 0.45 * bass + 0.35 * mid + 0.25 * treble;
    float sBand = sampleSpec(clamp(uv.x * 0.85 + 0.05, 0.02, 0.95));

    // Draw main laser polyline + 1 smooth trailing echo (6 segments each)
    for (int echo = 0; echo < 2; ++echo) {
        float fe = (float)echo;
        float t = tNow - fe * (0.055 + 0.025 * bass);
        float fade = (echo == 0) ? 1.0 : 0.45;

        float2 prevPt = bouncePt(t, 0.71, 0.53, 0.13, 0.27, aspect);
        for (int k = 1; k <= 6; ++k) {
            float fk = (float)k;
            float sx = 0.43 + 0.19 * frac(fk * 0.371 + 0.17);
            float sy = 0.37 + 0.23 * frac(fk * 0.618 + 0.29);
            float2 curPt = bouncePt(t, sx, sy, fk * 0.17, fk * 0.31, aspect);

            float d = segDist(p, prevPt, curPt);
            if (d < 0.06) {
                float glow = (0.0036 + 0.0024 * sBand + 0.0020 * beat) / (d + 0.0026);
                float crisp = invstep(0.0010, 0.0044, d);

                float3 lineCol = lerp(float3(0.82, 0.20, 0.72), float3(1.0, 0.52, 0.94), clamp(sBand * 0.6 + sPeak * 0.4, 0.0, 1.0));
                col += lineCol * (glow * 0.52 + crisp * 0.65) * fade * (0.78 + 0.65 * mid + 0.45 * beat);
            }
            prevPt = curPt;
        }
    }

    col = col / (1.0 + col * 0.32);
    return float4(col, 1.0);
}
)HLSL";

// Scene 8: In a Spider's Web (Crisscrossing 3D neon web beams)
inline constexpr const char* kSceneSpidersWeb = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float bass = uAudio.x;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    p = rot2v(p, 0.15 * sin(uTime * 0.18) + uAudioTime * 0.04);
    float3 col = float3(0.0, 0.0, 0.0);

    for (int i = 0; i < 8; ++i) {
        float fi = (float)i;
        float seed = fi * 1.6180339;
        float angle = seed * 2.39996 + 0.12 * sin(uTime * 0.25 + fi);
        float2 dir = float2(cos(angle), sin(angle));
        float2 nrm = float2(-dir.y, dir.x);

        float offset = 0.34 * sin(fi * 2.17 + uTime * 0.12);
        float perp = dot(p, nrm) - offset;
        if (abs(perp) > 0.045) continue;
        float along = dot(p, dir);

        float bandU = clamp(fi / 7.0, 0.02, 0.96);
        float sVal = sampleSpec(bandU);

        // Perspective-like varying strand thickness + segmented LED pulse pattern
        float width = 0.0026 + 0.0040 * frac(seed * 3.7) + 0.0025 * sVal;
        float lineCore = width / (abs(perp) + width * 0.85);

        float speed = (1.6 + 1.8 * frac(seed * 5.3)) * (((uint)i % 2u == 0u) ? 1.0 : -1.0);
        float segFreq = 24.0 + 16.0 * frac(seed * 2.9);
        float sWave = 0.5 + 0.5 * sin(along * segFreq - uAudioTime * speed - fi * 3.0);
        float pulse = 0.32 + 0.68 * (sWave * sWave);
        float packet = 0.45 + 0.55 * sin(along * 4.5 + uTime * speed * 0.5 + fi);

        uint cMod = (uint)i % 3u;
        float3 strandCol = (cMod == 0u) ? float3(1.0, 0.86, 0.08)
                         : ((cMod == 1u) ? float3(0.08, 0.84, 1.0)
                                         : float3(0.18, 0.96, 0.32));

        float energy = (0.60 + 1.05 * sVal + 0.45 * beat) * (0.75 + 0.25 * sig);
        float coreBright = lineCore * sqrt(max(lineCore, 1e-4));
        col += strandCol * coreBright * pulse * packet * energy * 0.65;
        col += float3(1.0, 0.98, 0.90) * invstep(0.0010, width * 0.80, abs(perp)) * pulse * energy * 0.32;
    }

    col += col * (0.25 * treble + 0.20 * beat);
    col = col / (1.0 + col * 0.35);
    return float4(col, 1.0);
}
)HLSL";

// Scene 9: Line of Fire (Airier turbulent blackbody fire tongues)
inline constexpr const char* kSceneLineOfFire = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = float2((uv.x - 0.5) * aspect, uv.y);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float symU = abs(uv.x * 2.0 - 1.0);
    float sVal = 0.60 * sampleSpec(clamp(symU * 0.92, 0.02, 0.96))
               + 0.40 * sampleSpec(clamp(uv.x * 0.92, 0.02, 0.96));
    float flameH = 0.24 + 0.42 * sVal + 0.12 * bass + 0.12 * beat + 0.06 * (1.0 - sig);
    float vertProfile = exp(-pow(max(p.y / max(flameH, 0.05), 1e-4), 1.30) * 1.90);

    float3 col = float3(0.0, 0.0, 0.0);
    if (vertProfile > 0.012) {
        float flow = uAudioTime * 2.0 + uTime * 2.5;
        float2 fp = float2(p.x * 5.6, p.y * 5.0 - flow);
        float2 q = float2(fbm(fp), fbm(fp + float2(4.1, 8.3)));
        float turb = fbm(fp + 2.1 * q);

        float flameWisp = smoothstep(0.34, 0.80, turb);
        float baseBed = exp(-p.y * 28.0) * (0.30 + 0.32 * bass + 0.22 * beat) * (0.45 + 0.55 * turb);
        float temp = vertProfile * flameWisp * (1.30 + 0.90 * sVal + 0.55 * beat) + baseBed;

        if (p.y > 0.04 && p.y < 0.85) {
            float2 ep = float2(p.x * 22.0, p.y * 22.0 - flow * 2.4) + q * 1.6;
            float sparkN = vnoise(ep);
            float sparks = smoothstep(0.86, 0.97, sparkN) * exp(-p.y * 1.8) * smoothstep(0.05, 0.18, p.y);
            temp += sparks * (0.55 + 0.85 * treble + 0.50 * beat);
        }

        col = fireBlackbody(temp);
    }
    col += float3(0.14, 0.02, 0.00) * exp(-p.y * 4.2) * (0.22 + 0.38 * mid + 0.25 * bass);
    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 10: Trinity (Swirling 3-lobed pink/magenta electropaint trefoil)
inline constexpr const char* kSceneTrinity = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    uv *= 1.0 - 0.08 * beat;
    float r = length(uv);
    float3 col = float3(0.0, 0.0, 0.0);
    if (r < 0.55) {
        float ang = safeAtan2(uv.y, uv.x);
        float spin = uAudioTime * 0.28 + uTime * 0.15;
        float baseSwirl = ang + r * (1.8 + 0.6 * cos(uTime * 0.3)) - spin;
        float sVal = sampleSpec(clamp(0.06 + 0.80 * (0.5 + 0.5 * cos(3.0 * baseSwirl)), 0.02, 0.96));
        float boost = 0.88 + 0.78 * mid + 0.48 * treble + 0.45 * beat;

        for (int i = 0; i < 6; ++i) {
            float fi = (float)i;
            float tNorm = fi / 5.0;

            float swirl = baseSwirl + fi * 0.21;
            float lobe = 0.5 + 0.5 * cos(3.0 * swirl + 0.4 * sin(uAudioTime * 0.4 + fi * 0.3));
            float sqLobe = sqrt(max(lobe, 1e-4));

            float rTarget = 0.09 + (0.24 + 0.09 * bass + 0.06 * beat) * lerp(lobe, sqLobe, 0.35) * (0.82 + 0.32 * sVal * sig);
            float dEdge = abs(r - rTarget);

            float rim = 0.0056 / (dEdge + 0.0048);
            float ratioR = clamp(r / max(rTarget, 0.05), 0.0, 1.0);
            float fill = invstep(rTarget - 0.014, rTarget + 0.008, r)
                       * smoothstep(0.03, 0.09, r)
                       * (0.35 + 0.65 * ratioR * sqrt(max(ratioR, 1e-4)));

            float3 tCol = palette(tNorm * 0.16 + uTime * 0.02 + lobe * 0.12 + 0.80,
                                  float3(0.62, 0.38, 0.66),
                                  float3(0.32, 0.24, 0.30),
                                  float3(1.0, 1.0, 1.0),
                                  float3(0.05, 0.18, 0.48));

            col += tCol * fill * 0.24 * boost;
            col += lerp(tCol, float3(0.98, 0.90, 1.0), 0.60) * rim * 0.32 * boost;
        }
    }

    // Soft pastel center triangle aura
    col += float3(0.24, 0.18, 0.36) * exp(-r * 6.0) * (0.45 + 0.65 * bass);
    col = col / (1.0 + col * 0.34);
    return float4(col, 1.0);
}
)HLSL";

// Scene 11: Ribbon Dance (Interlocking radial spiky rainbow crown)
inline constexpr const char* kSceneRibbonDance = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    uv *= 1.0 - 0.08 * beat;
    float r = length(uv);
    float ang = safeAtan2(uv.y, uv.x);

    float3 col = float3(0.0, 0.0, 0.0);

    // Symmetrical interlocking jagged spirograph ribbons around a dark center circle
    float innerVoid = 0.15 + 0.025 * bass;

    // Vertical rainbow gradient: lime/green top -> white/cyan middle -> lavender/violet bottom
    float yNorm = clamp(uv.y * 1.35 + 0.5, 0.0, 1.0);
    float3 crownCol = lerp(
        lerp(float3(0.75, 0.48, 0.98), float3(0.88, 0.96, 1.0), smoothstep(0.15, 0.52, yNorm)),
        float3(0.55, 0.98, 0.32),
        smoothstep(0.48, 0.88, yNorm)
    );

    for (int i = 0; i < 6; ++i) {
        float fi = (float)i;
        float dirSign = ((uint)i % 2u == 0u) ? 1.0 : -1.0;
        float petals = 14.0 + 4.0 * floor(fi * 0.5);
        float phase = (uAudioTime * 0.65 + uTime * 0.25) * dirSign + fi * 0.85;

        // Sharp spiky triangle wave around the circle
        float raw = frac((ang / 6.2831853) * petals + phase * 0.15);
        float spike = 1.0 - abs(raw * 2.0 - 1.0);

        float bandU = clamp(abs(ang) / 3.1415926 * 0.90 + fi * 0.04, 0.02, 0.96);
        float sVal = sampleSpec(bandU);

        float reach = (0.14 + 0.03 * fi) * (0.72 + 0.65 * sVal * sig + 0.30 * beat + 0.20 * (1.0 - sig));
        float rCurve = innerVoid + spike * reach;

        float d = abs(r - rCurve);
        float lineGlow = (0.0024 / (d + 0.0022)) * (0.65 + 0.75 * mid + 0.45 * treble + 0.45 * beat);
        float crisp = invstep(0.0010, 0.0042, d);

        float3 tint = lerp(crownCol, float3(1.0, 0.98, 1.0), 0.25 * (1.0 - fi / 5.0));
        col += tint * (lineGlow * 0.45 + crisp * 0.55) * 0.65;
    }

    // Clean dark center circle
    col *= smoothstep(innerVoid - 0.008, innerVoid + 0.010, r);
    col = col / (1.0 + col * 0.32);
    return float4(col, 1.0);
}
)HLSL";

// Scene 12: Particle Star (6-arm cyan particle turbine)
inline constexpr const char* kSceneParticleStar = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    uv *= 1.0 - 0.08 * beat;
    uv = rot2v(uv, uAudioTime * 0.22 + 0.08 * sin(uTime * 0.3));

    float r = length(uv);
    float ang = safeAtan2(uv.y, uv.x);
    float numArms = 6.0;
    float sector = 6.2831853 / numArms;

    float3 col = float3(0.0, 0.0, 0.0);

    float swirl = ang - r * 3.8 - uAudioTime * 0.65;
    float coreLobe = 0.5 + 0.5 * cos(numArms * swirl);
    float coreRingR = 0.125 + 0.025 * bass;
    float coreRing = exp(-pow((r - coreRingR) / 0.022, 2.0)) * (0.35 + 0.85 * pow(max(coreLobe, 1e-4), 2.5));
    col += float3(0.45, 0.90, 1.0) * coreRing * (0.95 + 0.75 * beat);

    float armId = floor((ang + 3.14159265) / sector);
    float localAng = glmod(ang + 3.14159265, sector) - sector * 0.5;
    float2 sp = float2(cos(localAng), sin(localAng)) * r;

    float bandU = clamp(frac(armId * 0.17) * 0.85 + 0.05, 0.02, 0.95);
    float sVal = sampleSpec(bandU);

    float coneHalf = 0.022 + 0.18 * max(sp.x - 0.08, 0.0);
    float inCone = exp(-pow(sp.y / max(coneHalf, 0.02), 2.0) * 2.2) * smoothstep(0.09, 0.16, sp.x);

    float flow = uAudioTime * 2.2 + uTime * 1.4;
    float2 gp = float2(sp.x * 46.0 - flow, sp.y * 48.0);
    float2 gid = floor(gp);
    float2 gf = frac(gp) - 0.5;
    float h = hash21(gid + armId * 31.0);
    if (h > 0.36) {
        float2 jit = float2(hash21(gid + 11.1), hash21(gid + 23.7)) - 0.5;
        float d = length(gf - jit * 0.45);
        float pt = invstep(0.04, 0.34, d) + exp(-d * 9.0) * 0.65;
        float radFade = exp(-max(sp.x - 0.14, 0.0) * (3.2 - 1.1 * sVal - 0.6 * beat));
        float3 iceCol = lerp(float3(0.08, 0.65, 1.0), float3(0.78, 0.96, 1.0), frac(h * 13.0) * 0.6 + 0.3 * treble);
        col += iceCol * pt * inCone * radFade * (0.65 + 1.05 * sVal + 0.45 * mid + 0.40 * sig);
    }

    col += float3(0.05, 0.35, 0.65) * inCone * exp(-sp.x * 3.8) * (0.30 + 0.65 * sVal);
    col *= smoothstep(0.035, 0.085, r);
    col = col / (1.0 + col * 0.32);
    return float4(col, 1.0);
}
)HLSL";

// Scene 13: Information Flow (Digital data stream matrix)
inline constexpr const char* kSceneInfoFlow = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 col = float3(0.006, 0.008, 0.010);

    float2 gScale = float2(24.0, 20.0);
    float2 gp = p * gScale;
    float colId = floor(gp.x);
    float rowId = floor(gp.y);

    float colSeed = hash21(float2(colId, 7.13));
    float vSpeed = (1.2 + 2.6 * colSeed) * (glmod(colId, 2.0) < 0.5 ? 1.0 : -1.0);
    float vPos = gp.y + (uAudioTime * 1.4 + uTime * 0.9) * vSpeed + colSeed * 40.0;
    float vCell = floor(vPos);
    float2 vf = float2(frac(gp.x) - 0.5, frac(vPos) - 0.5);

    float bandU = clamp(frac(colId * 0.07 + 0.1), 0.02, 0.96);
    float sVal = sampleSpec(bandU);

    float h = hash21(float2(colId, vCell));
    float activeThresh = 0.58 - 0.20 * sVal - 0.10 * beat;
    if (h > activeThresh) {
        float d = length(vf * float2(1.4, 1.0));
        float dotGlow = invstep(0.05, 0.35, d) * 0.7 + exp(-d * 7.5) * 0.85;
        float isRed = (hash21(float2(colId * 3.1, vCell * 2.7)) > (0.91 - 0.05 * beat)) ? 1.0 : 0.0;
        float3 nodeCol = lerp(float3(0.78, 0.90, 0.92), float3(1.0, 0.12, 0.16), isRed);
        col += nodeCol * dotGlow * (0.45 + 0.85 * sVal + 0.45 * treble + 0.35 * sig);
    }

    float rowSeed = hash21(float2(19.7, rowId));
    float hSpeed = (1.4 + 2.2 * rowSeed) * (glmod(rowId, 2.0) < 0.5 ? 1.0 : -1.0);
    float hPos = gp.x + (uAudioTime * 1.2 + uTime * 0.8) * hSpeed + rowSeed * 35.0;
    float hCell = floor(hPos);
    float2 hf = float2(frac(hPos) - 0.5, frac(gp.y) - 0.5);
    float hh = hash21(float2(hCell, rowId * 5.3));
    if (hh > (0.64 - 0.18 * mid)) {
        float d2 = length(hf * float2(1.0, 1.4));
        float bitGlow = invstep(0.05, 0.32, d2) * 0.55 + exp(-d2 * 8.5) * 0.70;
        col += float3(0.68, 0.82, 0.86) * bitGlow * (0.38 + 0.72 * mid + 0.40 * beat);
    }

    float gridLine = exp(-min(abs(frac(gp.x) - 0.5), abs(frac(gp.y) - 0.5)) * 28.0);
    col += float3(0.04, 0.06, 0.07) * gridLine * (0.35 + 0.65 * bass);

    col = col / (1.0 + col * 0.32);
    return float4(col, 1.0);
}
)HLSL";

// Scene 14: Beyond the Stars (Sweeping green-to-blue harmonic light harp)
inline constexpr const char* kSceneBeyondStars = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 col = float3(0.0, 0.0, 0.0);

    float3 harpCol = lerp(
        lerp(float3(0.22, 0.96, 0.36), float3(0.08, 0.82, 0.88), smoothstep(0.05, 0.55, uv.x)),
        float3(0.20, 0.44, 1.0),
        smoothstep(0.50, 0.95, uv.x)
    );

    float numStrands = 44.0;
    float xGrid = uv.x * numStrands;
    float baseS = floor(xGrid);

    for (int ds = -1; ds <= 1; ++ds) {
        float sid = baseS + (float)ds;
        if (sid < 0.0 || sid >= numStrands) continue;
        float u0 = sid / (numStrands - 1.0);
        float dx = (uv.x - u0) * aspect;

        float sVal = sampleSpec(clamp(u0 * 0.94, 0.02, 0.96));
        float wVal = sampleWave(u0);

        float t = uAudioTime * 0.85 + uTime * 0.45;
        float yTop = 0.36 + 0.14 * sin(u0 * 9.0 + t) + 0.12 * sVal + 0.06 * beat;
        float yBot = -0.34 + 0.13 * cos(u0 * 7.0 - t * 0.8) + 0.10 * wVal * sig - 0.08 * bass;
        float tilt = 0.12 * sin(u0 * 11.0 + t * 1.1) * (0.4 + 0.8 * mid);

        float tY = clamp((p.y - yBot) / max(yTop - yBot, 0.05), 0.0, 1.0);
        float xStrand = (tY - 0.5) * tilt;
        float dLine = abs(dx - xStrand);

        float inY = smoothstep(yBot - 0.05, yBot + 0.04, p.y) * invstep(yTop - 0.04, yTop + 0.05, p.y);
        float crest = exp(-abs(p.y - lerp(yBot, yTop, 0.5 + 0.35 * sin(u0 * 6.0 - t))) * 8.0);

        float lineGlow = (0.0022 / (dLine + 0.0020)) * inY;
        col += harpCol * lineGlow * (0.28 + 0.72 * crest + 0.55 * sVal + 0.35 * treble) * 0.55;
    }

    col = col / (1.0 + col * 0.34);
    return float4(col, 1.0);
}
)HLSL";

// Scene 15: Turn Table (Twin tilted green glowing vinyl discs)
inline constexpr const char* kSceneTurnTable = R"HLSL(
float3 drawVinylDisc(float2 p, float2 center, float2 squash, float tiltAng, float spin,
                     float bass, float mid, float treble, float beat, float specA, float specB) {
    float2 q = rot2v(p - center, tiltAng) * squash;
    float r = length(q);
    float ang = safeAtan2(q.y, q.x);

    float outerR = 0.235 + 0.015 * beat;
    float innerHole = 0.018;
    float inDisc = smoothstep(innerHole, innerHole + 0.008, r) * invstep(outerR - 0.006, outerR + 0.008, r);

    float grooves = 0.55 + 0.45 * sin(r * 220.0);
    float mainRing1 = exp(-pow((r - (0.145 + 0.01 * bass)) / 0.018, 2.0));
    float mainRing2 = exp(-pow((r - (0.075 + 0.01 * mid)) / 0.014, 2.0));
    float rimGlow = 0.0035 / (abs(r - outerR) + 0.0035);

    float sweep = 0.45 + 0.55 * pow(max(0.5 + 0.5 * cos(ang * 2.0 - spin), 1e-4), 2.5);
    float bandRing = sampleSpec(clamp(r / outerR, 0.02, 0.96));

    float3 greenNeon = lerp(float3(0.08, 0.85, 0.38), float3(0.52, 1.0, 0.68), clamp(mainRing1 * 0.6 + treble * 0.3, 0.0, 1.0));
    float3 c = greenNeon * inDisc * (0.28 + 0.55 * grooves * sweep + 0.65 * mainRing1 + 0.45 * mainRing2 + 0.55 * bandRing);
    c += greenNeon * rimGlow * (0.35 + 0.55 * specA) * 0.35;
    c += float3(0.35, 1.0, 0.55) * exp(-abs(r - innerHole) * 140.0) * (0.4 + 0.6 * specB);
    return c;
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;

    float3 col = float3(0.0, 0.0, 0.0);
    float spin = uAudioTime * 2.2 + uTime * 1.4;
    float tilt = 0.12 * sin(uTime * 0.35);

    col += drawVinylDisc(p, float2(-0.14, 0.06), float2(1.18, 0.92), -0.30 + tilt, spin, bass, mid, treble, beat, bass, mid);
    col += drawVinylDisc(p, float2( 0.19, 0.01), float2(2.15, 0.92), -0.18 + tilt, -spin * 0.85, bass, mid, treble, beat, mid, treble);

    float2 armA = float2(-0.20, -0.16);
    float2 armB = float2( 0.12, -0.24);
    float2 pa = p - armA, ba = armB - armA;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    float dArm = length(pa - ba * h);
    col += float3(0.32, 0.95, 0.55) * (0.0022 / (dArm + 0.0020)) * (0.55 + 0.65 * beat);

    col = col / (1.0 + col * 0.30);
    return float4(col, 1.0);
}
)HLSL";

// Scene 16: Disco Ball (Golden ray-traced mirror sphere + god rays)
inline constexpr const char* kSceneDiscoBall = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;

    float r = length(uv);
    float ang = safeAtan2(uv.y, uv.x);

    float rayRot = ang + uAudioTime * 0.25 + uTime * 0.12;
    float beams = pow(max(0.5 + 0.5 * cos(rayRot * 14.0 + sin(uTime * 0.5)), 1e-4), 2.5) * 0.6
                + pow(max(0.5 + 0.5 * cos(rayRot * 23.0 - uAudioTime * 0.6), 1e-4), 3.0) * 0.4;
    float rayFalloff = exp(-r * (1.6 - 0.45 * bass));

    float3 warmGold = float3(0.95, 0.64, 0.20);
    float3 deepAmber = float3(0.45, 0.24, 0.08);
    float3 col = lerp(deepAmber * 0.35, warmGold, beams) * rayFalloff * (0.45 + 0.65 * mid + 0.45 * beat);

    float ballR = 0.24 + 0.014 * beat;
    if (r < ballR) {
        float2 q = uv / ballR;
        float z = sqrt(max(1.0 - dot(q, q), 0.0));
        float3 n = float3(q.x, q.y, z);

        float phi = safeAtan2(n.z, n.x) + uAudioTime * 0.35 + uTime * 0.25;
        float theta = acos(clamp(n.y, -1.0, 1.0));
        float2 tileUv = float2(phi * 9.0 / 3.14159, theta * 14.0 / 3.14159);
        float2 tid = floor(tileUv);
        float2 tf = frac(tileUv) - 0.5;

        float tileSeed = hash21(tid);
        float tileEdge = invstep(0.40, 0.48, max(abs(tf.x), abs(tf.y)));
        float3 facetN = normalize(n + float3((tileSeed - 0.5) * 0.22, (frac(tileSeed * 7.3) - 0.5) * 0.22, 0.0));

        float3 lightDir = normalize(float3(0.15 * sin(uTime * 0.7), 0.35, 0.85));
        float diff = max(dot(facetN, lightDir), 0.0);
        float spec = pow(max(diff, 1e-4), 18.0 + 10.0 * tileSeed);

        float glint = (tileSeed > (0.68 - 0.20 * treble - 0.15 * beat)) ? (0.5 + 0.5 * sin(uTime * 6.0 + tileSeed * 30.0)) : 0.0;
        float3 mirrorCol = lerp(float3(0.22, 0.16, 0.10), float3(1.0, 0.86, 0.48), diff * 0.75) * tileEdge;
        mirrorCol += float3(1.0, 0.96, 0.78) * (spec * 1.4 + glint * (0.45 + 0.75 * treble));

        float fresnel = pow(1.0 - z, 2.5);
        mirrorCol += float3(1.0, 0.78, 0.36) * fresnel * 0.55;

        float edgeAA = invstep(ballR - 0.004, ballR, r);
        col = lerp(col, mirrorCol, edgeAA);
    }

    col += float3(1.0, 0.85, 0.45) * exp(-length(uv - float2(0.0, 0.06)) * 8.0) * (0.28 + 0.45 * beat);
    col = col / (1.0 + col * 0.35);
    return float4(col, 1.0);
}
)HLSL";

// Scene 17: Block Spectrum (Bottom-edge green LED block equalizer)
inline constexpr const char* kSceneBlockSpectrum = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 col = float3(0.0, 0.0, 0.0);

    float cols = 64.0;
    float rows = 36.0;
    float2 gp = float2(uv.x * cols, uv.y * rows);
    float colId = floor(gp.x);
    float rowId = floor(gp.y);
    float2 cf = abs(frac(gp) - 0.5);

    float blockMask = invstep(0.32, 0.44, cf.x) * invstep(0.28, 0.42, cf.y);

    float freqU = colId / (cols - 1.0);
    float sVal = sampleSpec(clamp(freqU * 0.82, 0.01, 0.96));
    float sSlow = sampleSpecSlow(clamp(freqU * 0.82, 0.01, 0.96));

    float idleWave = (0.12 + 0.08 * sin(freqU * 10.0 - uTime * 2.0)) * (1.0 - sig);
    float hInst = clamp(0.08 + 0.68 * sVal + 0.10 * beat * (1.0 - freqU * 0.4) + idleWave, 0.0, 0.94);
    float hPeak = clamp(0.08 + 0.72 * sSlow + 0.10 * beat * (1.0 - freqU * 0.4) + idleWave, 0.0, 0.97);

    float cellY = (rowId + 0.5) / rows;

    if (cellY < hInst) {
        float tRow = cellY / max(hInst, 0.05);
        float3 greenCol = lerp(float3(0.05, 0.92, 0.14), float3(0.68, 1.0, 0.12), pow(max(tRow, 1e-4), 1.4));
        col = greenCol * blockMask * (0.95 + 0.45 * sVal);
    } else if (cellY < hPeak) {
        float fade = 1.0 - (cellY - hInst) / max(hPeak - hInst, 0.02);
        float3 trailCol = lerp(float3(0.22, 0.28, 0.04), float3(0.45, 0.62, 0.06), fade);
        col = trailCol * blockMask * (0.35 + 0.55 * fade);
    }

    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 18: Color Blocks (Multicolor rainbow LED block spectrum + peak caps)
inline constexpr const char* kSceneColorBlocks = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 col = float3(0.0, 0.0, 0.0);

    float cols = 64.0;
    float rows = 36.0;
    float2 gp = float2(uv.x * cols, uv.y * rows);
    float colId = floor(gp.x);
    float rowId = floor(gp.y);
    float2 cf = abs(frac(gp) - 0.5);

    float blockMask = invstep(0.32, 0.44, cf.x) * invstep(0.28, 0.42, cf.y);

    float freqU = colId / (cols - 1.0);
    float sVal = sampleSpec(clamp(freqU * 0.82, 0.01, 0.96));
    float sSlow = sampleSpecSlow(clamp(freqU * 0.82, 0.01, 0.96));

    float idleWave = (0.12 + 0.08 * sin(freqU * 10.0 - uTime * 2.0)) * (1.0 - sig);
    float hInst = clamp(0.08 + 0.70 * sVal + 0.10 * beat * (1.0 - freqU * 0.4) + idleWave, 0.0, 0.94);
    float hPeak = clamp(0.08 + 0.74 * sSlow + 0.10 * beat * (1.0 - freqU * 0.4) + idleWave, 0.0, 0.97);

    float cellY = (rowId + 0.5) / rows;
    float rowStep = 1.0 / rows;

    // Vibrant rainbow spectrum across columns + slight slow hue drift
    float3 rainCol = palette(freqU * 0.88 + uTime * 0.03,
                             float3(0.55, 0.52, 0.55),
                             float3(0.45, 0.45, 0.45),
                             float3(1.0, 1.0, 1.0),
                             float3(0.00, 0.33, 0.67));

    if (cellY < hInst) {
        float tRow = cellY / max(hInst, 0.05);
        float3 lit = lerp(rainCol * 0.85, lerp(rainCol, float3(1.0, 0.98, 1.0), 0.32), pow(max(tRow, 1e-4), 1.5));
        col = lit * blockMask * (0.95 + 0.50 * sVal);
    } else if (abs(cellY - hPeak) < rowStep * 0.65 && hPeak > hInst + rowStep * 0.5) {
        // Crisp floating peak-hold LED block
        col = lerp(rainCol, float3(1.0, 1.0, 1.0), 0.55) * blockMask * (0.55 + 0.45 * sig);
    } else if (cellY < hPeak) {
        float fade = 1.0 - (cellY - hInst) / max(hPeak - hInst, 0.02);
        col = rainCol * blockMask * 0.25 * fade;
    }

    col = col / (1.0 + col * 0.24);
    return float4(col, 1.0);
}
)HLSL";

// Scene 19: Nebula Tunnel
inline constexpr const char* kSceneNebulaTunnel = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    uv *= 1.0 - 0.14 * beat;
    uv += 0.055 * float2(sin(uTime * 0.43), cos(uTime * 0.37)) * (0.35 + 0.65 * sig);

    float r = length(uv);
    float ang = safeAtan2(uv.y, uv.x);
    float symAng = abs(glmod(ang + 3.1415926, 1.0471975) - 0.5235987) / 0.5235987;

    float invR = 1.0 / (r + 0.06);
    float z = invR * 0.65 + uAudioTime * 0.85;
    float twist = ang + 0.35 * sin(z * 0.35 - uTime * 0.4) + 0.15 * bass * invR * 0.25;

    float specAng = sampleSpec(symAng * 0.85);
    float specRing = sampleSpec(frac(z * 0.12));
    float specSlow = sampleSpecSlow(symAng * 0.85);

    float ringWave = sin(z * 4.0 + specAng * 3.5);
    float rings = smoothstep(0.55, 0.98, ringWave) * (0.35 + 1.1 * specRing);
    float spokes = pow(max(abs(cos(twist * 6.0)), 1e-6), 8.0) * (0.2 + 1.2 * specAng);

    float coreRadius = 0.20 + 0.14 * bass + 0.08 * beat;
    float coreGlow = 0.018 / (abs(r - coreRadius * (0.85 + 0.35 * specSlow)) + 0.014);
    float centerBloom = exp(-r * (3.2 - 1.2 * bass)) * (0.45 + 0.9 * beat);

    float hueShift = uTime * 0.03 + uMeta.y * 0.35;
    float3 colA = palette(z * 0.08 + hueShift,
                          float3(0.45, 0.45, 0.55),
                          float3(0.45, 0.42, 0.48),
                          float3(1.0, 1.0, 1.0),
                          float3(0.00, 0.33, 0.67));
    float3 colB = palette(symAng * 0.5 + hueShift + 0.25,
                          float3(0.5, 0.5, 0.5),
                          float3(0.5, 0.5, 0.5),
                          float3(1.0, 0.7, 0.4),
                          float3(0.00, 0.15, 0.35));

    float3 col = float3(0.014, 0.017, 0.030);
    col += colA * rings * 0.55;
    col += colB * spokes * 0.45;
    col += lerp(colA, float3(0.85, 0.95, 1.0), 0.35) * coreGlow * 0.28;
    col += colB * centerBloom * 0.55;

    float2 starUv = float2(ang / 6.2831853 * 12.0, frac(z * 0.25) * 12.0);
    float2 sid = floor(starUv);
    float2 sf = frac(starUv) - 0.5;
    float rnd = hash21(sid);
    if (rnd > 0.86) {
        float d = length(sf);
        float twinkle = 0.4 + 0.6 * treble + 0.4 * sin(uTime * 3.0 + rnd * 40.0);
        col += float3(0.7, 0.85, 1.0) * invstep(0.0, 0.18, d) * twinkle * 0.5;
    }

    col *= smoothstep(0.01, 0.12, r) * 0.85 + 0.15;
    col *= 1.0 - 0.20 * dot(uv, uv);
    col = col / (1.0 + col * 0.55);
    return float4(pow(max(col, float3(1e-6, 1e-6, 1e-6)), float3(0.92, 0.92, 0.92)), 1.0);
}
)HLSL";

// Scene 14: Plasma Ribbon
inline constexpr const char* kScenePlasmaRibbon = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 col = float3(0.012, 0.014, 0.025);
    col += float3(0.05, 0.03, 0.10) * exp(-length(p) * 1.8) * (0.5 + 0.8 * bass);

    float sp = sampleSpec(uv.x * 0.85);
    float wBase = sampleWave(uv.x);
    for (int i = 0; i < 4; ++i) {
        float fi = (float)i;
        float phase = uAudioTime * (0.55 + fi * 0.22) + fi * 1.4;
        float w = wBase * cos(fi * 0.35 + p.x * 0.8) + 0.12 * sin(p.x * 4.0 + phase);
        float yOff = 0.06 * sin(p.x * (2.6 + fi * 0.8) + phase) * (0.4 + 0.9 * mid)
                   + w * (0.16 + 0.10 * bass) * (1.0 - fi * 0.14)
                   + 0.025 * sin(p.x * 8.0 - uTime * 2.0 + fi) * (0.3 + sp);

        float dist = abs(p.y - yOff);
        float thickness = 0.0040 + 0.0030 * beat;
        float glow = thickness / (dist + thickness);
        glow = glow * sqrt(max(glow, 1e-4));

        float3 rCol = palette(fi * 0.22 + uTime * 0.05 + uv.x * 0.25,
                              float3(0.50, 0.50, 0.58),
                              float3(0.45, 0.42, 0.45),
                              float3(1.0, 1.0, 1.0),
                              float3(0.00, 0.28, 0.62));
        col += rCol * glow * (0.72 + 0.65 * sig) * (1.0 - fi * 0.10);
    }

    float r = length(p);
    float ang = safeAtan2(p.y, p.x);
    float uAng = abs(ang) / 3.1415926;
    float sRad = sampleSpec(uAng * 0.92);
    float wRad = sampleWave(frac(uAng + uTime * 0.05));
    float ringR = 0.26 + 0.07 * bass + 0.08 * sRad + 0.03 * wRad * sig;
    float ringGlow = 0.0065 / (abs(r - ringR) + 0.0055);
    float3 ringCol = palette(uAng * 0.5 + uTime * 0.08,
                             float3(0.55, 0.60, 0.70),
                             float3(0.45, 0.40, 0.40),
                             float3(1.0, 1.0, 1.0),
                             float3(0.10, 0.35, 0.65));
    col += ringCol * pow(max(ringGlow, 1e-6), 1.25) * (0.65 + 0.85 * treble + 0.55 * beat);

    col *= 1.0 - 0.18 * dot(p, p);
    col = col / (1.0 + col * 0.50);
    return float4(col, 1.0);
}
)HLSL";

// Scene 8: Kaleido Mandala
inline constexpr const char* kSceneKaleidoMandala = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / min(uRes.x, uRes.y);
    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;

    uv = rot2v(uv, uAudioTime * 0.18 + 0.08 * sin(uTime * 0.3));
    float baseR = length(uv);
    uv *= 1.0 - 0.12 * beat;

    float2 p = uv;
    float3 acc = float3(0.0, 0.0, 0.0);
    float kSym = 6.0;

    for (int i = 0; i < 4; ++i) {
        float fi = (float)i;
        float a = safeAtan2(p.y, p.x);
        float r = length(p);
        float sector = 6.2831853 / kSym;
        a = abs(glmod(a + sector * 0.5, sector) - sector * 0.5);
        p = float2(cos(a), sin(a)) * r;

        p = frac(p * (1.42 + 0.12 * bass) + 0.5) - 0.5;
        p = rot2v(p, 0.35 * sin(uAudioTime * 0.4 + fi) + 0.25 * mid);

        float d = abs(length(p) - 0.24 - 0.10 * sampleSpec(fi * 0.22 + 0.08));
        d = sin(d * 10.0 - uAudioTime * 1.8) / 10.0;
        d = abs(d);
        float glow = pow(max(0.016 / (d + 0.012), 1e-6), 1.25);

        float3 c = palette(baseR * 0.65 + fi * 0.22 + uTime * 0.04,
                           float3(0.50, 0.48, 0.58),
                           float3(0.45, 0.42, 0.45),
                           float3(1.0, 1.0, 1.0),
                           float3(0.05, 0.30, 0.60));
        acc += c * glow * (0.42 + 0.55 * (i == 0 ? bass : (i == 1 ? mid : treble)));
    }

    float3 col = float3(0.014, 0.014, 0.026) + acc * 0.62;
    col *= 1.0 - 0.24 * dot(uv, uv);
    col = col / (1.0 + col * 0.60);
    return float4(col, 1.0);
}
)HLSL";

// Scene 22: Aurora Drift
inline constexpr const char* kSceneAuroraDrift = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 p = (uv - 0.5) * float2(aspect, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 col = lerp(float3(0.008, 0.012, 0.026), float3(0.018, 0.024, 0.052), clamp(1.0 - uv.y, 0.0, 1.0));

    float2 sg = p * 30.0 + float2(uTime * 0.03, 0.0);
    float2 sid = floor(sg);
    float2 sf = frac(sg) - 0.5;
    float h = hash21(sid);
    if (h > 0.935) {
        float tw = 0.35 + 0.65 * (0.5 + 0.5 * sin(uTime * 1.6 + h * 40.0)) + 0.45 * treble;
        col += float3(0.75, 0.88, 1.0) * invstep(0.0, 0.14, length(sf)) * tw * 0.55;
    }

    float wBase = sampleWave(uv.x) * 0.035 * sig;
    for (int i = 0; i < 4; ++i) {
        float fi = (float)i;
        float t = uTime * (0.14 + fi * 0.04) + uAudioTime * 0.12;
        float sp = sampleSpec(clamp(uv.x * 0.7 + fi * 0.08, 0.02, 0.95));

        float curve = 0.14 * sin(p.x * (1.8 + fi * 0.5) + t + fi * 1.7)
                    + 0.06 * cos(p.x * 3.7 - t * 1.3)
                    + (fi - 1.5) * 0.11 + wBase;
        float dy = p.y - curve;
        float curtain = exp(-abs(dy) * (6.5 - 2.0 * bass)) * smoothstep(-0.35, 0.25, dy);
        float shimmer = 0.65 + 0.35 * sin(p.x * 14.0 + uTime * 0.9 + fi * 2.0);

        float3 aCol = palette(fi * 0.24 + p.x * 0.15 + uTime * 0.02,
                              float3(0.28, 0.52, 0.58),
                              float3(0.28, 0.35, 0.42),
                              float3(1.0, 1.0, 1.0),
                              float3(0.15, 0.35, 0.55));
        col += aCol * curtain * shimmer * (0.45 + 0.85 * sp + 0.30 * mid + 0.25 * beat);
    }

    col += float3(0.09, 0.19, 0.30) * exp(-abs(uv.y - 0.12) * 4.5) * (0.45 + 0.60 * bass);
    col = col / (1.0 + col * 0.40);
    return float4(col, 1.0);
}
)HLSL";

// Scene 23: Basic Visualizer (Shadertoy lsdGR8 by chronos)
inline constexpr const char* kSceneBasicVisualizer = R"HLSL(
float3 B2_spline(float3 x) {
    float3 t = 3.0 * x;
    float3 b0 = step(0.0, t)       * step(0.0, 1.0 - t);
    float3 b1 = step(0.0, t - 1.0) * step(0.0, 2.0 - t);
    float3 b2 = step(0.0, t - 2.0) * step(0.0, 3.0 - t);
    float3 t2 = t * t;
    float3 tm3 = 3.0 - t;
    return 0.5 * (b0 * t2 + b1 * (-2.0 * t2 + 6.0 * t - 3.0) + b2 * (tm3 * tm3));
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 centered = 2.0 * uv - 1.0;
    centered.x *= aspect;

    float bass = uAudio.x;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float dist2 = dot(centered, centered);
    float clamped_dist = smoothstep(0.0, 1.0, dist2);
    float arclength = abs(safeAtan2(centered.y, centered.x) / 6.2831853) + 0.01;

    float t = uTime / 100.0;
    float polychrome = 0.5 * (1.0 + sin(t * 10.0));
    float3 spline_args = frac(polychrome * uv.x - t + float3(0.0, -1.0 / 3.0, -2.0 / 3.0));
    float3 spline = B2_spline(spline_args);

    float f = abs(centered.y);
    float3 base_color = float3(1.0, 1.0, 1.0) - f * spline;
    float3 bc = max(base_color, 1e-4);
    float3 flame_color = bc * bc * bc;
    float3 disc_color  = 0.24 * base_color;
    float3 wave_color  = 0.16 * base_color;
    float3 flash_color = 0.08 * base_color;

    float sample1 = sampleSpec(clamp(abs(uv.x - 0.5) + 0.01, 0.01, 0.98)) * (0.78 + 0.42 * sig + 0.25 * beat)
                  + 0.12 * (0.5 + 0.5 * sin(abs(uv.x - 0.5) * 12.0 - uTime * 2.0)) * (1.0 - sig);
    float sample2 = clamp(0.5 + 0.45 * sampleWave(clamped_dist) * (0.4 + 0.7 * sig) + 0.20 * beat + 0.15 * bass, 0.0, 1.0);
    float sample3 = clamp(0.5 + 0.45 * sampleWave(arclength) * (0.4 + 0.7 * sig) + 0.18 * beat, 0.0, 1.0);

    float disp_dist = smoothstep(-0.2, -0.1, sample3 - dist2);
    disp_dist *= (1.0 - disp_dist);

    float3 col = float3(0.0, 0.0, 0.0);
    float v = abs(uv.y - 0.5);
    col += flame_color * smoothstep(v, max(v * 8.0, v + 0.001), sample1);
    col += disc_color  * smoothstep(0.5, 1.0, sample2) * (1.0 - clamped_dist);
    col += flash_color * smoothstep(0.5, 1.0, sample3) * clamped_dist;
    col += wave_color  * disp_dist;

    col = pow(max(col, 1e-5), float3(0.4545, 0.4545, 0.4545));
    col = col / (1.0 + col * 0.22);
    return float4(col, 1.0);
}
)HLSL";

// Scene 24: Retro Waves (Shadertoy XsGBzK by xdaimon)
inline constexpr const char* kSceneRetroWaves = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 p = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);

    float bass = uAudio.x;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float freq = 33.0;
    float bezel = 0.7;
    float skew = 0.5;

    float2 uv = float2(p.x * aspect, p.y);

    // Subtle dark CRT phosphor background mesh
    float2 pp = frac(uv * sqrt(max(uRes.y, 100.0) * 14.0));
    float mesh_bezel = 0.4 - 0.08 * smoothstep(500.0, 900.0, uRes.y);
    float3 bgmesh = 1.4 * float3(0.05, 0.086, 0.04) * step(mesh_bezel, pp.x) * step(mesh_bezel, pp.y);

    // Skewed parallelogram lattice
    uv = float2(uv.x - skew * uv.y, uv.y);
    float2 lattice = floor(uv * freq) / freq;
    lattice.x += floor(skew * uv.y * freq) / freq;

    uv = frac(uv * freq);
    float grid = step(bezel, 1.0 - abs(uv.x - 0.5));
    grid *= step(bezel, 1.0 - abs(uv.y - 0.5));

    lattice.x = clamp(lattice.x / aspect, 0.004, 0.996);

    // Single-pass waveform + phosphor trail ghosts at lattice point
    float w0 = 0.5 + 0.25 * sampleWave(lattice.x) * (0.45 + 0.65 * sig)
             + 0.08 * sin(lattice.x * 11.0 - uTime * 3.5) * (0.35 + 0.65 * beat);
    float d0 = abs(lattice.y - w0);

    float w1 = 0.5 + 0.20 * sampleWave(clamp(lattice.x * 0.94 + 0.03, 0.005, 0.995)) * (0.45 + 0.65 * sig)
             + 0.05 * cos(lattice.x * 8.5 + uAudioTime * 2.2);
    float d1 = abs(lattice.y - w1);

    float sBand = sampleSpec(clamp(abs(lattice.x * 2.0 - 1.0) * 0.90, 0.01, 0.96));
    float d2 = abs(lattice.y - (0.5 + (sBand - 0.35) * 0.42 * sin(lattice.x * 15.0 - uAudioTime * 2.4)));

    float x = clamp(0.00060 / max(d0 * d0, 1e-4), 0.0, 1.45)
            + 0.55 * clamp(0.00045 / max(d1 * d1, 1e-4), 0.0, 1.0)
            + 0.38 * clamp(0.00050 / max(d2 * d2, 1e-4), 0.0, 0.9) * (0.35 + 0.75 * bass);
    x = clamp(x, 0.0, 1.5);

    float3 pink = 1.4 * float3(255.0 / 256.0, 20.0 / 256.0, 144.0 / 256.0);
    float3 blue = float3(0.0, 204.0 / 256.0, 1.0);
    float3 c = lerp(lerp(float3(0.0, 0.0, 0.0), blue, smoothstep(0.0, 0.3, 0.8 * x)), pink, clamp(0.7 * x, 0.0, 1.0));
    c *= grid * 1.85;
    c = lerp(bgmesh, c, smoothstep(0.05, 1.0, length(c)));

    // Retro TV vignette + mild scan grain (gentle corner shade so full screen stays active)
    c *= 0.74 + 0.26 * pow(max(16.0 * p.x * p.y * (1.0 - p.x) * (1.0 - p.y), 1e-5), 0.22);
    c *= 1.0 - 0.16 * sqrt(max(hash21(floor(fragCoord * 0.5) + floor(uTime * 24.0)), 1e-5));
    c = c / (1.0 + c * 0.20);
    return float4(c, 1.0);
}
)HLSL";

// Scene 25: Pulse Waves (Shadertoy 4tS3W3 by uNiversal)
inline constexpr const char* kScenePulseWaves = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uvTrue = fragCoord / uRes;
    float2 uv = -1.0 + 2.0 * uvTrue;

    float beat = uAudio.w;
    float sig = uMeta.z;
    float3 col = float3(0.0, 0.0, 0.0);

    float rawWave = sampleWave(uvTrue.x) * 0.5 * (0.45 + 0.65 * sig);
    for (int ii = 0; ii < 5; ++ii) {
        float i = (float)ii;
        uv.y += 0.3 * sin(uv.y + i - 5.0);

        float fc = i * 20.0 + 4.0;
        float weight = sampleSpec(clamp(fc / 512.0, 0.01, 0.96));

        float amp = rawWave + 0.14 * sin(uvTrue.x * 11.0 + uTime * 2.0 + i) * (1.0 - sig);
        float Y = uv.y + (0.28 + 1.25 * weight + 0.32 * beat) * amp;

        float pulse = 0.6 * abs(glmod(uvTrue.x + i / 4.3 + uTime * 0.65 + uAudioTime * 0.35, 2.0) - 1.0);
        float lineIntensity = 0.5 + pulse * pulse;
        float glowWidth = lineIntensity / max(150.0 * abs(Y), 0.12);

        col += float3(glowWidth * (1.5 + sin(uTime * 0.13)),
                      glowWidth * (1.5 - sin(uTime * 0.23)),
                      glowWidth * (1.5 - cos(uTime * 0.19)));
    }

    col = col / (1.0 + col * 0.28);
    return float4(col, 1.0);
}
)HLSL";

// Scene 26: Chroma Beats (Shadertoy lsffWX by StanRee)
inline constexpr const char* kSceneChromaBeats = R"HLSL(
float3 hueToRGB(float h) {
    float3 K = float3(1.0, 2.0 / 3.0, 1.0 / 3.0);
    float3 p = abs(frac(h + K) * 6.0 - 3.0);
    return clamp(p - 1.0, 0.0, 1.0);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;

    float bass = uAudio.x;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 hueCol = hueToRGB(uv.x * 0.92 + uTime * 0.015);

    // Resolution-independent crisp vertical rainbow pinstripe bars (~84 bars across width)
    float stripe = invstep(0.26, 0.42, abs(frac(uv.x * 84.0) - 0.5));

    float arch = 0.60 * abs(uv.x - 0.5) + 0.82;
    float freqU = clamp(uv.x * 0.68 + 0.04, 0.01, 0.92);
    float idle = (0.16 + 0.07 * sin(uv.x * 11.0 - uTime * 2.0)) * (1.0 - sig);
    float fInst = sampleSpec(freqU) * (0.92 + 0.55 * sig + 0.26 * beat) + idle;
    float fSlow = sampleSpecSlow(freqU) * (0.92 + 0.55 * sig + 0.26 * beat) + idle;

    float archY = uv.y * arch;
    float inBar = invstep(fInst - 0.012, fInst + 0.005, archY);

    // Soft blurred spectrum halo (f2 average)
    float fBlur = 0.0;
    for (int k = -4; k <= 4; ++k) {
        float uC = clamp(freqU + (float)k * 0.028, 0.01, 0.96);
        fBlur += sampleSpec(uC) * (0.72 + 0.45 * sig + 0.20 * beat) + idle;
    }
    fBlur /= 9.0;

    float3 rade = hueCol * clamp(fBlur - archY + 0.06, 0.0, 1.0) * 0.75;
    float3 invh = clamp((hueCol * uv.y - 0.42) * 0.75, 0.0, 1.0) * stripe;

    // Rising wispy chroma smoke trail between live peak and held slow peak
    float trailMask = smoothstep(fInst - 0.03, fInst + 0.02, archY) * invstep(fSlow + 0.02, fSlow + 0.14, archY);
    float wisp = fbm(float2(uv.x * 6.0, uv.y * 2.5 - uTime * 0.45));
    float3 trail = hueCol * trailMask * wisp * (0.55 + 0.55 * bass) * (0.35 + 0.65 * stripe);

    float3 bars = hueCol * stripe * inBar * (1.05 + 0.40 * uv.y);
    float3 glow = hueCol * stripe * uv.y * 0.22 * (0.4 + 0.6 * fInst);

    float3 col = bars + glow + rade + invh + trail;
    col = col / (1.0 + col * 0.30);
    return float4(col, 1.0);
}
)HLSL";

// Scene 27: Audiosurf III (Shadertoy MsBXRK by 4rknova)
inline constexpr const char* kSceneAudiosurfIII = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes * 2.0 - 1.0;
    float aspect = uRes.x / max(uRes.y, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    // Mirrored polar coordinates
    float x = safeAtan2(-uv.x, -uv.y) / 3.14159265;
    x = (x < 0.0) ? (1.0 + x) : (1.0 - x);

    float spec = sampleSpec(clamp(x * 0.85 + 0.02, 0.01, 0.97));
    float s = spec * (0.19 + 0.11 * beat) * (0.55 + 0.55 * sig)
            + 0.028 * sin(x * 16.0 - uTime * 2.4) * (1.0 - sig)
            + 0.025 * bass;

    float2 cv = uv * float2(aspect, 1.0);
    float ds = length(cv);

    // Optical Aura eclipse/corona equation (singularity-free identity across sr = 0)
    float sr = (ds - s) / 0.50;
    float sq = sqrt(abs(1.0 - sr));
    float ratio = (sr < 1.0) ? (1.0 / (1.0 + sq)) : ((1.0 - sq) / sr);
    float cl = clamp(ratio + 0.10, 0.0, 2.2);

    float3 auraTint = float3(
        0.18 + 0.82 * abs(cos(uTime * 0.42)),
        0.48 + 0.46 * uv.x * uv.y,
        max(ds - uv.y * 0.72, 0.16)
    );

    float3 col = cl * auraTint * (0.85 + 0.65 * mid + 0.40 * treble + 0.35 * beat);
    float grain = (hash21(floor(fragCoord * 0.5) + floor(uTime * 28.0)) - 0.5) * 0.032;
    col = col / (1.0 + col * 0.32) + grain;
    col = max(col, 0.0);
    return float4(col, 1.0);
}
)HLSL";

// Scene 28: Circular Dots (Shadertoy ldKSDh by skyrising / vochsel)
inline constexpr const char* kSceneCircularDots = R"HLSL(
float3 hsv2rgbDots(float3 c) {
    float3 K = float3(1.0, 2.0 / 3.0, 1.0 / 3.0);
    float3 p = abs(frac(c.xxx + K) * 6.0 - 3.0);
    return c.z * lerp(K.xxx, clamp(p - 1.0, 0.0, 1.0), c.y);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / (0.5 * max(uRes.y, 1.0));

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float rPix = length(uv);
    float pAng = glmod(safeAtan2(uv.x, uv.y) - uAudioTime * 0.14 - uTime * 0.08, 6.2831853);

    float cRad = 0.72 + 0.03 * beat;
    float numDots = 80.0;
    float sector = 6.2831853 / numDots;

    // Dark charcoal canvas + soft center spectral ripple aura
    float3 bg = float3(0.085, 0.090, 0.105);
    float bgSpec = sampleSpec(clamp(pAng / 6.2831853 * 0.90 + 0.02, 0.01, 0.97));
    float aura = exp(-abs(rPix - cRad) * 6.5) * (0.20 + 0.65 * bgSpec + 0.35 * beat);
    bg += hsv2rgbDots(float3(frac(pAng / 6.2831853 - uTime * 0.05), 0.55, 0.22)) * aura;

    float3 col = bg;
    if (abs(rPix - cRad) < 0.14) {
        int baseK = (int)floor(pAng / sector + 0.5);

        // Evaluate nearest 3 dots around angle for crisp AA with minimal GPU cost
        for (int dk = -1; dk <= 1; ++dk) {
            uint ki = (uint)(baseK + dk + 80) % 80u;
            float fi = (float)ki;
            float ang = fi * sector + uAudioTime * 0.14 + uTime * 0.08;
            float2 dPos = float2(sin(ang), cos(ang)) * cRad;

            float tNorm = fi / numDots;
            float symU = abs(tNorm * 2.0 - 1.0);
            float sVal = sampleSpec(clamp(symU * 0.92 + 0.02, 0.01, 0.97));
            float sSlow = sampleSpecSlow(clamp(symU * 0.92 + 0.02, 0.01, 0.97));
            float idle = (0.20 + 0.16 * sin(fi * 0.45 - uTime * 2.4)) * (1.0 - sig);
            float lvl = sVal * (0.75 + 0.55 * sig) + sSlow * 0.25 + idle;

            float taper = 0.55 + 0.45 * (0.5 + 0.5 * cos(tNorm * 6.2831853 - uTime * 0.7));
            float rad = (0.011 + (lvl * sqrt(max(lvl, 1e-4))) * 0.036 + 0.004 * beat) * taper;

            float d = length(uv - dPos);
            float dotMask = invstep(rad - 0.006, rad + 0.004, d);
            float halo = exp(-d / max(rad, 0.01) * 1.45) * 0.30 * (0.5 + lvl);

            float3 dCol = hsv2rgbDots(float3(frac(tNorm * 0.90 + sSlow * 0.28 + uTime * 0.03), 0.58, 0.94));
            dCol *= (0.85 + 0.40 * treble + 0.25 * mid);
            col = lerp(col + dCol * halo, dCol, dotMask);
        }
    }

    float grain = (hash21(floor(fragCoord * 0.5) + floor(uTime * 24.0)) - 0.5) * 0.028;
    col = clamp(col + grain, 0.0, 1.5);
    col += float3(0.06, 0.07, 0.10) * exp(-rPix * 2.4) * (0.25 + 0.45 * bass);
    col = col / (1.0 + col * 0.22);
    return float4(col, 1.0);
}
)HLSL";

// Scene 29: Spectrum Wheel (Shadertoy wsjXzD by quaternion)
inline constexpr const char* kSceneSpectrumWheel = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float minDim = max(min(uRes.x, uRes.y), 1.0);
    float2 p = (fragCoord - 0.5 * uRes) / minDim;

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float3 innerCol = float3(0.0, 168.0 / 255.0, 181.0 / 255.0);
    float3 outerCol = float3(119.0 / 255.0, 72.0 / 255.0, 152.0 / 255.0);
    float3 highsCol = float3(243.0 / 255.0, 174.0 / 255.0, 75.0 / 255.0);
    float3 lowsCol  = float3(222.0 / 255.0, 67.0 / 255.0, 131.0 / 255.0);

    float r = length(p);
    float ang = safeAtan2(p.y, p.x);
    float angDeg = ang * (180.0 / 3.14159265) + 180.0;

    float3 col = float3(0.010, 0.012, 0.022);

    // Outer pulsing violet ring
    float ringDist = 0.37 + 0.065 * bass + 0.025 * beat;
    float ringWidth = 0.024;
    float ringDelta = abs(ringDist - r);
    float outerWave = 0.45 + 0.55 * sin(ang * 3.0 + uAudioTime * 1.4 + uTime * 0.8);
    float outerMask = invstep(ringWidth * 0.25, ringWidth, ringDelta);
    float outerHalo = exp(-ringDelta * 36.0) * 0.55;
    col += outerCol * (outerMask * outerWave * 1.25 + outerHalo) * (0.75 + 0.55 * mid + 0.40 * beat);

    // Inner segmented cyan circular spectrum bars (120 segments every 3 degrees)
    float innerEnd = ringDist - ringWidth * 0.55;
    float symAng = abs(frac(angDeg / 360.0) * 2.0 - 1.0);
    float specVal = sampleSpec(clamp(symAng * 0.90 + 0.02, 0.01, 0.97)) * (0.75 + 0.45 * sig)
                  + 0.16 * (0.5 + 0.5 * sin(angDeg * 0.12 - uTime * 2.5)) * (1.0 - sig);

    float pulseA = (sin(ang * 3.0 + uTime * 1.1 + uAudioTime * 0.7) * 0.5 + 0.5) * 0.16;
    float pulseB = (cos(ang * 6.0 - uTime * 1.5 - uAudioTime * 0.9) * 0.5 + 0.5) * 0.16;
    float reach = clamp(0.10 + specVal * 0.58 + pulseA + pulseB, 0.08, 0.86);
    float innerStart = innerEnd * (1.0 - reach);

    float prog = clamp((r - innerStart) / max(innerEnd - innerStart, 0.02), 0.0, 1.0);
    float inBar = smoothstep(innerStart - 0.004, innerStart + 0.004, r) * invstep(innerEnd - 0.004, innerEnd + 0.004, r);

    // 3-degree segments with 1-degree crisp gaps
    float segFrac = glmod(angDeg, 3.0);
    float segMask = smoothstep(0.65, 1.10, segFrac) * invstep(2.65, 2.95, segFrac);
    col += innerCol * inBar * segMask * (0.28 + 0.95 * prog) * (0.85 + 0.45 * sig + 0.30 * beat);

    // Corner bass (pink) & treble (amber) ambient blooms
    float dTopRight = length(fragCoord - uRes) / minDim;
    float dTopLeft  = length(fragCoord - float2(0.0, uRes.y)) / minDim;
    col += highsCol * max(1.0 - dTopRight, 0.0) * (0.18 + 0.55 * treble + 0.25 * beat);
    col += lowsCol  * max(1.0 - dTopLeft,  0.0) * (0.22 + 0.65 * bass + 0.25 * beat);

    // Subtle bottom spectrum floor shimmer
    float baseBar = sampleSpec(clamp(uv.x * 0.92 + 0.02, 0.01, 0.97));
    col += lowsCol * exp(-uv.y * 8.0) * (0.15 + 0.65 * baseBar) * 0.45;

    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 30: Polyrhythm (Shadertoy XXjXzz by Dev1ati0n)
inline constexpr const char* kScenePolyrhythm = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float constraint = max(min(uRes.x, uRes.y), 1.0);
    float2 uv = (fragCoord - 0.5 * uRes) / constraint;

    float bass = uAudio.x;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float dist = length(uv);
    float ang = safeAtan2(uv.x, uv.y); // 0 at top center, clockwise positive

    float tPoly = uTime * 0.90 + uAudioTime * 0.55 + 14.0;
    float3 col = float3(0.055, 0.058, 0.072);
    col -= 0.018 * dist * dist * dist;
    col -= 0.002 * hash21(floor(fragCoord));

    // Pentatonic 5-color cycle: coral, gold, mint, cyan, violet
    float ringF = floor(dist * 55.0 - 5.0 + 0.5);
    if (ringF > -0.5 && ringF < 20.5) {
        uint note = (uint)ringF % 5u;
        float3 pCol = (note == 0u) ? float3(1.00, 0.42, 0.42)
                    : ((note == 1u) ? float3(0.93, 0.72, 0.00)
                    : ((note == 2u) ? float3(0.00, 0.92, 0.63)
                    : ((note == 3u) ? float3(0.00, 0.80, 1.00)
                                    : float3(0.90, 0.53, 1.00))));

        float center = ringF * 0.0181818 + 0.09090909;
        float phaseFrac = frac(0.0031 * tPoly * (332.0 + ringF));
        float cyc = phaseFrac * 6.2831853 + ang;
        cyc = glmod(cyc, 6.2831853);

        if (cyc < 1.0 / max(dist * constraint, 1.0)) {
            cyc = cyc * (1.0 - dist * constraint) + 1.0;
        } else {
            cyc *= (center + 0.5);
        }
        cyc = clamp(cyc, 0.0, 1.0);

        float specBoost = sampleSpec(clamp(ringF / 20.0 * 0.88 + 0.04, 0.01, 0.96));
        float3 head = pCol * (1.05 + 0.55 * specBoost * sig + 0.35 * beat);
        float3 ringBg = float3(0.032, 0.035, 0.046);
        float3 ringCol = lerp(head, ringBg, cyc);

        float off = abs(dist - center);
        float ringAlpha = invstep(0.0045, 0.0080, off);
        col = lerp(col, ringCol, ringAlpha);
        // Subtle bloom halo around active orbital heads
        col += pCol * exp(-off * 140.0) * (1.0 - cyc) * (0.28 + 0.45 * beat + 0.30 * treble);

        // White top-axis polyrhythm chime beams when rings cross ang = 0
        float flashSum = 0.0;
        for (int k = 0; k < 21; ++k) {
            float fk = (float)k;
            if (fk < ringF) continue;
            float fCyc = frac(0.0031 * tPoly * (332.0 + fk)) * 6.2831853 + ang;
            fCyc = glmod(fCyc + 3.14159265, 6.2831853) - 3.14159265;
            float beamDist = abs(fCyc * dist) * 10.0;
            if (beamDist < 0.95) {
                float beam = 1.0 - beamDist;
                float b2 = beam * beam;
                float b4 = b2 * b2;
                float b8 = b4 * b4;
                float beamPow = b8 * b8;
                beamPow *= clamp((dist - 0.083) * 200.0, 0.0, 1.0);
                if (fk == ringF) beamPow *= clamp((center - dist + 0.008) * 100.0, 0.0, 1.0);
                flashSum += beamPow;
            }
        }
        col += float3(0.95, 0.97, 1.0) * flashSum * (0.28 + 0.35 * bass + 0.25 * beat);
    }

    // Center soft core dot
    col += float3(0.22, 0.24, 0.32) * exp(-dist * 18.0) * (0.35 + 0.65 * beat);
    col = col / (1.0 + col * 0.22);
    return float4(col, 1.0);
}
)HLSL";

// Scene 31: Arcane Reactor (Shadertoy fcBGzc by workingclasshacker)
inline constexpr const char* kSceneArcaneReactor = R"HLSL(
float3 reactorColorize(float t) {
    return float3(0.5, 0.5, 0.9) + float3(0.5, 0.3, 0.2) * cos(6.28 * (float3(1.0, 1.0, 2.0) * t + float3(0.3, 0.1, 0.2)));
}

float sdReactorTorus(float3 p, float2 t) {
    return length(float2(length(p.xz) - t.x, p.y)) - t.y;
}

float reactorShape(float3 p, float m, float b, float tHalf) {
    float r = length(p.xy);
    float a = safeAtan2(p.y, p.x) + tHalf * 0.2;
    p.xy = sin(float2(cos(a), sin(a)) * r * (cos(20.0) + m * 2.0) + tHalf);

    p.z = glmod(sin(p.z * 0.2), 3.0) - 0.5;
    p.z += glmod(sin(p.z * 0.2), 6.0) - 0.5;
    return sdReactorTorus(p, float2(1.0, 0.2 + b * 0.1)) - tanh(0.1 * sin(tHalf) * p.z);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);
    float dO = length(uv);

    float sBa = sampleSpec(0.03);
    float sMi = sampleSpec(0.28);
    float sHi = sampleSpec(0.76);
    float ba = 0.55 * (sBa * sBa) + 0.45 * uAudio.x * uAudio.x;
    float mi = 0.55 * (sMi * sMi) + 0.45 * uAudio.y * uAudio.y;
    float hi = 0.55 * (sHi * sHi) + 0.45 * uAudio.z * uAudio.z;
    float sig = uMeta.z;
    ba += 0.18 * (1.0 - sig);
    mi += 0.14 * (1.0 - sig);

    float tAnim = uTime * 0.65 + uAudioTime * 0.35;
    float tHalf = tAnim * 0.5;
    float a = safeAtan2(uv.y, uv.x) + tAnim * 0.7;
    float z = (0.5 + ba * 0.25) / -max(dO, 0.008) - tAnim * 0.4;
    float phi = a * 3.0 + tan(clamp(glmod(z * 3.14159265 + 1.57, 3.14159265) - 1.57, -1.45, 1.45)) + mi * dO;
    float th = z * 17.4 - cos(a * 3.0);

    float sLo = -sin(ba);
    float sHiEdge = max(atan(ba), sLo + 0.004);
    float rx = invstep(sLo, sHiEdge, sin(glmod(th, 3.14159265)) * cos(phi));
    float3 rd = float3(rx, sin(th) * sin(phi), cos(th));

    float t = 0.0;
    float4 acc = float4(0.0, 0.0, 0.0, 0.0);
    for (int i = 0; i < 2; ++i) {
        float3 p = t * rd;
        p.z -= 4.0;
        float d = reactorShape(p, mi, ba, tHalf);
        float l = length(p.xy);
        float3 c = reactorColorize(t * 0.1 + l * 0.5 + hi * 0.5) + hi * 2.0;
        acc += (0.025 * ba + 0.012) / (l + 0.10 + hi) * float4(c, 1.0) * exp(-t * 0.25);
        t += d * 0.6;
        if (t > 5.0) break;
    }

    float3 col = tanh(acc.rgb * 2.8) * invstep(0.25, 2.5, dO) / max(2.0 * dO, 0.02);
    col += invstep(0.0, 0.05, 2.0 * dO - 0.1) * float3(0.85, 0.96, 1.0);
    col = tanh(col * (0.95 + 0.35 * uAudio.w));
    return float4(col, 1.0);
}
)HLSL";

// Scene 32: Radial Spectrum (Shadertoy NXVXDz by Gasodre)
inline constexpr const char* kSceneRadialSpectrum = R"HLSL(
float radialFft(float x) {
    float e = 1.0 / 512.0;
    return 0.25 * (sampleSpec(max(x - e, 0.004))
                 + 2.0 * sampleSpec(x)
                 + sampleSpec(min(x + e, 0.996)));
}

float sdRadialBox(float2 p, float2 b) {
    float2 d = abs(p) - b;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
}

float3 radialPalette(float t) {
    return 0.5 + 0.5 * cos(6.2831853 * (t + float3(0.00, 0.33, 0.67)));
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);

    float sig = uMeta.z;
    float amp = clamp(0.42 * (radialFft(0.02) + radialFft(0.06) + radialFft(0.12) + radialFft(0.25)) * (0.55 + 0.55 * sig)
                    + 0.28 * uAudio.x + 0.18 * uAudio.w, 0.0, 1.0);
    uv += 0.008 * amp * float2(sin(uTime * 23.0), cos(uTime * 19.0));

    float2 cell = floor(uv * 24.0);
    float2 gv = frac(uv * 24.0) - 0.5;
    float star = step(0.985, hash21(cell)) * invstep(0.0, 0.10, length(gv));
    float3 col = float3(0.005, 0.008, 0.020);
    col += star * radialPalette(hash21(cell) + uTime * 0.05) * (0.45 + 2.0 * amp);

    float N = 72.0;
    float ang = safeAtan2(uv.y, uv.x);
    float id = clamp(floor((ang + 3.14159265) * N / 6.2831853), 0.0, N - 1.0);
    float theta = (id + 0.5) * 6.2831853 / N - 3.14159265;
    float2 dir = float2(cos(theta), sin(theta));
    float2 q = float2(dot(uv, dir), dot(uv, float2(-dir.y, dir.x)));

    float freqU = 0.01 + 0.49 * (id + 0.5) / N;
    float idle = (0.14 + 0.08 * sin(id * 0.35 - uTime * 2.2)) * (1.0 - sig);
    float audio = radialFft(freqU) * (0.75 + 0.45 * sig) + idle;
    float radius = 0.33 + 0.04 * amp;
    float height = 0.025 + 0.22 * pow(max(audio, 1e-4), 0.65);

    float d = sdRadialBox(q - float2(radius + 0.035 + height * 0.5, 0.0),
                          float2(height * 0.5, 0.004 + 0.004 * hash21(float2(id, 1.0))));
    float bar = invstep(-0.002, 0.003, d);
    float glow = exp(-45.0 * max(d, 0.0));
    col += radialPalette(id / N + uTime * 0.12 + audio * 0.35) * (bar + 0.18 * glow);

    float ringD = abs(length(uv) - radius) - (0.004 + 0.006 * amp);
    float ring = invstep(-0.002, 0.003, ringD);
    col += radialPalette(uTime * 0.12 + amp) * (ring + 0.18 * exp(-55.0 * max(ringD, 0.0)));

    col = 1.0 - exp(-1.3 * col);
    return float4(col, 1.0);
}
)HLSL";

// Scene 33: Fiber Optics (Shadertoy 33yyDd by nfxbeats)
inline constexpr const char* kSceneFiberOptics = R"HLSL(
float3 fiberHsl2Rgb(float3 c) {
    float3 m = 6.0 * frac((c.x * 6.0 + float3(0.0, 4.0, 2.0)) / 6.0);
    float3 rgb = clamp(abs(m - 3.0) - 1.0, 0.0, 1.0);
    return c.z + c.y * (rgb - 0.5) * (1.0 - abs(2.0 * c.z - 1.0));
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float minDim = max(min(uRes.x, uRes.y), 1.0);
    float2 uv = (fragCoord - 0.5 * uRes) / minDim;

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float r = length(uv);
    float angle = safeAtan2(uv.y, uv.x);
    float depth = -log(r + 0.002);

    float waviness = 0.045 + 0.040 * bass;
    float swing = sin(uTime * 0.35) * 0.08;
    float waveOffset = sin(depth * 1.2 + (uTime * 0.55 + uAudioTime * 0.45)) * waviness;
    float finalAngle = frac((angle / 6.2831853) + 0.5 + waveOffset + swing);

    float cablesCount = 45.0;
    float cableID = floor(finalAngle * cablesCount);
    float gvX = frac(finalAngle * cablesCount) - 0.5;

    float rand = frac(sin(cableID * 12.9898) * 43758.5453);
    float sVal = sampleSpec(clamp(rand * 0.90 + 0.03, 0.01, 0.96));
    float randSpeed = (0.4 + rand * 0.6) * 2.0;
    float cableHue = glmod(0.56 + (rand - 0.5) * 0.14 + uTime * 0.015, 1.0);
    float cableThick = (0.19 + 0.06 * sVal) * (0.6 + rand * 0.4);
    float borderWeight = 0.055;

    float pulseFact = frac(depth + (uTime * 0.8 + uAudioTime * 0.9) * randSpeed);
    float distToCore = abs(gvX);

    float wireMask = invstep(max(cableThick - 0.05, 0.005), cableThick, distToCore);
    float rimGlow = invstep(0.0, borderWeight, abs(distToCore - cableThick));

    float dataPulse = invstep(0.0, 0.22, abs(pulseFact - 0.5));
    float hotSpot = invstep(0.0, 0.045, abs(pulseFact - 0.52));
    float3 baseCol = fiberHsl2Rgb(float3(cableHue, 0.82, 0.52));
    float3 fiberCol = (baseCol * rimGlow * (1.2 + 0.8 * mid))
                    + ((baseCol * dataPulse * (2.6 + 1.4 * sVal * sig)
                      + float3(1.0, 1.0, 1.0) * hotSpot * (2.0 + 1.5 * treble + beat)) * wireMask);

    float distFade = smoothstep(0.04, 0.20, r) * invstep(1.10, 2.25, r);
    float fiberMask = clamp(wireMask + rimGlow, 0.0, 1.0) * distFade;
    float3 backCol = float3(0.008, 0.016, 0.032) * exp(-r * 1.4) * (0.5 + 0.7 * bass);
    float3 col = lerp(backCol, fiberCol, fiberMask);
    col = col / (1.0 + col * 0.28);
    return float4(col, 1.0);
}
)HLSL";

// Scene 34: MIDI Pad Matrix (Shadertoy NcdXW4 by nfxbeats)
inline constexpr const char* kSceneMidiPadMatrix = R"HLSL(
float sdPadRoundedBox(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 screenUV = fragCoord / uRes;

    float bass = uAudio.x;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float cols = max(8.0, floor(8.0 * uRes.x / max(uRes.y, 1.0) + 0.5));
    float rows = 8.0;
    float2 gUV = screenUV * float2(cols, rows);
    float2 cellIdx = clamp(floor(gUV), float2(0.0, 0.0), float2(cols - 1.0, rows - 1.0));
    float2 cellUV = frac(gUV) - 0.5;

    // 4-way symmetric mirror lookup across full-screen pad matrix
    float2 lIdx = float2(
        min(cellIdx.x, (cols - 1.0) - cellIdx.x),
        min(cellIdx.y, (rows - 1.0) - cellIdx.y)
    );
    float halfC = max((cols - 1.0) * 0.5, 1.0);
    float halfR = max((rows - 1.0) * 0.5, 1.0);
    float ringDepth = min(lIdx.x, lIdx.y);
    float2 normCoord = float2(lIdx.x / halfC, lIdx.y / halfR) * 0.5;
    float patRad = frac(length(normCoord - 0.5) * 1.8);
    float patPerim = frac(0.5 * (normCoord.x + normCoord.y) + ringDepth * 0.15);
    float finalNorm = frac(lerp(patPerim, patRad, 0.5));

    float sVal = sampleSpec(clamp(finalNorm * 0.90 + 0.02, 0.01, 0.97));
    float sSlow = sampleSpecSlow(clamp(finalNorm * 0.90 + 0.02, 0.01, 0.97));
    float inwardWave = 0.5 + 0.5 * sin(uTime * 3.8 + uAudioTime * 1.6 - ringDepth * 1.5);
    float env = clamp((0.65 * sVal + 0.35 * sSlow) * (0.65 + 0.55 * sig) + 0.25 * (1.0 - sig), 0.0, 1.0);
    float energy = clamp(env * (1.0 + inwardWave * 0.40) + 0.22 * beat + 0.15 * bass, 0.0, 1.25);

    float2 padHalf = float2(0.43, 0.43);
    float padRad = 0.15;
    float dPad = sdPadRoundedBox(cellUV, padHalf, padRad);

    float hue = frac(0.65 - finalNorm * 0.85 + energy * 0.14 + uTime * 0.02);
    float3 hueCol = clamp(abs(frac(hue + float3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
    float3 ledCol = lerp(float3(1.0, 1.0, 1.0), hueCol, 0.85) * (0.85 + energy * 0.95);

    float3 col = float3(0.03, 0.035, 0.045);
    if (dPad < 0.0) {
        float depthShade = clamp(-dPad / padRad, 0.0, 1.0);
        float3 padBase = float3(0.11, 0.12, 0.14) + float3(0.04, 0.04, 0.04) * depthShade;
        float distC = length(cellUV);
        float ledCore = exp(-distC * 4.2) * (0.25 + 2.3 * energy);
        float ledGlow = exp(-distC * 1.8) * (0.15 + 1.1 * energy);
        float bevel = smoothstep(-0.02, 0.0, dPad) * 0.35;
        col = padBase + ledCol * (ledCore + ledGlow * 0.5) + float3(bevel, bevel, bevel);
    } else {
        float gapGlow = exp(-max(dPad, 0.0) * 8.0) * (0.10 + 0.75 * energy);
        col += ledCol * gapGlow * 0.45;
    }

    float2 sn = screenUV - 0.5;
    col *= clamp(1.0 - dot(sn, sn) * 0.22, 0.0, 1.0);
    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 35: Cathode Ray Oscilloscope (Shadertoy XfVyDK by Cotterzz)
inline constexpr const char* kSceneCathodeScope = R"HLSL(
float scopeTraceY(float x, float sig, float bass, float beat) {
    float wave = sampleWave(x);
    float env = sin(x * 30.0 + uTime * 2.5) / max(3.0, 18.0 * pow(abs(0.5 - x), 2.0) + 1.0);
    return 0.5 + 0.32 * wave * (0.50 + 0.65 * sig) * (1.0 + 0.25 * beat + 0.20 * bass)
               + env * (0.22 + 0.55 * (1.0 - sig));
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);

    float bass = uAudio.x;
    float beat = uAudio.w;
    float sig = uMeta.z;

    // Subtle etched CRT graticule grid
    float2 gr = abs(frac(uv * float2(10.0, 8.0)) - 0.5);
    float grid = invstep(0.46, 0.495, max(gr.x, gr.y));
    float centerCross = invstep(0.0, 0.0025, min(abs(uv.x - 0.5), abs(uv.y - 0.5)));
    float3 col = float3(0.004, 0.016, 0.010) + float3(0.02, 0.07, 0.04) * (1.0 - grid) + float3(0.03, 0.10, 0.05) * centerCross;

    // Sweeping CRT electron beam head with phosphor persistence tail
    float beamX = frac(uTime * 0.48 + uAudioTime * 0.16);
    float trail = frac(beamX - uv.x);
    float persistence = exp(-trail * 3.1);

    float yp = scopeTraceY(uv.x, sig, bass, beat);
    float dy = abs(uv.y - yp);
    float traceGlow = (0.0028 / (dy + 0.0022)) * (0.25 + 0.95 * persistence);
    float traceCore = invstep(0.0012, 0.0048, dy) * (0.30 + 0.90 * persistence);

    float yHead = scopeTraceY(beamX, sig, bass, beat);
    float dHead = length((uv - float2(beamX, yHead)) * float2(aspect, 1.0));
    float headFlare = 0.0055 / (dHead + 0.0035);

    col += float3(0.18, 0.98, 0.48) * traceGlow * 0.65;
    col += float3(0.75, 1.00, 0.84) * traceCore * 0.70;
    col += float3(0.85, 1.00, 0.92) * headFlare * (0.65 + 0.55 * beat);

    // Soft CRT corner vignette
    float2 vig = uv - 0.5;
    col *= clamp(1.0 - dot(vig, vig) * 0.38, 0.0, 1.0);
    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 36: PolarVisualizer (Shadertoy 4lySzy by Lallis)
inline constexpr const char* kScenePolarVisualizer = R"HLSL(
float3 drawPolarBands(float2 uv, float sig, float beat) {
    float2 p = (2.0 * uv - 1.0) * 0.78;
    p.x *= uRes.x / max(uRes.y, 1.0);

    float rad = length(p);
    float a0 = safeAtan2(p.y, p.x) - 1.5707963;
    float a1 = glmod(a0, 6.2831853);
    float a2 = glmod(-a0, 6.2831853);

    float nBands = 32.0;
    float i = floor(rad * nBands);
    float f = frac(rad * nBands);
    float band = i / max(nBands * 1.22, 1.0);
    band = band * band * band * 0.95 + 0.02;

    float s = 0.0;
    if (rad < 1.28) {
        float sp = sampleSpec(clamp(band, 0.01, 0.97));
        float idle = (0.28 + 0.20 * sin(i * 0.45 - uTime * 2.2)) * (1.0 - sig);
        s = clamp(sp * (0.78 + 0.48 * sig + 0.22 * beat) + idle, 0.0, 1.05);
    }

    float3 c0 = float3(0.05, 0.05, 1.00);
    float3 c1 = float3(0.05, 1.00, 1.00);
    float3 c2 = float3(0.50, 1.00, 0.25);
    float3 c3 = float3(1.00, 0.75, 0.25);
    float3 gradCol = lerp(c0, c1, clamp(s * 3.0, 0.0, 1.0));
    gradCol = lerp(gradCol, c2, clamp(s * 3.0 - 1.0, 0.0, 1.0));
    gradCol = lerp(gradCol, c3, clamp(s * 3.0 - 2.0, 0.0, 1.0));

    float h = 1.5707963;
    float colA = 1.0 - smoothstep(-0.48, 0.0, a1 - s * h);
    float colB = 1.0 - smoothstep(-0.48, 0.0, a2 - s * h);
    float arcMask = lerp(colA, colB, step(0.0, a1 - 3.1415926));
    float ringMask = smoothstep(0.125, 0.375, f) * invstep(0.625, 0.875, f);
    return clamp(gradCol * arcMask * ringMask, 0.0, 1.0);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float2 p = float2(uv.x, uv.y + 0.14);
    float3 col = drawPolarBands(p, sig, beat);

    // 2-tap stage floor reflection + full-width ambient floor glow
    float3 ref = 0.5 * (drawPolarBands(float2(p.x + 0.004, 1.0 - p.y), sig, beat)
                      + drawPolarBands(float2(p.x - 0.004, 1.0 - p.y), sig, beat));
    float plBg = 0.09 * exp(-length(float2((uv.x - 0.5) * 1.1, uv.y - 0.25)) * 1.35) * smoothstep(0.35, 0.65, 1.0 - uv.y);
    col += float3(0.06, 0.16, 0.26) * plBg * (0.6 + 0.6 * uAudio.x);
    col += ref * smoothstep(0.125, 1.45, p.y) * 0.65;

    col = clamp(col, 0.0, 1.0);
    return float4(col, 1.0);
}
)HLSL";

// Scene 37: Bouncing Bars (Shadertoy W3y3Wy by mrange)
inline constexpr const char* kSceneBouncingBars = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 p = (fragCoord * 2.0 - uRes) / max(uRes.y, 1.0);

    float beat = uAudio.w;
    float sig = uMeta.z;

    float antiAlias = 1.4142135 / max(uRes.y, 1.0);
    float aspectScale = 1.0 * uRes.x / max(uRes.y, 1.0);
    float yOffset = 0.33;

    float3 col = float3(0.0, 0.0, 0.0);
    float2 op = p;
    op.y += yOffset;

    p /= max(aspectScale, 0.1);
    p.y += yOffset / max(aspectScale, 0.1);

    float2 normPos = (1.0 + p) * 0.5;
    float barWidth = 0.014;
    float barIndex = floor(normPos.x / barWidth + 0.5) * barWidth;

    if (barIndex >= 0.0 && barIndex <= 1.0) {
        float2 localPos = float2(normPos.x - barIndex, abs(normPos.y - 0.5));
        float sp = sampleSpec(clamp(barIndex * 0.92 + 0.01, 0.005, 0.98));
        float idle = (0.14 + 0.08 * sin(barIndex * 18.0 - uTime * 2.5)) * (1.0 - sig);
        float amp = (sp * (0.75 + 0.45 * sig + 0.25 * beat) + idle) * sqrt(barIndex + 0.20) * 2.35 / max(aspectScale, 0.1) - 0.16;
        localPos.y -= max(amp, 0.02) * 0.30;

        float distToBar = aspectScale * ((localPos.y > 0.0 ? length(localPos) : abs(localPos.x)) - barWidth * 0.38);
        float3 barCol = (1.0 + sin(abs(p.y) - uTime + 2.0 * p.x + float3(0.0, 1.0, 2.0))) * (1.25 + (p.y >= 0.0 ? 1.0 : -0.65));
        col = lerp(col, barCol, invstep(-antiAlias, antiAlias, distToBar));
    }

    if (abs(op.y) < 2.2 * antiAlias) {
        col = float3(1.8, 1.8, 1.9);
    }
    if (op.y < 0.0) {
        col -= 0.012 * float3(1.0, 3.0, 21.0) * op.y;
    }

    col = sqrt(max(tanh(col), 0.0));
    return float4(col, 1.0);
}
)HLSL";

// Scene 38: Neon Ripples (Shadertoy tlf3R8 by kiyamada96)
inline constexpr const char* kSceneNeonRipples = R"HLSL(
float rippleRing(float2 p, float scale, float speed) {
    p.x += sin(p.y * 20.0 + uTime * speed + uAudioTime * 2.5) * 0.05;
    return 0.036 / max(abs(length(p) - 0.1 * scale), 0.008);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 p = (fragCoord * 2.0 - uRes) / max(min(uRes.x, uRes.y), 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float sLow = sampleSpec(0.03) * (0.65 + 0.55 * sig) + 0.25 * (1.0 - sig);
    float sMid = sampleSpec(0.24) * (0.65 + 0.55 * sig) + 0.20 * (1.0 - sig);
    float sHi  = sampleSpec(0.60) * (0.65 + 0.55 * sig) + 0.18 * (1.0 - sig);

    float d = rippleRing(p * (0.62 + 0.55 * sLow + 0.25 * beat), 4.0, 6.0);
    float h = rippleRing(p * (0.52 + 0.50 * sMid + 0.20 * bass), 4.0, -5.0);
    float o = rippleRing(p * (0.42 + 0.45 * sHi  + 0.18 * mid),  4.0, 4.0);

    float3 colA = float3(0.20, 0.72, 1.00);
    float3 colB = float3(0.92, 0.16, 0.62);
    float3 colC = float3(0.12, 0.42, 0.85);
    float3 col = max(max(d * colA, h * colB), o * colC);

    col = col / (1.0 + col * 0.35);
    return float4(col, 1.0);
}
)HLSL";

// Scene 39: Neon Pulse (Shadertoy 33dfzr by ArthurTent)
inline constexpr const char* kSceneNeonPulse = R"HLSL(
float sdPulseTri(float2 p) {
    float k = 1.7320508;
    p.x = abs(p.x) - 1.0;
    p.y = p.y + 1.0 / k;
    if (p.x + k * p.y > 0.0) p = float2(p.x - k * p.y, -k * p.x - p.y) * 0.5;
    p.x -= clamp(p.x, -2.0, 0.0);
    return -length(p) * (p.y >= 0.0 ? 1.0 : -1.0);
}

float sdPulseBox(float2 p, float2 b) {
    float2 d = abs(p) - b;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
}

float pulseShatter(float2 p, float energy) {
    float2 id = floor(p);
    float h = hash21(id) * energy;
    float2 fp = frac(p) - 0.5;
    float d = length(fp * (0.6 + 0.4 * sin(h + uTime))) - 0.25;
    return invstep(0.0, 0.025, abs(d)) * (0.3 + 0.7 * h);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float high = uAudio.z;
    float energySum = (uAudio.x + uAudio.y + uAudio.z + uMeta.x) * 0.35 + 0.25 * (1.0 - uMeta.z);

    float t = uTime * 0.28 + uAudioTime * 0.12;
    float a = safeAtan2(uv.y, uv.x);
    float r = length(uv);
    float kSym = 6.0 + floor(clamp(mid, 0.0, 1.0) * 6.0);
    float sector = 6.2831853 / kSym;
    a = glmod(a, sector) - sector * 0.5;
    uv = float2(cos(a), sin(a)) * r;

    float2 p = rot2v(uv, t * 0.3);
    float dC = length(p) - (0.22 + 0.05 * bass);
    float dT = sdPulseTri(p * 3.0) / 3.0;
    float dB = sdPulseBox(p, float2(0.20 + 0.04 * mid, 0.20 + 0.04 * mid));
    float d = lerp(lerp(dC, dT, smoothstep(0.2, 0.8, mid)), dB, smoothstep(0.3, 0.9, high));

    float core = clamp(0.012 / max(0.012, abs(d)), 0.0, 1.0) * (0.75 + bass * 1.6);
    float ring = clamp(0.012 / max(0.012, abs(r - 0.5 - 0.05 * sin(t + mid))), 0.0, 1.0) * (0.55 + high);
    float flow = 0.5 * (sin(p.x * 4.0 + t + bass * 2.0) + sin(p.y * 3.0 - t * 1.2 + mid * 2.0));
    float ribbon = invstep(0.0, 0.055, abs(flow));

    float2 sp = rot2v(uv * 8.0, t * 0.2);
    float sh = (pulseShatter(sp, energySum) + pulseShatter(sp + float2(1.3, -0.7), energySum)) * (0.35 + 0.7 * high);

    float energy = ribbon * 0.8 + core + ring * 0.95 + sh * 0.75;
    float hue = t * 0.1 + r * 0.4 + mid * 0.35 + sh * 0.2;
    float3 col = (0.5 + 0.5 * cos(6.2831853 * (hue + float3(0.0, 0.33, 0.67)))) * energy * 2.2;
    col += float3(0.025, 0.035, 0.055);
    col *= invstep(1.25, 2.35, r) * 0.65 + 0.35;
    col = col / (1.0 + col * 0.28);
    return float4(col, 1.0);
}
)HLSL";

// Scene 40: Radial Vortex (Shadertoy lcjBzt by ArthurTent)
inline constexpr const char* kSceneRadialVortex = R"HLSL(
float3 vortexHsv2Rgb(float3 c) {
    float3 K = float3(1.0, 2.0 / 3.0, 1.0 / 3.0);
    float3 p = abs(frac(c.xxx + K) * 6.0 - 3.0);
    return c.z * lerp(K.xxx, clamp(p - 1.0, 0.0, 1.0), c.y);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float minDim = max(min(uRes.x, uRes.y), 1.0);
    float2 uv = (fragCoord - 0.5 * uRes) / minDim;

    float bass = uAudio.x;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float dist = 2.0 / max(length(uv), 0.08);
    float normDist = clamp(1.0 - dist / 20.0, 0.0, 1.0);

    // Swirling cosmic tunnel noise mist
    float angDeg = (safeAtan2(uv.y, uv.x) + 3.14159265) / 6.2831853;
    float nPhase = angDeg * 8.0;
    float nz = vnoise(float2(nPhase, dist * 0.28 + uTime * 1.4 + uAudioTime * 0.6));
    float alpha = nz * nz;
    float3 haze = float3(0.0, 0.0, 0.0);
    if (alpha > 0.22 && dist < 20.0) {
        float fadeA = clamp((alpha - 0.22) / 0.78, 0.0, 1.0) * normDist * (1.2 + 0.8 * bass + 0.5 * beat);
        float cShift = vnoise(uv * 2.5 + float2(normDist + uTime * 0.4, 0.0));
        haze = vortexHsv2Rgb(float3(cShift + uTime * 0.04, 0.85 * normDist, fadeA));
    }

    // Concentric segmented rainbow radial cones around center void
    float2 uv2 = uv * 9.5;
    float r = length(uv2);
    float th = frac((safeAtan2(uv2.y, uv2.x) + 3.14159265) / 6.2831853 + uTime * 0.10 + uAudioTime * 0.04);
    float N = 30.0;
    float ith = glmod(floor(th * N) / N, 1.0);
    float fth = glmod(th, 1.0 / N) * N;

    float sp = sampleSpec(clamp(ith * 0.90 + 0.02, 0.01, 0.97)) * (0.75 + 0.45 * sig)
             + (0.16 + 0.10 * sin(ith * 18.0 - uTime * 2.4)) * (1.0 - sig);

    float stripeFact = 1.4;
    float s = step(1.0, r)
            * step(0.35, abs(fth) * r)
            * step(frac(4.0 * r * stripeFact), 0.78)
            * step(1.35 * r, floor((1.5 + 8.0 * sp) * stripeFact) / stripeFact);

    float3 bars = s * vortexHsv2Rgb(float3(ith, 0.95, 1.15 - normDist * 0.45));
    float3 col = haze + bars;
    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 41: Losange Fractal (Shadertoy dlfcWS by edes)
inline constexpr const char* kSceneLosangeFractal = R"HLSL(
float sdRhombus(float2 p, float2 b) {
    p = abs(p);
    float nd = b.x * (b.x - 2.0 * p.x) - b.y * (b.y - 2.0 * p.y);
    float h = clamp(nd / max(dot(b, b), 1e-5), -1.0, 1.0);
    float d = length(p - 0.5 * b * float2(1.0 - h, 1.0 + h));
    return d * ((p.x * b.y + p.y * b.x - b.x * b.y) >= 0.0 ? 1.0 : -1.0);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord * 2.0 - uRes) / max(uRes.y, 1.0);

    float bass = uAudio.x;
    float mid = uAudio.y;
    float treble = uAudio.z;
    float beat = uAudio.w;
    float sig = uMeta.z;

    float sLow = sampleSpec(0.05) * (0.65 + 0.55 * sig) + 0.28 * (1.0 - sig);
    float sMid = sampleSpec(0.28) * (0.65 + 0.55 * sig) + 0.24 * (1.0 - sig);
    float sHi  = sampleSpec(0.65) * (0.65 + 0.55 * sig) + 0.26 * (1.0 - sig);

    float2 uv0 = uv;
    float baseR = length(uv0);
    uv = rot2v(uv, uTime * 0.10 + uAudioTime * 0.05);

    float3 finalCol = float3(0.0, 0.0, 0.0);
    for (int i = 0; i < 3; ++i) {
        float fi = (float)i;
        uv = frac(uv * 1.5) - 0.5;

        float d = sdRhombus(uv, float2(0.06, 0.06)) * exp(-baseR);
        float3 col = palette(baseR * (0.35 + fi * 0.45 * (0.3 + sMid)) + uTime * 0.22,
                             float3(0.5, 0.5, 0.5),
                             float3(0.5, 0.5, 0.5),
                             float3(1.0, 1.0, 1.0),
                             float3(0.263, 0.416, 0.557));

        d = d * (pow(max(sLow * 1.15, 0.05), 1.1) + 0.35 * sin(uTime) + 0.45 * cos(-uTime) + 0.4);
        d = abs(d - 0.22);
        float glow = clamp((0.020 + 0.032 * sHi + 0.018 * beat) / max(d, 0.010), 0.0, 3.0);
        glow = glow * sqrt(max(glow, 1e-4));

        col.r *= (0.45 + 0.75 * sLow + 0.25 * bass);
        finalCol += col * glow * (0.55 + 0.35 * treble);
    }

    finalCol = finalCol / (1.0 + finalCol * 0.35);
    return float4(finalCol, 1.0);
}
)HLSL";

// Scene 42: Neon Ring Spectrum (Shadertoy f3jSDV by nolascoin)
inline constexpr const char* kSceneNeonRingSpectrum = R"HLSL(
float3 neonRingPalette(float t) {
    t = frac(t);
    float3 cyan = float3(0.10, 0.95, 1.00);
    float3 blue = float3(0.25, 0.40, 1.00);
    float3 purp = float3(0.65, 0.25, 1.00);
    float3 pink = float3(1.00, 0.30, 0.85);
    if (t < 0.3333) return lerp(cyan, blue, t * 3.0);
    if (t < 0.6666) return lerp(blue, purp, (t - 0.3333) * 3.0);
    return lerp(purp, pink, (t - 0.6666) * 3.0);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float r = length(uv);
    float ang = safeAtan2(uv.y, uv.x);
    float a01 = ang / 6.2831853 + 0.5;

    float3 hue = neonRingPalette(a01 + 0.15 + uTime * 0.02);
    float bass = sampleSpec(0.05) * (0.65 + 0.55 * sig) + 0.35 * (1.0 - sig);
    float r0 = 0.30 + bass * bass * 0.020 + 0.010 * uAudio.w;

    float3 col = float3(0.02, 0.015, 0.05);

    float numBars = 90.0;
    float barBase = 0.365;
    float barMax = 0.25;
    float dashSize = 0.016;

    float sector = floor(a01 * numBars);
    float fx = abs(frac(sector / numBars + 0.25) * 2.0 - 1.0);
    float audio = sampleSpec(clamp(fx * 0.68, 0.01, 0.96)) * (0.75 + 0.45 * sig);
    float fallback = (sin(uTime * 3.0 + fx * 25.0) * 0.5 + 0.5)
                   * (sin(uTime * 1.3 + fx * 7.0) * 0.5 + 0.5) * 0.72;
    audio = lerp(fallback, audio, sig);
    audio = audio * audio * 1.45;

    float barLen = 0.028 + audio * barMax;
    float f = frac(a01 * numBars);
    float angMask = smoothstep(0.18, 0.34, f) * invstep(0.66, 0.82, f);
    float inBar = step(barBase, r) * step(r, barBase + barLen);
    float d = frac((r - barBase) / dashSize);
    float dashMask = smoothstep(0.15, 0.35, d) * invstep(0.75, 0.95, d);
    float tipFade = 1.0 - smoothstep(barBase, barBase + barLen, r) * 0.55;

    col += hue * angMask * inBar * dashMask * tipFade * 1.65;
    col += hue * angMask * exp(-max(r - barBase, 0.0) * 30.0) * step(barBase, r) * 0.16;

    float d0 = abs(r - r0);
    col += hue * (exp(-d0 * 110.0) * 1.6 + exp(-d0 * 14.0) * 0.32);

    float arcA = frac(a01 - uTime * 0.06 - uAudioTime * 0.03);
    float arcMask = smoothstep(0.00, 0.06, arcA) * invstep(0.24, 0.32, arcA);
    float d1 = abs(r - (r0 + 0.028));
    float3 arcCol = lerp(hue, float3(1.0, 1.0, 1.0), 0.35);
    col += arcCol * arcMask * (exp(-d1 * 80.0) * 2.2 + exp(-d1 * 16.0) * 0.36);

    float tick = smoothstep(0.25, 0.40, abs(frac(a01 * numBars) - 0.5));
    float d2 = abs(r - (r0 - 0.045));
    col += hue * (1.0 - tick) * exp(-d2 * 160.0) * 0.55;

    col *= clamp(1.0 - dot(uv, uv) * 0.32, 0.15, 1.0);
    col = sqrt(max(col, 0.0));
    col = col / (1.0 + col * 0.22);
    return float4(col, 1.0);
}
)HLSL";

// Scene 43: Jellify (Shadertoy 4fVcDK by zufu)
inline constexpr const char* kSceneJellify = R"HLSL(
float3 jellRgb2Hsv(float3 c) {
    float4 K = float4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
    float4 p = lerp(float4(c.bg, K.wz), float4(c.gb, K.xy), step(c.b, c.g));
    float4 q = lerp(float4(p.xyw, c.r), float4(c.r, p.yzx), step(p.x, c.r));
    float d = q.x - min(q.w, q.y);
    return float3(abs((q.w - q.y) / (6.0 * d + 1e-6)), d / (q.x + 1e-6), q.x);
}

float3 jellHsv2Rgb(float3 c) {
    float3 p = abs(frac(c.xxx + float3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
    return c.z * lerp(float3(1.0, 1.0, 1.0), clamp(p - 1.0, 0.0, 1.0), c.y);
}

float2 jellKale(float2 uv, float2 offset, float sides) {
    float angle = safeAtan2(uv.y, uv.x);
    angle = ((angle / 3.14159265) + 1.0) * 0.5;
    angle = glmod(angle, 1.0 / sides) * sides;
    angle = -abs(2.0 * angle - 1.0) + 1.0;
    float y = length(uv);
    return float2(angle * y, y) - offset;
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 p = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);
    float r = length(p);
    float2 uv = 23.09 * p;

    float sig = uMeta.z;
    float bassRaw = sampleSpec(0.015) * (0.65 + 0.55 * sig) + 0.30 * (1.0 - sig);
    float bass = lerp(0.5, clamp(bassRaw + 0.25 * uAudio.x, 0.0, 1.2), 0.65) * 3.4;

    float tAnim = uTime + uAudioTime * 0.25;
    uv = rot2v(uv, tAnim / 20.0);
    uv = jellKale(uv, float2(6.97, 6.97), 10.0);
    uv = rot2v(uv, tAnim / 5.0);

    float3 acc = float3(0.0, 0.0, 0.0);
    float contrast = max(4.0 - bass, 0.85);
    for (int i = 0; i < 5; ++i) {
        float fi = (float)i;
        uv.x += 0.57 * sin(0.3 * uv.y + tAnim);
        uv.y -= 0.63 * cos(0.53 * uv.x + tAnim);
        float t = fi * 3.14159265 / 5.0 * 2.0;
        float2 pos = float2(4.02 * clamp(tan(t + tAnim / 10.0), -3.5, 3.5), 4.02 * cos(t - tAnim / 30.0));
        float3 colOrb = cos(float3(-2.0, 0.0, -1.0) * 2.0943951 + 3.14159265 * (fi / 5.37)) * 0.5 + 0.5;
        float d = max(length(uv + pos), 0.14);
        float3 term = pow(clamp((1.39 / d) * colOrb, 0.0, 3.0), float3(contrast, contrast, contrast));
        acc += term;
    }

    float3 hsv = jellRgb2Hsv(acc);
    hsv.x = frac(hsv.x + uTime * 0.24 - 0.45 * pow(max(r, 1e-4), 0.5));
    float3 col = jellHsv2Rgb(hsv);
    col = col / (1.0 + col * 0.35);
    return float4(col, 1.0);
}
)HLSL";

// Scene 44: Cyber HUD Ring (Shadertoy sXtSDS by beetom - fast GPU edition)
inline constexpr const char* kSceneCyberHudRing = R"HLSL(
float3 hudHsv2Rgb(float3 c) {
    float3 p = abs(frac(c.xxx + float3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
    return c.z * lerp(float3(1.0, 1.0, 1.0), clamp(p - 1.0, 0.0, 1.0), c.y);
}

float3 hudPalette(float fi, float rays) {
    float sed = sin(fi / rays * 6.2831853 + uTime * 3.0) * 0.5 + 0.5;
    float h = frac(0.46 + fi / rays * 0.40 + uTime * 0.03 + sed * 0.12);
    return hudHsv2Rgb(float3(h, 0.90, 1.00));
}

float3 hudStars(float2 uv, float scale, float dens, float amp) {
    float2 p = uv * scale;
    float2 id = floor(p), f = frac(p) - 0.5;
    float h = hash21(id);
    if (h < dens) return float3(0.0, 0.0, 0.0);
    float2 o = (float2(hash21(id + 11.3), hash21(id + 27.7)) - 0.5) * 0.72;
    float d = length(f - o);
    float mag = pow(max(hash21(id + 5.1), 1e-4), 6.0);
    float twk = 0.70 + 0.30 * sin(uTime * 2.6 + h * 61.0);
    float pt = invstep(0.0, 0.055 * (0.45 + mag), d);
    float halo = exp(-d * d * 90.0) * 0.35;
    float3 tint = lerp(float3(0.30, 0.62, 1.00), float3(1.00, 0.58, 0.22), hash21(id + 9.7));
    return tint * (pt + halo) * (0.16 + mag * 2.6) * twk * (0.75 + amp * 0.5);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 suv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float2 uv = (0.5 - suv) * 2.0;
    uv.x *= aspect;

    float sig = uMeta.z;
    float amp = max(max(sampleSpec(0.05), sampleSpec(0.12)), max(sampleSpec(0.22), sampleSpec(0.40))) * (0.65 + 0.50 * sig)
              + 0.26 * (1.0 - sig);

    float2 center = float2(sin(uTime * 0.5) * 0.25, cos(uTime * 0.5) * 0.09);
    float2 p = uv + float2(0.01, 0.0);
    float cosAng = clamp(dot(p, center) / max(length(p) * length(center), 1e-5), -1.0, 1.0);
    float rad = glmod(abs(acos(cosAng)), 6.2831853);
    float rays = 128.0;
    float crad = 6.2831853 / rays;
    float fi = floor(rad / crad);
    float tSec = fi * crad;
    float i2 = floor((rad + crad * 0.5) / crad);

    // Deep space backdrop
    float2 g = rot2v(uv, 0.62);
    float gb = exp(-pow(g.y * 2.6, 2.0));
    float dust = fbm(g * 2.4 + float2(uTime * 0.006, 0.0));
    float3 col = float3(0.045, 0.022, 0.105) * gb * (0.30 + dust)
               + float3(0.012, 0.052, 0.090) * gb * (dust * dust);
    float n1 = fbm(uv * 1.9 + float2(uTime * 0.010, -uTime * 0.008));
    float n2 = fbm(uv * 3.7 - float2(uTime * 0.014,  uTime * 0.006));
    col += float3(0.290, 0.015, 0.400) * (n1 * n1 * n1) * 0.90;
    col += float3(0.015, 0.230, 0.330) * (n2 * n2 * n2) * 0.60;
    col += hudStars(uv - center * 0.04, 3.2, 0.900, amp);
    col += hudStars(uv - center * 0.10, 7.0, 0.935, amp);

    float n = length(uv - center);
    col += float3(0.090, 0.015, 0.210) * exp(-pow(n / 0.55, 2.0)) * (0.14 + amp * 1.15);

    // Band geometry
    float u = clamp(i2 / rays, 0.0, 1.0);
    float cd = (sampleSpec(clamp(u, 0.005, 0.99)) * (0.7 + 0.5 * sig) + 0.22 * (1.0 - sig)) / (3.0 - u) * 3.6 + 0.18;
    float iner = 0.52 + amp * 0.10;
    float outer = 0.62 + amp * 0.40;
    float rout = iner + (outer - iner) * cd;
    float duty = smoothstep(0.0, 0.10, abs(0.5 - (rad - tSec) / crad) - 0.25);
    float d0 = smoothstep(0.0, 0.001 + sqrt(max(amp, 1e-4)) * 0.22, n - iner);
    float dMask = smoothstep(0.0, 0.001 + amp * amp * amp * 0.4, min(d0, rout - n)) * duty;

    float3 neonCol = hudPalette(fi, rays);
    float k = clamp((n - iner) / max(rout - iner, 0.001), 0.0, 1.0);
    float e = k - 0.42;
    float tube = exp(-e * e / 0.0361);
    float core = exp(-e * e / 0.0072);
    float haze = exp(-e * e / 0.3844);
    col += neonCol * haze * dMask * (0.35 + amp * 0.45)
         + neonCol * tube * dMask * 1.45
         + float3(1.00, 0.86, 0.94) * core * dMask * 1.65;

    // Inner spectrum ring + frosted glass lens
    float innerLen = 0.008 + 0.042 * pow(clamp(cd / 2.2, 0.0, 1.0), 1.45);
    float rin = 0.500 - innerLen;
    float innerCov = smoothstep(0.0, 0.005, min(0.500 - n, n - rin)) * duty;
    col += neonCol * innerCov * (0.60 + amp * 0.55);

    float lensR = 0.508;
    float lensM = invstep(lensR - 0.012, lensR, n);
    float frost = 0.6 * vnoise(uv * 36.0 + uTime * 0.04) + 0.4 * vnoise(uv * 85.0 - uTime * 0.03);
    float dd = (n - 0.480) / 0.075;
    col += neonCol * exp(-dd * dd) * innerCov * 1.15;
    col += float3(0.42, 0.62, 1.00) * (0.020 + frost * 0.024) * lensM;
    col += float3(0.62, 0.82, 1.00) * (frost * frost * frost) * 0.055 * lensM * (0.40 + amp);
    col += neonCol * (invstep(0.0, 0.016, abs(n - lensR)) * (0.50 + amp * 0.85) + invstep(0.0, 0.050, abs(n - lensR - 0.024)) * 0.32);

    // HUD ticks & corner frame
    float xTick = rad / crad;
    col += float3(0.10, 0.78, 0.95) * invstep(0.0, 0.0022, abs(n - 0.452)) * 0.45;
    float minor = invstep(0.0, 0.10, abs(frac(xTick + 0.5) - 0.5)) * invstep(0.0, 0.014, abs(n - 0.430));
    float major = invstep(0.0, 0.05, abs(frac(xTick / 8.0 + 0.5) - 0.5)) * invstep(0.0, 0.030, abs(n - 0.428));
    col += neonCol * minor * (0.18 + amp * 0.40) + float3(0.65, 0.96, 1.0) * major * (0.35 + cd * 0.5);
    col += float3(1.00, 0.35, 0.70) * exp(-pow((n - (0.150 + amp * 0.09)) / 0.020, 2.0)) * 0.40;

    float2 edge = min(suv, 1.0 - suv);
    col += float3(0.10, 0.82, 0.95) * (step(edge.y, 0.0022) + step(edge.x, 0.0022)) * 0.18;

    col = 1.0 - exp(-col * 1.15);
    col *= 0.92 + 0.08 * sin(suv.y * uRes.y * 3.14159265);
    return float4(col, 1.0);
}
)HLSL";

// Scene 45: Singularity Bars (Shadertoy wXfcDl by Joaoagg - O(1) GPU edition)
inline constexpr const char* kSceneSingularityBars = R"HLSL(
float3 singSmoothCol(float t) {
    return float3(0.5 + 0.5 * sin(t * 0.25 + 0.0),
                  0.5 + 0.5 * sin(t * 0.25 + 2.0),
                  0.5 + 0.5 * sin(t * 0.25 + 4.0));
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float amp = clamp(uMeta.x * 0.85 * (0.65 + 0.55 * sig) + 0.28 * (1.0 - sig), 0.0, 1.2);
    float radius = 0.30 + 0.10 * amp;
    float radius2 = 0.10 + 0.05 * amp;

    // Gravitational warp near center
    float r = length(uv);
    float2 duv = uv;
    float warpBound = radius2 * 2.6;
    if (r < warpBound) {
        float factor = invstep(0.0, warpBound, r);
        duv *= 1.0 - (0.40 + 0.30 * amp) * factor * factor;
    }

    // O(1) inward-streaming polar starfield
    float dr = length(duv);
    float da = safeAtan2(duv.y, duv.x);
    float3 starCol = singSmoothCol(uTime);
    float3 col = float3(0.0, 0.0, 0.0);

    float sectors = 64.0;
    float secId = floor((da + 3.14159265) / 6.2831853 * sectors);
    for (int ds = -1; ds <= 1; ++ds) {
        float sid = glmod(secId + (float)ds + sectors, sectors);
        float sa = (sid + 0.5) / sectors * 6.2831853 - 3.14159265;
        for (int layer = 0; layer < 2; ++layer) {
            float fl = (float)layer;
            float seed = sid * 13.7 + fl * 57.1;
            float spd = 0.22 + 0.18 * hash21(float2(seed, 3.1));
            float phase = frac(hash21(float2(seed, 9.7)) - uTime * spd - uAudioTime * 0.12);
            float sr = radius + phase * 1.45;
            float2 spos = float2(cos(sa), sin(sa)) * sr;
            float dStar = length(duv - spos);
            col += starCol * invstep(0.0, 0.018, dStar) * (0.18 + 0.45 * amp);
        }
    }

    // Circular ring + O(1) 48-bar FFT around ring
    float ang = da < 0.0 ? (da + 6.2831853) : da;
    float3 circleCol = singSmoothCol(uTime) * (0.55 + 0.55 * amp);
    col += circleCol * invstep(0.0, 0.011, abs(r - radius));

    float bars = 48.0;
    float barIdx = floor(ang / 6.2831853 * bars);
    float barCenterA = (barIdx + 0.5) / bars * 6.2831853;
    float diffA = abs(ang - barCenterA);
    diffA = min(diffA, 6.2831853 - diffA);
    float width = (6.2831853 / bars) * 0.42;

    float fft = sampleSpec(clamp(barIdx / bars * 0.85, 0.01, 0.96)) * (0.70 + 0.55 * sig)
              + (0.22 + 0.14 * sin(barIdx * 0.6 - uTime * 2.5)) * (1.0 - sig);
    float barEnd = radius + 0.05 + 0.28 * fft;
    float insideBar = invstep(0.0, width, diffA) * step(radius, r) * invstep(barEnd - 0.015, barEnd, r);
    col += starCol * insideBar * (0.65 + 0.65 * fft);

    // Event horizon black hole
    float blackHole = invstep(radius2 * 0.7, radius2 * 1.25, r);
    float rim = exp(-abs(r - radius2 * 1.15) * 42.0) * (0.35 + 0.65 * uAudio.w);
    col = lerp(col, float3(0.0, 0.0, 0.0), blackHole);
    col += singSmoothCol(uTime + 2.0) * rim * 0.55;

    col = pow(max(col, 0.0), float3(0.9, 0.9, 0.9));
    return float4(col, 1.0);
}
)HLSL";

// Scene 46: Spectral Mosaic (Shadertoy fcyGRV by veik)
inline constexpr const char* kSceneSpectralMosaic = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float gridF = 20.0;
    float2 tileSt = float2(gridF * abs(uv.x), gridF * abs(uv.y));
    float2 borderSt = frac(tileSt);
    float2 lines = step(float2(0.88, 0.88), borderSt) + step(borderSt, float2(0.12, 0.12));
    float border = 1.0 - min(1.0, lines.x + lines.y);

    float2 tid = floor(tileSt);
    float idx = tid.x + tid.y * 14.0;
    float fx = clamp(frac(idx / 64.0) * 0.85, 0.01, 0.95);
    float sVal = sampleSpec(fx) * (0.75 + 0.45 * sig)
               + (0.30 + 0.25 * sin(idx * 0.4 - uTime * 2.6)) * (1.0 - sig);
    float amp = max(0.0, (2.35 * sVal - 0.18 + 0.35 * uAudio.w)) * border;

    float3 bgCol = palette(abs(1.3 * uv.x * uv.y) * 0.45 + uTime * 0.04,
                           float3(0.5, 0.5, 0.5),
                           float3(0.5, 0.5, 0.5),
                           float3(1.0, 1.0, 1.0),
                           float3(0.00, 0.15, 0.30));

    float3 col = bgCol * amp;
    col = col * col * (1.2 + 0.5 * uAudio.x);
    col = col / (1.0 + col * 0.30);
    return float4(col, 1.0);
}
)HLSL";

// Scene 47: LED Matrix (Shadertoy dtlfDl by TimoKinnunen - full-screen O(1) edition)
inline constexpr const char* kSceneLedMatrix = R"HLSL(
float3 ledHsv2Rgb(float3 c) {
    float3 p = cos(radians(c.x * 360.0 + float3(0.0, 240.0, 120.0))) + 0.5;
    return c.z * lerp(float3(1.0, 1.0, 1.0), clamp(p, 0.0, 1.0), c.y);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float rows = 20.0;
    float cols = floor(rows * aspect + 0.5);
    float2 gp = float2(uv.x * cols, uv.y * rows);
    float2 baseId = floor(gp);

    float3 intTotal = float3(0.025, 0.028, 0.08);
    float3 extTotal = float3(0.0, 0.0, 0.0);

    for (int dc = -1; dc <= 1; ++dc) {
        float cid = baseId.x + (float)dc;
        if (cid < 0.0 || cid >= cols) continue;
        float hue = cid / max(cols - 1.0, 1.0) * (6.0 / 7.0);
        float3 intCol = ledHsv2Rgb(float3(hue, 1.0, 1.0));
        float3 extCol = ledHsv2Rgb(float3(hue, 0.9375, 0.75));

        float fx = clamp(cid / max(cols - 1.0, 1.0) * 0.88, 0.01, 0.96);
        float vol = sampleSpec(fx) * (0.78 + 0.42 * sig)
                  + (0.28 + 0.18 * sin(cid * 0.32 - uTime * 2.4)) * (1.0 - sig);
        vol = clamp(vol + 0.12 * uAudio.w, 0.0, 1.05);

        for (int dr = -1; dr <= 1; ++dr) {
            float rid = baseId.y + (float)dr;
            if (rid < 0.0 || rid >= rows) continue;
            float dist = length(gp - float2(cid + 0.5, rid + 0.5));

            float b = clamp(vol * (rows + 1.0) - rid, 0.0, 1.0);
            b = 1.0 - (1.0 - b) * (1.0 - b);

            float intContrib = invstep(0.28, 0.40, dist);
            float extContrib = clamp(0.18 / (0.65 + 2.2 * dist * dist), 0.0, 1.0);

            intTotal = lerp(intTotal, b * intCol, intContrib);
            extTotal += b * extCol * extContrib * 0.55;
        }
    }

    float3 col = intTotal + extTotal;
    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 48: Fractal Beat Grid (Shadertoy NttSRS by gam0022)
inline constexpr const char* kSceneFractalBeatGrid = R"HLSL(
float sdFractalBox(float3 p, float3 b) {
    float3 q = abs(p) - b;
    return length(max(q, float3(0.0, 0.0, 0.0))) + min(0.0, max(q.x, max(q.y, q.z)));
}

float4 mapFractalBeat(float3 p, float sWave0, float sSpec) {
    float4 m = float4(1.0, 0.0, 0.0, 0.0);
    float3 pos = p;
    float3 id = abs(pos);

    float a = 1.2 + 3.2 * clamp(sWave0, 0.0, 1.0);
    p = p - a * floor(p / a) - 0.5 * a;

    float b = 1.45;
    float s = 1.0;
    for (int i = 0; i < 3; ++i) {
        p = abs(p) - 0.5;
        p.xz = rot2v(p.xz, -0.5);
        p = abs(p) - 0.4;
        p.zy = rot2v(p.zy, -0.2);
        s *= b;
        p *= b;
    }

    float dVal = sqrt(max(frac(id.x * 5.0), 1e-4));
    float fAmp = sampleSpec(clamp(dVal * 0.85, 0.02, 0.95)) * (0.45 + 0.55 * sSpec);

    float dSol = sdFractalBox(p, float3(2.0, 0.1, 0.1)) / s;
    if (dSol < m.x) m = float4(dSol, 1.0, 1.0, pos.x * 10.0);

    float dVol1 = sdFractalBox(p, float3(2.0, 0.2, 0.1)) / s;
    if (dVol1 < m.x) m = float4(dVol1, 0.0, 8.0 * fAmp + 0.4, dVal);

    float dVol2 = sdFractalBox(p, float3(0.3, 5.0, 0.1)) / s;
    if (dVol2 < m.x) m = float4(dVol2, 0.0, 22.0 * fAmp + 0.6, dVal);

    return m;
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord / uRes) - 0.5;
    uv.x *= uRes.x / max(uRes.y, 1.0);

    float sig = uMeta.z;
    float beatVal = (uTime * 114.0 / 60.0);
    float3 ro = float3(0.0, 0.0, uTime * 0.85 + uAudioTime * 0.45);
    float3 ray = float3(uv, 1.0);
    ray.xy = rot2v(ray.xy, 6.2831853 * 2.313 * floor(beatVal));
    ray = normalize(ray);

    float sWave0 = abs(sampleWave(0.02)) * (0.55 + 0.45 * sig) + 0.25 * (1.0 - sig);
    float3 col = float3(0.0, 0.0, 0.0);
    float t = 0.0;
    for (int i = 0; i < 20; ++i) {
        float3 p = ro + ray * t;
        float4 m = mapFractalBeat(p, sWave0, sig);
        float d = m.x;
        if (m.y > 0.5) {
            t += d;
            if (d < 0.015) {
                col += 0.030 * (float)i;
                break;
            }
        } else {
            t += abs(d) * 0.65 + 0.025;
            float3 pCol = float3(0.5, 0.5, 0.5) + float3(0.5, 0.5, 0.5) * cos(6.2831853 * (m.w + float3(0.0, 0.33, 0.67)));
            col += clamp(0.0009 * pCol * m.z / max(abs(d), 0.004), 0.0, 0.42);
        }
        if (t > 3.5) break;
    }

    float2 uv2 = clamp(abs(uv), 0.0, 1.0);
    float wave = (sampleSpec(clamp(uv2.x * 0.85, 0.01, 0.96)) * (0.45 + 0.55 * sig)) - uv2.y;
    col = lerp(float3(0.0, 0.0, 0.0), col, exp(-0.85 * t));

    float bMod = glmod(beatVal, 4.0);
    float3 waveAdd = float3(0.0, 0.0, 0.0);
    if (bMod < 1.0) {
        waveAdd = float3(1.0, 1.0, 1.0) * max(wave, 0.0) * 1.4;
    } else if (bMod < 2.0) {
        waveAdd = float3(0.85, 0.95, 1.0) * clamp(-wave * 3.5, 0.0, 0.45);
    } else if (bMod < 3.0) {
        float2 ur = rot2v(uv, 6.2831853 * exp(-8.0 * frac(beatVal)) * 0.25);
        float dm = glmod((abs(ur.x) + abs(ur.y)) * 4.0, 0.5);
        float th = exp(-4.0 * frac(beatVal));
        waveAdd = (dm < th) ? float3(0.45, 0.85, 1.0) * clamp(-wave * 2.5, 0.0, 0.40) : float3(1.0, 0.55, 0.85) * max(wave, 0.0) * 1.4;
    } else {
        waveAdd = float3(0.55, 0.95, 1.0) * max(wave, 0.0) * 1.8;
    }

    col += waveAdd * (0.45 + 0.55 * uAudio.w);
    col = col / (1.0 + col * 0.35);
    return float4(col, 1.0);
}
)HLSL";

// Scene 49: Snowflake Fractal (Shadertoy msVBRc by carel_s - fast GPU edition)
inline constexpr const char* kSceneSnowflakeFractal = R"HLSL(
float sdSnowflake(float2 p, float r) {
    const float k = 1.7320508;
    p.x = abs(p.x) - r;
    p.y = p.y + r / k;
    if (p.x + k * p.y > 0.0) p = float2(p.x - k * p.y, -k * p.x - p.y) * 0.5;
    p.x -= clamp(p.x, -2.0 * r, 0.0);

    for (int i = 0; i < 3; ++i) {
        p = abs(p) - r;
        p *= 0.5;
        p = rot2v(p, 1.04719755);
    }
    return -length(p) * (p.y >= 0.0 ? 1.0 : -1.0);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv0 = (fragCoord / uRes) * 2.0 - 1.0;
    uv0.x *= uRes.x / max(uRes.y, 1.0);

    float sig = uMeta.z;
    float energy = clamp(uMeta.x * 0.65 * (0.6 + 0.5 * sig) + 0.32 * (1.0 - sig), 0.05, 1.0);
    float lows = clamp(uAudio.x * 0.70 * (0.6 + 0.5 * sig) + 0.30 * (1.0 - sig), 0.05, 1.0);

    float rad = dot(uv0, uv0) * 0.24;
    float fft = sampleSpec(clamp(rad * 0.90, 0.005, 0.98)) * (0.65 + 0.55 * sig) + 0.28 * (1.0 - sig);

    float3 col = float3(smoothstep(0.0, 0.7, fft), smoothstep(0.0, 0.7, fft), smoothstep(0.0, 0.7, fft));
    col *= palette(rad + uTime * 0.03,
                   float3(0.52, 0.52, 0.52),
                   float3(0.50, 0.50, 0.50),
                   float3(1.00, 1.00, 1.00),
                   float3(0.067, 0.350, 0.683));

    float sph = smoothstep(0.2, 1.0, abs(length(uv0 * lows) - 1.8));
    float tri = abs(sdSnowflake(uv0, 0.30 * energy * (60.0 / 78.0)));
    tri = smoothstep(0.0, 1.0, tri);
    tri = abs(sin(95.0 * tri + sin(0.45 * uTime) * 1.8) / 95.0);
    float glow = clamp((energy * 0.022) / max(tri, 0.004), 0.0, 3.2);

    float3 finalCol = col * sph * glow;
    finalCol = finalCol / (finalCol + float3(1.0, 1.0, 1.0));
    finalCol = pow(max(finalCol, 0.0), float3(0.4545, 0.4545, 0.4545));
    return float4(finalCol, 1.0);
}
)HLSL";

// Scene 50: Polar Wave Scope (Shadertoy 4sKBDW by sujay)
inline constexpr const char* kScenePolarWaveScope = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 ab = fragCoord / uRes;
    float2 p = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float rad = length(p);
    float fft = sampleSpec(clamp(rad * 0.55, 0.01, 0.96)) * (0.72 + 0.50 * sig)
              + (0.35 + 0.25 * sin(rad * 16.0 - uTime * 3.0)) * (1.0 - sig);
    float wave = 0.5 + 0.42 * sampleWave(ab.x) * (0.45 + 0.65 * sig);
    float fftX = sampleSpec(clamp(ab.x * 0.88, 0.01, 0.96)) * (0.72 + 0.50 * sig)
               + (0.30 + 0.20 * sin(ab.x * 12.0 - uTime * 2.2)) * (1.0 - sig);

    float3 col = float3(smoothstep(0.0, 1.0, fft) * fft,
                        smoothstep(0.0, 1.0, fft) * fft,
                        smoothstep(0.0, 1.0, fft) * fft);
    if (rad > 0.75) {
        col *= float3(0.4 + 0.8 * wave, 0.32, 0.38 + 0.4 * uAudio.x);
    }

    float trace = invstep(0.0, 0.018, abs(fftX - ab.y));
    float waveLine = invstep(0.0, 0.015, abs(wave - ab.y));
    col = col * float3(1.0 + trace * 28.0, 0.6 + waveLine * 1.4, 0.7 + waveLine * 2.2);
    col += float3(0.95, 0.22, 0.35) * trace * (0.45 + 0.45 * uAudio.w);
    col += float3(0.25, 0.85, 1.00) * waveLine * 0.55;

    col = col / (1.0 + col * 0.35);
    return float4(col, 1.0);
}
)HLSL";

// Scene 51: HexaFFT (Shadertoy 3tsczj by ShaderLyf)
inline constexpr const char* kSceneHexaFft = R"HLSL(
float hexDist2D(float2 p) {
    p = abs(p);
    float c = dot(p, normalize(float2(1.0, 1.7320508)));
    return max(c, p.x);
}

float4 hexTile(float2 uv) {
    float2 rep = float2(1.0, 1.7320508);
    float2 h = rep * 0.5;
    float2 a1 = float2(glmod(uv.x, rep.x), glmod(uv.y, rep.y)) - h;
    float2 b1 = float2(glmod(uv.x - h.x, rep.x), glmod(uv.y - h.y, rep.y)) - h;
    float2 gv = (dot(a1, a1) < dot(b1, b1)) ? a1 : b1;
    float x = safeAtan2(gv.x, gv.y);
    float y = 0.5 - hexDist2D(gv);
    float2 id = uv - gv;
    return float4(x, y, id.x, id.y);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float2 uv2 = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float4 h  = hexTile(uv2 * 6.0);
    float4 t1 = hexTile(uv2 * 1.5);
    float4 t2 = hexTile(uv2 * 0.75);

    float tx1 = clamp(abs(h.y) * 16.0 / 512.0, 0.005, 0.95);
    float tx2 = clamp((abs(t1.y) * 16.0 + 16.0) / 512.0, 0.005, 0.95);
    float tx3 = clamp((abs(t2.y) * 16.0 + 32.0) / 512.0, 0.005, 0.95);

    float f1 = sampleSpec(tx1) * (0.78 + 0.50 * sig) + 0.35 * (0.5 + 0.5 * sin(h.y * 18.0 - uTime * 2.4)) * (1.0 - sig);
    float f2 = sampleSpec(tx2) * (0.78 + 0.50 * sig) + 0.28 * (0.5 + 0.5 * cos(t1.y * 14.0 + uTime * 2.0)) * (1.0 - sig);
    float f3 = sampleSpec(tx3) * (0.78 + 0.50 * sig) + 0.20 * (1.0 - sig);

    float3 e2 = 0.5 + 0.5 * cos(uTime + uv.xyx + float3(h.z, 2.0, 4.0)) * 0.75;
    float2 d = abs((uv - 0.5) * 2.0);
    d = d * d;

    float cellEdge = smoothstep(0.02, 0.08, abs(h.y)) * 0.25 + 0.75;
    float3 base = float3(f1 + f2 - f3, f1 + f2 - f3, f1 + f2 - f3) - e2;
    float3 rgb = float3(base.r - d.x * 1.025, base.g + d.y * 0.125, base.b);
    rgb = clamp((base + rgb) * 0.55 * cellEdge + e2 * 0.22 * (0.3 + f1), 0.0, 1.3);
    rgb = rgb / (1.0 + rgb * 0.25);
    return float4(rgb, 1.0);
}
)HLSL";

// Scene 52: Cyan Gold Sunburst (Shadertoy tccXR2 by mickaellherminez)
inline constexpr const char* kSceneCyanGoldSunburst = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    uv = rot2v(uv, uTime * 0.10 + uAudioTime * 0.05);

    float dist = length(uv);
    float angle = safeAtan2(uv.y, uv.x) + 3.14159265;
    float angleNorm = angle / 6.2831853;

    float barCount = 32.0;
    float barIndexF = angleNorm * barCount;
    float barIdx = floor(barIndexF);
    float barFrac = frac(barIndexF);

    float idx1 = glmod(barIdx, barCount) / barCount;
    float idx2 = glmod(barIdx + 1.0, barCount) / barCount;
    float f1 = sampleSpec(clamp(idx1 * 0.85 + 0.01, 0.01, 0.96));
    float f2 = sampleSpec(clamp(idx2 * 0.85 + 0.01, 0.01, 0.96));

    float barHeight = lerp(f1, f2, smoothstep(0.3, 0.7, barFrac)) * (0.75 + 0.45 * sig)
                    + (0.25 + 0.18 * sin(barIdx * 0.45 - uTime * 2.5)) * (1.0 - sig);
    barHeight = min(pow(max(barHeight, 1e-4), 0.70) * 1.45, 1.05);
    barHeight *= 1.0 + 0.10 * sin(uTime * 6.0 + barHeight * 10.0) + 0.12 * uAudio.w;

    float innerCircle = 0.15;
    float barStart = 0.20;
    float barEnd = 0.62;
    float barEndDist = barStart + barHeight * (barEnd - barStart);

    float xBar = sin(angleNorm * 3.14159265 * barCount + 1.5707963) + 1.0;
    float barWidth = 1.15;
    float barMask = smoothstep(0.0, barWidth * 0.25, xBar) * invstep(barWidth * 0.75, barWidth, xBar);
    float innerMask = smoothstep(innerCircle - 0.02, innerCircle + 0.02, dist);
    float outerMask = invstep(barEndDist - 0.02, barEndDist + 0.02, dist);
    float mainBar = barMask * innerMask * outerMask;

    float3 lowCol = float3(0.20, 0.80, 1.00);
    float3 midCol = float3(1.00, 0.30, 0.80);
    float3 highCol = float3(0.90, 0.70, 0.10);
    float3 barColor = lerp(lowCol, midCol, smoothstep(0.0, 0.4, angleNorm));
    barColor = lerp(barColor, highCol, smoothstep(0.6, 1.0, angleNorm));
    barColor += float3(0.3, 0.3, 0.3) * (barHeight * barHeight);

    float dGlow = abs(dist - barEndDist);
    float glowEffect = (barHeight * 0.50) / (1.0 + (dGlow * dGlow) / 0.0025) * barMask;

    float centerGlow = invstep(0.0, innerCircle * 1.5, dist);
    centerGlow *= centerGlow;

    float radialLines = smoothstep(0.8, 1.0, sin(angleNorm * 3.14159265 * barCount * 2.0) * 0.1 + 0.9);

    float3 col = float3(0.04, 0.04, 0.09);
    col = lerp(col, lowCol * 0.35, centerGlow);
    col = lerp(col, barColor, mainBar);
    col += barColor * glowEffect;
    col *= radialLines;

    col = pow(max(col, 0.0), float3(0.9, 0.9, 0.9));
    float luma = dot(col, float3(0.299, 0.587, 0.114));
    col = lerp(float3(luma, luma, luma), col, 1.2);
    col *= invstep(1.15, 2.20, dist) * 0.55 + 0.45;
    return float4(col, 1.0);
}
)HLSL";

// Scene 53: Prism Singularity (Shadertoy fXV3zd by OneHung - 8-scene medley)
inline constexpr const char* kScenePrismSingularity = R"HLSL(
float psWrapA(float x) { return safeAtan2(sin(x), cos(x)); }
float3 psHue(float h) { return 0.5 + 0.5 * cos(6.2831853 * (h + float3(0.0, 0.33, 0.67))); }
float3 psPal(float i) {
    float m = glmod(floor(i), 7.0);
    if (m < 1.0) return float3(0.15, 1.0, 0.15);
    if (m < 2.0) return float3(1.0, 0.55, 0.05);
    if (m < 3.0) return float3(0.20, 0.35, 1.0);
    if (m < 4.0) return float3(1.0, 0.08, 0.75);
    if (m < 5.0) return float3(1.0, 0.9, 0.1);
    if (m < 6.0) return float3(0.0, 0.9, 1.0);
    return float3(0.7, 0.2, 1.0);
}
float3 psHueRot(float3 c, float a) {
    float3 k = float3(0.57735, 0.57735, 0.57735);
    float ca = cos(a);
    return c * ca + cross(k, c) * sin(a) + k * dot(k, c) * (1.0 - ca);
}
float psFft(float x, float silent) {
    x = clamp(x, 0.004, 0.996);
    float f = sampleSpec(x);
    float bt = pow(sin(uTime * 6.2831853) * 0.5 + 0.5, 6.0);
    float fb = bt * (1.0 - x) * 0.9 + (sin(x * 20.0 + uTime * 5.0) * 0.15 + 0.35) * (1.0 - x * 0.5);
    return lerp(f, fb, silent);
}
float psWave(float x, float silent) {
    x = clamp(x, 0.004, 0.996);
    float w = 0.5 + 0.5 * sampleWave(x);
    float fb = 0.5 + 0.22 * sin(x * 43.9823 + uTime * 4.0) * sin(x * 12.5664 - uTime * 1.3);
    return lerp(w, fb, silent);
}
float psShock(float r, float t, float speed) {
    float sw = 0.0;
    for (int i = 0; i < 3; ++i) {
        float ph = frac(t * speed + (float)i / 3.0);
        sw += exp(-abs(r - ph * 1.7) / 0.012) * (1.0 - ph);
    }
    return sw;
}
float3 psFlower(float2 uv, float t, float p, float v, float4 st) {
    float r = max(length(uv), 1e-4), a = safeAtan2(uv.y, uv.x);
    float af = a + t * 0.15 * (v > 0.5 ? 1.0 : -1.0);
    float twist = 0.22 + 0.28 * sin(t * 0.3 + v * 6.0);
    float ang = af + twist * log(r);
    float u = ang / 6.2831853, uf = af / 6.2831853;
    float fc = abs(frac(uf) * 2.0 - 1.0);
    float m = pow(max(psFft(0.02 + fc * 0.5, st.x), 1e-4), 1.4) * 1.4;
    float N = floor(70.0 + 60.0 * v);
    float bi = floor(u * N);
    float bar = invstep(0.30, 0.50, abs(frac(u * N) - 0.5));
    float depth = log(r) * 4.0 - t * (0.7 + st.z * 0.5);
    float ri = floor(depth);
    float tick = invstep(0.30, 0.50, abs(frac(depth) - 0.5));
    float L = 0.42 + m * 1.7;
    float env = invstep(L - 0.10, L, r);
    float neon = smoothstep(0.48, 0.55, p);
    float h = frac(uf) + 0.05 * ri + 0.14 * (hash21(float2(bi, ri * 7.0)) - 0.5) + v;
    float3 c = lerp(psHue(h), psPal(hash21(float2(bi * 0.5, ri * 3.0)) * 7.0), neon);
    float3 col = c * bar * tick * env * 2.4;
    col += float3(1.0, 0.97, 0.92) * pow(max(invstep(0.0, 0.16, r), 1e-4), 2.5) * (1.4 + st.w * 1.8);
    return col * smoothstep(0.0, 0.02, r);
}
float3 psStarGate(float2 uv, float t, float p, float v, float4 st) {
    float r = max(length(uv), 1e-4), a = safeAtan2(uv.y, uv.x);
    float pts = floor(5.0 + v * 6.0);
    float star = cos(a * pts);
    float amp = psFft(abs(a) / 3.14159265 * 0.5 + 0.1, st.x);
    float rd = r - star * 0.06 * (1.0 + st.y) - amp * 0.12;
    float zt = t * 0.3 + (16.5 / 3.14159265) * sin(3.14159265 * clamp(p, -0.2, 1.2));
    float z = log(max(rd, 0.001)) * 1.8 - zt;
    float ri = floor(z), rf = frac(z);
    float3 c = psHue(ri * 0.12 + t * 0.1 + uAudio.z * 0.3 + v);
    float glow = 0.012 / (abs(rf - 0.5) + 0.010);
    float glow2 = 0.004 / (abs(frac(z * 3.0 + t * 0.5) - 0.5) + 0.008);
    float3 acc = c * glow * (1.0 + st.z * 1.5) + psHue(ri * 0.12 + 0.5 + v) * glow2 * (0.2 + uAudio.z * 1.2);
    float ray = clamp(sin(a * 32.0 + t * 2.0) * sin(a * 16.0 - t * 4.0), 0.0, 1.0);
    acc += float3(0.2, 0.8, 1.0) * (ray * ray * ray) * (st.y + 0.3) * smoothstep(0.05, 0.9, r);
    float cr = 0.07 + st.y * 0.025;
    acc *= smoothstep(cr - 0.01, cr, r);
    acc += float3(1.0, 0.95, 0.8) * 0.006 / (abs(r - cr) + 0.003);
    return acc * invstep(0.2, 1.5, r);
}
float3 psWarpField(float r, float a, float t, float N, float seedOff, float4 st) {
    float3 c = float3(0.0, 0.0, 0.0);
    float cell = floor(a / 6.2831853 * N);
    float ca = (cell + 0.5) / N * 6.2831853;
    float thin = invstep(0.0, 0.9 / N, abs(psWrapA(a - ca)));
    for (int i = 0; i < 2; ++i) {
        float seed = cell + (float)i * 57.3 + seedOff;
        float sp = 0.5 + hash21(float2(seed, 1.9)) * 1.4;
        float pr = frac(hash21(float2(seed * 1.3, 4.7)) + t * sp * 0.35);
        float rr = pr * pr * 1.9;
        float head = exp(-abs(r - rr) / 0.05);
        float tail = step(r, rr) * exp(-(rr - r) / (0.22 + st.y * 0.25));
        c += psPal(hash21(float2(seed * 2.1, 7.3)) * 7.0) * thin * (head + tail * 0.6);
    }
    return c;
}
float3 psScene(int id, float2 uv, float t, float p, float v, float4 st) {
    float3 resCol = float3(0.0, 0.0, 0.0);
    if (id == 0) {
        resCol = psFlower(uv, t, p, v, st);
    } else if (id == 1) {
        float r = length(uv), a = safeAtan2(uv.y, uv.x);
        float pp = clamp(p, 0.0, 1.0);
        float tt = t + pp * pp * pp * 17.6;
        float3 col = psWarpField(r, a + t * 0.04, tt, 140.0, 13.0 * floor(v * 9.0), st) * (1.2 + st.y * 1.5);
        float fy = max(0.0, 1.0 - abs(uv.y) * 12.0);
        float fx = max(0.0, 1.0 - abs(uv.x) * 12.0);
        float fl = fy * fy * fy + fx * fx * fx;
        col += float3(0.8, 0.9, 1.0) * fl * invstep(0.0, 0.6, r) * (0.3 + st.w * 1.2);
        col += float3(1.0, 0.95, 0.9) * pow(max(invstep(0.0, 0.25, r), 1e-4), 2.0) * (1.0 + st.w * 2.2);
        resCol = col + psHue(v + t * 0.05) * psShock(r, t, 0.5) * st.w * 1.5;
    } else if (id == 2) {
        resCol = psStarGate(uv, t, p, v, st);
    } else if (id == 3) {
        float r = length(uv), a = safeAtan2(uv.y, uv.x) + t * 0.1;
        float fa = frac(a / 6.2831853);
        float bins = 48.0 + 16.0 * floor(v * 3.0);
        float fk = (floor(fa * bins) + 0.5) / bins;
        float mir = abs(fk * 2.0 - 1.0);
        float amp = pow(max(psFft(0.02 + mir * 0.6, st.x), 1e-4), 1.5) * 0.7 * (1.0 + mir * 1.6);
        float R0 = 0.34 + st.w * 0.05;
        float barX = invstep(0.32, 0.50, abs(frac(fa * bins) - 0.5));
        float h = (r - R0) / max(amp, 0.001);
        float led = invstep(0.25, 0.50, abs(frac((r - R0) / 0.024) - 0.5));
        float3 cB = psHue(0.35 - clamp(h, 0.0, 1.0) * 0.4 + v + fk * 0.3 * step(0.5, p));
        float3 col = cB * barX * led * step(0.0, r - R0) * step(r - R0, amp) * 1.9;
        col += float3(1.0, 1.0, 1.0) * exp(-abs(r - R0 - amp - 0.012) / 0.004) * barX * 0.9;
        float rw = 0.18 + (psWave(fa, st.x) - 0.5) * 0.16 * (0.6 + st.z);
        col += psHue(v + 0.5 + t * 0.07) * 0.004 / (abs(r - rw) + 0.003);
        col += psStarGate(uv * 1.6, t, p, v, st) * 0.18;
        col += float3(1.0, 0.9, 0.8) * exp(-abs(r - R0) / 0.006) * (0.3 + st.w * 1.5);
        resCol = col * smoothstep(0.0, 0.05, r);
    } else if (id == 4) {
        float r = length(uv), a = safeAtan2(uv.y, uv.x);
        float burst = smoothstep(0.22, 0.45, p);
        float k = lerp(1.25, 2.3, burst);
        float3 tun = psFlower(uv * k, t, p, v, st) * invstep(lerp(0.9, 0.40, burst), lerp(1.2, 0.58, burst), r);
        float3 w = psWarpField(r, a + t * 0.06, t, 110.0, 0.0, st) * (1.4 + st.y) * smoothstep(0.30, 0.46, r) * burst;
        resCol = tun + w + float3(0.6, 0.9, 1.0) * psShock(r, t, 0.33) * (0.25 + st.y);
    } else if (id == 5) {
        float segs = 6.0 + 2.0 * floor(v * 3.0);
        float a = safeAtan2(uv.y, uv.x), r = length(uv);
        float s = 6.2831853 / segs;
        a = abs(glmod(a + t * 0.08, s) - s * 0.5);
        float2 q = r * float2(cos(a), sin(a)) - float2(0.25 + 0.15 * sin(t * 0.4) + st.z * 0.08, 0.0);
        q = rot2v(q, t * 0.2);
        resCol = psFlower(q * 1.4, t, p, v, st) * 0.9 + psStarGate(q * 0.9, t, p, frac(v + 0.5), st) * 0.55;
    } else if (id == 6) {
        float orb = t * 0.45 + v * 6.2831853;
        float sep = 0.46 + 0.06 * sin(t * 0.7) - clamp(p, 0.0, 1.0) * 0.28;
        float2 c1 = sep * float2(cos(orb), sin(orb));
        float r1 = length(uv - c1), r2 = length(uv + c1);
        float3 col = psFlower((uv - c1) * 3.2, t, p, 0.2, st) * invstep(0.22, 0.34, r1)
                   + psFlower((uv + c1) * 3.2, -t, p, 0.7, st) * invstep(0.22, 0.34, r2);
        col += float3(0.6, 0.9, 1.0) * (psShock(r1, t, 0.4) + psShock(r2, t + 0.5, 0.4)) * (0.2 + st.y * 0.7);
        resCol = col + psWarpField(length(uv), safeAtan2(uv.y, uv.x) + t * 0.1, t, 90.0, 7.0, st) * 0.35;
    } else {
        float r = max(length(uv), 0.02), a = safeAtan2(uv.y, uv.x);
        float z = 0.6 / r + t * (1.2 + st.z * 0.6);
        float ang = a / 6.2831853 * 24.0 + t * 0.3 + sin(z * 0.5) * 0.4 + z * 0.25 * smoothstep(0.4, 0.6, clamp(p, 0.0, 1.0));
        float dz = abs(frac(z) - 0.5) * r * r / 0.6;
        float da = abs(frac(ang) - 0.5) * 6.2831853 * r / 24.0;
        float ln = invstep(0.0, 0.010, min(dz, da));
        float fog = smoothstep(0.0, 0.6, r);
        float2 cid = float2(floor(z), floor(ang));
        float lit = step(0.72, hash21(cid + floor(t * 4.0)));
        float3 col = float3(0.85, 0.9, 1.0) * ln * fog * (0.4 + uAudio.z * 1.6);
        col += psPal(hash21(cid) * 7.0 + v * 7.0) * lit * st.w * fog * 1.4 * (1.0 - ln);
        col += float3(1.0, 0.95, 0.9) * pow(max(invstep(0.0, 0.15, length(uv)), 1e-4), 2.0) * (0.5 + st.w * 2.0);
        resCol = col;
    }
    return resCol;
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);
    float2 uv0 = uv;
    float T = uTime;

    float sig = uMeta.z;
    float gSilent = 1.0 - sig;
    float gBass = clamp((psFft(0.02, gSilent) + psFft(0.05, gSilent) + psFft(0.09, gSilent)) / 3.0 + 0.20 * uAudio.x, 0.0, 1.0);
    float gMid  = clamp((psFft(0.25, gSilent) + psFft(0.35, gSilent)) * 0.5 + 0.15 * uAudio.y, 0.0, 1.0);
    float gKick = clamp(pow(gBass, 3.2) * 1.4 + 0.35 * uAudio.w, 0.0, 1.0);
    float4 st = float4(gSilent, gBass, gMid, gKick);

    float sTime = T / 9.0;
    float k = floor(sTime);
    float p = frac(sTime);
    float tr = smoothstep(1.0 - 1.6 / 9.0, 1.0, p);

    uv = rot2v(uv, T * 0.05 + 0.35 * sin(T * 0.07) + gBass * 0.08);
    uv *= 1.0 - gKick * 0.08;
    uv += 0.025 * float2(sin(T * 0.31), cos(T * 0.23));

    int idA = (int)glmod(k * 3.0 + floor(k / 8.0), 8.0);
    float3 col = psScene(idA, uv, T, p, hash21(float2(k + 0.37, 1.7)), st);

    if (tr > 0.001) {
        float rad = tr * 2.4 - 0.15;
        float edge = exp(-abs(length(uv0) - rad) / 0.04);
        col += psHue(T * 0.1 + k * 0.3) * edge * (0.8 + gKick * 1.6) * (1.0 - tr) * tr * 4.0;
    }

    col = max(psHueRot(col, gKick * 2.4 + sin(T * 0.05) * 0.4), 0.0);
    col += col * gKick * 0.35 + col * col * 0.15;
    col = 1.0 - exp(-col * 1.35);
    col *= invstep(0.65, 2.25, length(uv0)) * 0.60 + 0.40;
    return float4(max(col, 0.0), 1.0);
}
)HLSL";

// Scene 54: Infernal Spectrum (Shadertoy WfyczG by madrune)
inline constexpr const char* kSceneInfernalSpectrum = R"HLSL(
float3 fireSpecGrad(float t) {
    t = clamp(t, 0.0, 1.0);
    float x = pow(max(t, 1e-4), 1.25);
    float3 c0 = float3(0.0, 1.0, 0.0);
    float3 c1 = float3(0.6, 1.0, 0.0);
    float3 c2 = float3(1.0, 1.0, 0.0);
    float3 c3 = float3(1.0, 0.5, 0.0);
    float3 c4 = float3(1.0, 0.0, 0.0);
    float3 c5 = float3(0.4, 0.0, 0.0);
    float seg = x * 5.0;
    float i = floor(seg);
    float f = frac(seg);
    if (i < 1.0) return lerp(c0, c1, f);
    if (i < 2.0) return lerp(c1, c2, f);
    if (i < 3.0) return lerp(c2, c3, f);
    if (i < 4.0) return lerp(c3, c4, f);
    return lerp(c4, c5, f);
}

float3 demonFireShimmer(float3 base, float t, float tm) {
    float s = abs(sin(t * 18.0 + tm * 2.0) * cos(t * 11.0 - tm * 1.1));
    s = pow(max(s, 1e-4), 1.7);
    float3 col = base * float3(1.0 + s * 0.20, 1.0 + s * 0.12, 1.0 - s * 0.08) + s * 0.20;
    return clamp(col, 0.0, 1.0);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float sig = uMeta.z;

    float N = 128.0;
    float barIndex = floor(uv.x * N);
    float fx = clamp(barIndex / N * 0.85, 0.005, 0.96);

    float sVal = sampleSpec(fx) * (0.78 + 0.45 * sig)
               + (0.28 + 0.18 * sin(fx * 16.0 - uTime * 2.5)) * (1.0 - sig);
    float sSlow = sampleSpecSlow(fx) * (0.78 + 0.45 * sig)
                + (0.34 + 0.18 * sin(fx * 16.0 - uTime * 2.5)) * (1.0 - sig);
    float amp = clamp(sVal * 0.88 + 0.08 * uAudio.w, 0.04, 0.94);
    float peak = clamp(sSlow * 0.88 + 0.10 * uAudio.w, 0.05, 0.97);

    float cellX = frac(uv.x * N);
    if (cellX < 0.18) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    float bg = pow(max(sVal, 1e-4), 0.4);
    float3 bgCol = lerp(float3(0.04, 0.04, 0.04), float3(0.11, 0.06, 0.05), bg);

    float heightMask = invstep(amp - 0.01, amp + 0.01, uv.y);
    float t = clamp(uv.y / max(amp, 0.001), 0.0, 1.0);
    float3 fire = fireSpecGrad(t);
    float3 barCol = demonFireShimmer(fire, t, uTime) * heightMask * smoothstep(0.0, 0.02, amp - uv.y);

    float peakDot = invstep(0.0, 0.006, abs(uv.y - peak));
    float3 dotCol = float3(1.0, 0.95, 0.8) * peakDot;

    float glow = exp(-20.0 * abs(uv.y - amp));
    float3 glowCol = demonFireShimmer(fire, t, uTime) * glow * 0.28;

    float ry = 1.0 - uv.y;
    float rMask = smoothstep(0.0, 0.35, ry) * 0.35;
    float rt = clamp(ry / max(amp, 0.001), 0.0, 1.0);
    float3 refl = demonFireShimmer(fireSpecGrad(rt), rt, uTime) * rMask;

    float3 col = bgCol + barCol + dotCol + glowCol + refl;
    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 55: Polar Ring Scope (Shadertoy WXGBDm by masev18)
inline constexpr const char* kScenePolarRingScope = R"HLSL(
float3 prsHsv2Rgb(float h) {
    float4 K = float4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    float3 p = abs(frac(float3(h, h, h) + K.xyz) * 6.0 - K.www);
    return clamp(p - K.xxx, 0.0, 1.0);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float a = -safeAtan2(uv.y, uv.x) - 1.5707963;
    float pr = length(uv);
    float angle = glmod(a, 6.2831853) / 6.2831853;
    angle = angle * 1.1 - 0.05;

    float fx = clamp(angle * 0.90, 0.005, 0.96);
    float fft = sampleSpec(fx) * (0.72 + 0.48 * sig)
              + (0.28 + 0.16 * sin(angle * 16.0 - uTime * 2.4)) * (1.0 - sig);
    float wave = (0.5 + 0.45 * sampleWave(fx) * (0.45 + 0.65 * sig));

    float s = 0.015;
    float s2 = 0.005;
    float w = 0.02 + fft * 0.022;
    float r = 0.16 + fft * 0.48 + 0.04 * uAudio.w;
    float r2 = 0.045 + wave * 0.11;

    float cMask = invstep(r + w, r + w + s, pr);
    float cMaskIn = invstep(r - w - s, r - w, pr);
    float cMaskW = invstep(r2, r2 + s2, pr);
    float cMaskWIn = invstep(r2 - s2, r2, pr);

    float mask = clamp(((cMask - cMaskIn) + (cMaskW - cMaskWIn))
                       * smoothstep(0.0, s, angle) * invstep(1.0 - s, 1.0, angle), 0.0, 1.0);

    float3 backA = float3(0.43, 0.49, 0.66);
    float3 backB = float3(0.18, 0.07, 0.21);
    float3 back = lerp(backB, backA, clamp((1.0 - pr * 0.72) * 0.5, 0.0, 1.0));
    float3 outCol = lerp(back, prsHsv2Rgb(angle + uTime * 0.02), mask);
    return float4(outCol, 1.0);
}
)HLSL";

// Scene 56: Fractal Music (Shadertoy Xs3yDH by Aj_)
inline constexpr const char* kSceneFractalMusic = R"HLSL(
float nearestMultFM(float v, float of) {
    float m = glmod(v, of);
    float s = (of * 0.5 - m >= 0.0) ? 1.0 : -1.0;
    v -= m * s;
    return v - glmod(v, of);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / (max(uRes.x, uRes.y) * 0.70);
    float l = length(uv);
    float sig = uMeta.z;

    float sl  = sampleSpec(0.01) * 1.00;
    float sl2 = sampleSpec(0.25) * 0.55;
    float sm  = sampleSpec(0.50) * 0.25;
    float sm2 = sampleSpec(0.75) * 0.25;
    float sh  = sampleSpec(0.95) * 0.25;
    float st  = (sl + sl2 + sm + sm2 + sh) * (0.55 + 0.55 * sig)
              + (0.45 + 0.22 * sin(uTime * 1.4)) * (1.0 - sig);

    float divAng = 24.0 * 6.2831853 / 360.0;
    float circRad = 0.23;
    float rat = 0.045 / circRad;
    float sCircRad = circRad * rat;
    float ds = (2.0 + 1.4 * st) * rat;

    float2 center = float2(0.0, 0.0);
    float3 col = float3(0.0, 0.0, 0.0);
    for (int i = 0; i < 32; ++i) {
        if (sCircRad < 1e-4) break;
        float2 p = uv - center;
        float ang = nearestMultFM(safeAtan2(p.y, p.x), divAng);
        center += (sCircRad / rat) * float2(cos(ang), sin(ang));
        float dist = length(uv - center);
        if (dist <= sCircRad) {
            float tPal = frac(dist / max(sCircRad, 1e-4) + st + l);
            float3 pal = 0.5 + 0.5 * cos(6.2831853 * (tPal + float3(0.0, 1.0, 2.0) / 3.0));
            col += 15.0 * dist * pal;
        }
        sCircRad *= ds;
    }

    col = col / (1.0 + col * 0.35);
    return float4(col, 1.0);
}
)HLSL";

// Scene 57: Chromatic Resonance (Shadertoy tlySzm by PixelPhil)
inline constexpr const char* kSceneChromaticResonance = R"HLSL(
float resHash2(float2 p) {
    p = float2(glmod(p.x, 1456.2346), glmod(p.y, 1456.2346));
    float3 p3 = frac(float3(p.x, p.y, p.x) * float3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 19.19);
    return frac((p3.x + p3.y) * p3.z);
}

float resNoise2(float2 uv) {
    float2 corner = floor(uv);
    float c00 = resHash2(corner + float2(0.0, 0.0));
    float c01 = resHash2(corner + float2(0.0, 1.0));
    float c11 = resHash2(corner + float2(1.0, 1.0));
    float c10 = resHash2(corner + float2(1.0, 0.0));
    float2 d = frac(uv);
    float2 mu = (1.0 - cos(d * 3.14159265)) * 0.5;
    float a = lerp(c00, c10, mu.x);
    float b = lerp(c01, c11, mu.x);
    return lerp(a, b, mu.y);
}

float resLine(float2 uv, float t, float scroll) {
    float ax = abs(uv.x);
    uv.y *= 0.5 + ax * ax * 0.3;
    uv.x += uTime * scroll;

    float n1 = resNoise2(float2(uv.x * 0.6, t * 0.2)) - 0.5;
    float n2 = (resNoise2(float2((uv.x + 0.5) * 0.6, (t + 10.0) * 0.2)) - 0.5) * 2.0;

    float ay = abs(uv.y - n1);
    float lum = invstep(0.00, 0.025, ay) * 1.45 + invstep(0.00, 1.50, ay) * 0.10;
    float r = (uv.y - n1) / (n2 - n1 + (n2 >= n1 ? 1e-4 : -1e-4));
    float h = clamp(1.0 - r, 0.0, 1.0);
    if (r > 0.0) lum = max(lum, h * h * 0.7);
    return lum;
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);
    float xWave = fragCoord.x / uRes.x;
    float sig = uMeta.z;

    float react = 0.28 * (0.45 + 0.65 * sig) + 0.08 * uAudio.x;
    float w0 = sampleWave(xWave * 0.20 + 0.00) * sin(uTime * 0.20 + 0.0) * react;
    float w1 = sampleWave(xWave * 0.20 + 0.20) * sin(uTime * 0.20 + 0.5) * react;
    float w2 = sampleWave(xWave * 0.20 + 0.40) * sin(uTime * 0.20 + 1.0) * react;
    float w3 = sampleWave(xWave * 0.20 + 0.60) * sin(uTime * 0.20 + 1.5) * react;
    float w4 = sampleWave(xWave * 0.20 + 0.80) * sin(uTime * 0.20 + 2.0) * react;

    float tAnim = uTime + uAudioTime * 0.25;
    float lum = resLine(uv * float2(2.0, 1.0) + float2(0.00, w0), tAnim * 0.30 + 0.00,   0.10) * 0.60;
    lum      += resLine(uv * float2(1.5, 0.9) + float2(0.33, w1), tAnim * 0.50 + 45.0,   0.15) * 0.50;
    lum      += resLine(uv * float2(1.3, 1.2) + float2(0.66, w2), tAnim * 0.40 + 67.3,   0.20) * 0.30;
    lum      += resLine(uv * float2(1.5, 1.15)+ float2(0.80, w3), tAnim * 0.77 + 1235.4, 0.23) * 0.43;
    lum      += resLine(uv * float2(1.5, 1.15)+ float2(0.80, w4), tAnim * 0.77 + 456.4,  0.30) * 0.25;

    float ax = abs(uv.x);
    lum += ax * ax * 0.05;

    float x = uv.x * 1.2 + uTime * 0.20;
    float3 hue = (sin(float3(x, x + 2.0943951, x + 4.1887902)) + 1.0) * 0.70;

    float thres = 0.70;
    float3 col;
    if (lum < thres) {
        col = hue * (lum / thres);
    } else {
        col = 1.0 - ((1.0 - (lum - thres)) * (1.0 - hue));
    }
    col = clamp(col, 0.0, 1.25);
    col = col / (1.0 + col * 0.22);
    return float4(col, 1.0);
}
)HLSL";

// Scene 58: Sound Flower (Shadertoy Msf3Dn by iq)
inline constexpr const char* kSceneSoundFlower = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float minDim = max(min(uRes.x, uRes.y), 1.0);
    float2 uv = (2.0 * fragCoord - uRes) / minDim;
    float sig = uMeta.z;

    float r = length(uv);
    float a = safeAtan2(uv.x, uv.y);

    float uAng = clamp(abs(a) / 3.14159265 * 0.90 + 0.02, 0.005, 0.98);
    float rawWave = 0.5 + 0.45 * sampleWave(uAng) * (0.55 + 0.65 * sig)
                  + (0.18 * sin(abs(a) * 5.0 - uTime * 2.4)) * (1.0 - sig);
    float specBoost = sampleSpec(clamp(uAng * 0.65, 0.01, 0.95)) * 0.22 * (0.5 + 0.6 * sig);
    float t = clamp(2.6 * sqrt(abs(rawWave - 0.5) + 0.015) + specBoost + 0.14 * uAudio.x, 0.18, 1.85);

    float f = 0.0;
    if (r < t) f = 1.0 - r / max(t, 1e-4);
    float rim = exp(-abs(r - t) * 14.0) * (0.20 + 0.35 * uAudio.w);
    float3 col = pow(max(float3(f, f, f), 1e-5), float3(1.5, 1.1, 0.8));
    col += float3(1.0, 0.72, 0.38) * rim;
    col += float3(0.06, 0.03, 0.01) * exp(-r * 1.4) * (0.35 + 0.65 * uAudio.x);
    col = col / (1.0 + col * 0.20);
    return float4(col, 1.0);
}
)HLSL";

// Scene 59: Particles Dance (Shadertoy MdfBz7 by MatHack - fast 2D GPU edition)
inline constexpr const char* kSceneParticlesDance = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uvNorm = fragCoord / uRes;
    float2 uv = (uvNorm - 0.5);
    uv.x *= uRes.x / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float3 col = float3(0.0, 0.0, 0.0);
    for (int i = 0; i < 28; ++i) {
        float fi = (float)i;
        float f1 = glmod(fi * 0.101213, 0.28);
        float fft1 = sampleSpec(clamp(f1 * 3.1, 0.01, 0.96)) * (0.72 + 0.48 * sig)
                   + (0.28 + 0.18 * sin(fi * 0.7 - uTime * 2.5)) * (1.0 - sig);
        fft1 = clamp(fft1 + 0.16 * uAudio.w, 0.06, 1.15);

        float pa = hash21(float2(fi, 3.17)) * 6.2831853 + uTime * (0.08 + 0.06 * frac(fi * 0.37)) * (((uint)i % 2u == 0u) ? 1.0 : -1.0);
        float pr = fft1 * (0.14 + 0.42 * frac(fi * 0.618));
        float2 c1 = float2(cos(pa), sin(pa)) * pr;
        float2 c2 = float2(cos(pa + 0.24), sin(pa + 0.24)) * (fft1 * 0.14 * frac(fi * 0.271 + 0.3));

        float d1 = length(uv - c1);
        float d2 = length(uv - c1 - c2);
        float k1 = 0.024 + d1 * 15.0;
        float k2 = 0.020 + d2 * 22.0;
        float b1 = 1.0 / (k1 * k1);
        float b2 = 1.0 / (k2 * k2);

        float3 pCol = float3(0.45 + 0.55 * fft1, 0.32 + 0.40 * sin(fi * 0.6 + uTime * 0.5), clamp(fft1 + 0.45, 0.35, 1.0));
        col += pCol * (b1 * 0.045 + b2 * 0.065) * (0.65 + 0.85 * fft1);
    }

    float grid = clamp(sin(length(uv.y - 0.5) * (60.0 * length(uv.y + 0.5)))
                     * sin(length(uv.x + 0.5) * (60.0 * length(uv.x - 0.5))), 0.0, 1.0);
    col += col * grid * 0.65 + float3(0.025, 0.012, 0.045) * exp(-length(uv) * 1.8);
    col = col / (1.0 + col * 0.30);
    return float4(col, 1.0);
}
)HLSL";

// Scene 60: Crimson Aura (Shadertoy XdfcWl by python273)
inline constexpr const char* kSceneCrimsonAura = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float2 cUv = (uv - 0.5) * float2(aspect, 1.0);
    float dist = length(cUv) * 1.45;
    float a = (safeAtan2(uv.y - 0.5, abs(uv.x - 0.5)) + 1.5707963) / 3.14159265;

    float c0 = sampleSpec(clamp(a * 0.90, 0.01, 0.96)) * (0.72 + 0.48 * sig)
             + (0.28 + 0.18 * sin(a * 14.0 - uTime * 2.4)) * (1.0 - sig);
    c0 = clamp(c0 * (0.85 + 0.35 * uAudio.x + 0.25 * uAudio.w), 0.08, 1.05);

    float3 col = float3(1.0, 0.12 + 0.25 * uAudio.z, c0);
    if (dist >= c0) {
        col *= (c0 / max(dist, 1e-4)) * 0.55;
    } else {
        col *= 0.85 + 0.35 * exp(-abs(dist - c0) * 12.0);
    }
    col = col / (1.0 + col * 0.28);
    return float4(col, 1.0);
}
)HLSL";

// Scene 61: All Night (Shadertoy 3lsXRf by alyd)
inline constexpr const char* kSceneAllNight = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 baseUv = fragCoord / uRes;
    float aspect = uRes.x / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float2 pos = (baseUv - 0.5) * float2(aspect, 1.0);
    float radialdist = max(length(pos), 1e-4);

    float totalSound = sampleSpec(0.02) * (0.65 + 0.55 * sig) + 0.32 * (1.0 - sig);
    float freqBin = clamp(floor(10000.0 * pow(radialdist, 2.0 + totalSound)) / 10000.0, 0.0, 0.98);
    float sound = sampleSpec(clamp(1.0 - freqBin, 0.01, 0.98)) * (0.70 + 0.50 * sig) + 0.25 * (1.0 - sig);

    float t0 = uTime + sound;
    float2 uv0 = baseUv + (pos / radialdist) * sin(t0) * sin(radialdist * 9.0 - t0 * 2.0);
    float rChan = clamp(0.024 / max(length(abs(uv0 - 0.5 - 0.2 * sin(t0))), 0.005), 0.0, 3.0);

    float t2 = uTime + 1.15 * sound + 0.65 * uAudioTime * 0.15;
    float2 uv2 = baseUv + (pos / radialdist) * sin(t2) * sin(radialdist * 9.0 - t2 * 2.0);
    float bGlow = clamp(0.024 / max(length(abs(uv2 - 0.5 - 0.2 * sin(t2))), 0.005), 0.0, 3.0);

    float3 col = float3(rChan * 0.95 + bGlow * 0.45, 0.12 * (rChan + bGlow), bGlow * 1.35 + 0.25 * rChan);
    col = col / (1.0 + col * 0.32);
    return float4(col, 1.0);
}
)HLSL";

// Scene 62: Halo Rainbow (Shadertoy fsK3RD by Peace)
inline constexpr const char* kSceneHaloRainbow = R"HLSL(
float3 haloHsv2Rgb(float3 c) {
    float4 K = float4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    float3 p = abs(frac(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * lerp(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uvn = (fragCoord / uRes) * 2.0 - 1.0;
    uvn.x *= uRes.x / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float r = length(uvn);
    float angle = safeAtan2(uvn.x, uvn.y);
    float angleNorm = angle / 3.14159265;

    float innerHalo = pow(max(1.0 - abs(r - 0.60), 0.0), 8.0) * 2.0;
    innerHalo *= innerHalo;
    float outerHalo = pow(max(r, 0.0), 4.0) * 0.24;
    float halo = innerHalo + outerHalo;

    float xBase = abs(angleNorm) * 0.90;
    float freq = 0.0;
    for (int k = -3; k <= 3; ++k) {
        freq += sampleSpec(clamp(xBase + (float)k * 0.015, 0.005, 0.97));
    }
    freq = (freq / 7.0) * (0.75 + 0.55 * sig) + (0.38 + 0.18 * sin(abs(angleNorm) * 12.0 - uTime * 2.4)) * (1.0 - sig);
    freq = clamp(freq + 0.18 * uAudio.w, 0.10, 1.25);

    float3 col = halo * haloHsv2Rgb(float3(frac(angleNorm * 0.5 + 0.5 - uTime * 0.10), 1.0, 1.0)) * freq;
    col = col * col;
    col += max(length(col) / 1.7320508 - 1.0, 0.0);
    col = col / (1.0 + col * 0.28);
    return float4(col, 1.0);
}
)HLSL";

// Scene 63: Synesthetic Rings (Shadertoy Wt2cWR by isaacchurchill)
inline constexpr const char* kSceneSynestheticRings = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord / uRes) * 2.0 - 1.0;
    uv.x *= uRes.x / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float sSpec = sampleSpec(frac(uTime * 0.12)) * (0.55 + 0.55 * sig) + 0.35 * (1.0 - sig);
    float circleRadii = clamp(0.18 + sSpec * 0.42 + uAudio.x * 0.18 + uAudio.w * 0.08, 0.16, 0.72);
    float ringSpread = 0.35;
    float circleSpread = 0.20;

    int intersections = 0;
    float closestDist = 999.9;
    float tAnim = uTime * 0.85 + uAudioTime * 0.18;

    for (int j = 0; j < 4; ++j) {
        float theta = ((float)j / 4.0) * 6.2831853 + tAnim;
        float2 ringCenter = uv + float2(sin(theta), cos(theta)) * ringSpread;
        for (int i = 0; i < 16; ++i) {
            float theta2 = ((float)i / 16.0) * 6.2831853 - tAnim * 0.2;
            float2 cPos = ringCenter + float2(sin(theta2), cos(theta2)) * circleSpread;
            float dist = length(cPos) - circleRadii;
            closestDist = min(abs(dist), closestDist);
            if (dist < 0.0) intersections++;
        }
    }

    float3 col = float3(0.32, 0.34, 0.40);
    if (intersections > 2) {
        float f = ((float)intersections + 2.0) * 0.09 * 6.2831853;
        col = clamp(float3(sin(f + 2.0), sin(f + 1.0), sin(f)) * 0.85 + 0.25, 0.0, 1.2);
        col /= log(closestDist * 90.0 + exp(0.65));
    } else {
        col /= log(closestDist * 12.0 + exp(0.70));
        col.b += (sin(closestDist * 130.0) + 1.0) * 0.09 / (closestDist * 12.0 + 1.0);
    }
    col = clamp(col * 1.25, 0.0, 1.0);
    return float4(col, 1.0);
}
)HLSL";

// Scene 64: LED Disco Globe (Shadertoy dstyRl by bhxj - standalone analytic sphere + neon env)
inline constexpr const char* kSceneLedDiscoGlobe = R"HLSL(
float3 discoEnvCubemap(float3 d) {
    d = normalize(d);
    float3 a = palette(d.y * 0.45 + d.x * 0.25 + uTime * 0.03,
                       float3(0.20, 0.22, 0.34),
                       float3(0.22, 0.20, 0.26),
                       float3(1.0, 1.0, 1.0),
                       float3(0.10, 0.30, 0.60));
    float spot1 = pow(max(dot(d, normalize(float3(0.6, 0.7, 0.4))), 0.0), 10.0);
    float spot2 = pow(max(dot(d, normalize(float3(-0.7, 0.4, 0.5))), 0.0), 12.0);
    float eqBand = exp(-abs(d.y) * 9.0) * (0.25 + 0.45 * uAudio.x);
    return a * 0.55 + float3(0.85, 0.92, 1.0) * spot1 * 0.9 + float3(1.0, 0.45, 0.85) * spot2 * 0.8 + float3(0.18, 0.75, 1.0) * eqBand;
}

float3 discoRotX(float3 p, float rad) {
    float c = cos(rad), s = sin(rad);
    return float3(p.x, c * p.y + s * p.z, -s * p.y + c * p.z);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 viewOff = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float radius = 1.32 + 0.04 * uAudio.w;
    float nearDis = 3.85;
    float fov = (45.0 / 180.0) * 3.14159265;
    viewOff *= nearDis * tan(fov * 0.5);
    float3 ro = float3(0.0, 0.0, nearDis);
    float3 rd = normalize(float3(viewOff, 0.0) - ro);

    // Analytic ray-sphere intersection
    float b = dot(ro, rd);
    float c = dot(ro, ro) - radius * radius;
    float disc = b * b - c;

    float3 col = float3(0.0, 0.0, 0.0);
    if (disc > 0.0) {
        float depth = -b - sqrt(disc);
        float3 pos = ro + depth * rd;
        float3 xyxPos = discoRotX(pos, 1.5707963);
        float2 gisPos = float2(safeAtan2(xyxPos.y, xyxPos.x), safeAtan2(xyxPos.z, max(length(xyxPos.xy), 1e-5)));

        float stepCount = 64.0;
        float stepRad = 6.2831853 / stepCount;
        float rotate = 0.18 * uTime + 0.05 * uAudioTime;
        float2 gis = (gisPos + float2(rotate, 0.0)) / stepRad;

        float vLon = frac(gis.x);
        float vLat = frac(gis.y);
        float frame0 = 0.015, frame1 = 0.135;
        float gridX = smoothstep(frame0, frame1, vLon) - smoothstep(1.0 - frame1, 1.0 - frame0, vLon);
        float gridY = smoothstep(frame0, frame1, vLat) - smoothstep(1.0 - frame1, 1.0 - frame0, vLat);

        float2 gisTemp = (floor(gis) + 0.5) * stepRad - float2(rotate, 0.0);
        float3 baseN = float3(cos(gisTemp.y) * cos(gisTemp.x), cos(gisTemp.y) * sin(gisTemp.x), sin(gisTemp.y));
        baseN = normalize(discoRotX(baseN, -1.5707963));
        float2 topG = gisTemp - float2(0.0, 0.029);
        float3 topN = float3(cos(topG.y) * cos(topG.x), cos(topG.y) * sin(topG.x), sin(topG.y));
        topN = normalize(discoRotX(topN, -1.5707963));
        float3 rbt = normalize(topN - baseN);
        float3 rt = normalize(cross(rbt, baseN));

        float fN0 = 0.015, fN1 = 0.165;
        float offX = (smoothstep(fN0, fN1, vLon) - 1.0) * step(fN0, vLon) * step(vLon, fN1)
                   + smoothstep(1.0 - fN1, 1.0 - fN0, vLon) * step(1.0 - fN1, vLon) * step(vLon, 1.0 - fN0);
        float offY = (smoothstep(fN0, fN1, vLat) - 1.0) * step(fN0, vLat) * step(vLat, fN1)
                   + smoothstep(1.0 - fN1, 1.0 - fN0, vLat) * step(1.0 - fN1, vLat) * step(vLat, 1.0 - fN0);

        float3 reflDir = reflect(rd, normalize(baseN + offX * rt * 0.5 + offY * rbt * 0.5));
        float3 colorRef = discoEnvCubemap(reflDir) * 1.65;
        colorRef *= colorRef;
        colorRef = pow(max(colorRef, 1e-4), float3(1.0, 1.6, 1.6));

        float2 gisCell = floor(gis) * stepRad;
        float gisU = frac(frac((gisCell.x + 3.14159265) / 6.2831853) * 2.0);
        float gisV = gisCell.y / 3.14159265 + 0.5;
        float w1 = 0.5 + 0.5 * sampleWave(gisU);
        float w2 = 0.5 + 0.5 * sampleWave(frac(gisU + 0.012));
        float fftw = pow(max((w1 + w2) * 0.5, 1e-4), 1.4) * (0.65 + 0.55 * sig) + 0.32 * (1.0 - sig);

        if (abs((0.28 + fftw * 0.44) - gisV) + 0.001 < 1.25 / stepCount) {
            float3 c0 = float3(0.0, 0.5, 1.0);
            float3 c1 = float3(0.0, 1.0, 1.0);
            float3 c2 = float3(0.0, 1.0, 0.0);
            float3 c3 = float3(1.0, 1.0, 0.0);
            float3 c4 = float3(1.0, 0.5, 0.0);
            float3 cLed = c0 * (1.0 - smoothstep(0.0, 0.2, fftw))
                        + c1 * (smoothstep(0.0, 0.2, fftw) - smoothstep(0.2, 0.4, fftw))
                        + c2 * (smoothstep(0.2, 0.4, fftw) - smoothstep(0.4, 0.6, fftw))
                        + c3 * (smoothstep(0.4, 0.6, fftw) - smoothstep(0.6, 0.8, fftw))
                        + c4 * smoothstep(0.6, 0.8, fftw);
            colorRef = cLed * 1.45;
        }

        col += colorRef * gridX * gridY;
        float3 groutCol = float3(abs(sin(uTime)), abs(sin(uTime + 1.5707963)), abs(sin(uTime + 3.14159265)));
        col += 0.36 * groutCol * (1.0 - gridX * gridY);
    } else {
        col = discoEnvCubemap(rd) * 0.72;
    }

    col = col / (1.0 + col * 0.22);
    return float4(col, 1.0);
}
)HLSL";

// Scene 65: Teal Segment EQ (Shadertoy wfdGW8 by AIandDesign - full-screen with sampleSpecSlow peaks)
inline constexpr const char* kSceneTealSegmentEq = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes;
    float sig = uMeta.z;

    float numBars = 24.0;
    float segsPerBar = 20.0;
    float borderSize = 0.16;

    float2 gridUv = float2(uv.x * numBars, uv.y * segsPerBar);
    float barIndex = floor(gridUv.x);
    float segIndex = floor(gridUv.y);
    float2 localUv = frac(gridUv);

    if (localUv.x < borderSize || localUv.x > 1.0 - borderSize ||
        localUv.y < borderSize || localUv.y > 1.0 - borderSize) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    float barNorm = barIndex / max(numBars - 1.0, 1.0);
    float freqPos = pow(max(barNorm, 1e-4), 1.45) * 0.88;
    float rawAmp = sampleSpec(clamp(freqPos, 0.005, 0.96)) * (0.75 + 0.50 * sig)
                 + (0.28 + 0.20 * sin(barIndex * 0.45 - uTime * 2.2)) * (1.0 - sig);
    float slowAmp = sampleSpecSlow(clamp(freqPos, 0.005, 0.96)) * (0.75 + 0.50 * sig)
                  + (0.34 + 0.20 * sin(barIndex * 0.45 - uTime * 2.2)) * (1.0 - sig);

    float mult = lerp(0.55, 0.72, pow(max(barNorm, 1e-4), 0.4));
    float curH = clamp(rawAmp * 1.65 * mult + 0.08 * uAudio.w, 0.0, 0.95);
    float peakH = clamp(slowAmp * 1.65 * mult + 0.10 * uAudio.w, 0.0, 0.98);

    int litCount = (int)floor(curH * segsPerBar);
    int peakIdx = (int)floor(peakH * segsPerBar);
    int segI = (int)segIndex;

    float3 colDark = float3(0.0, 0.38, 0.40);
    float3 colBright = float3(0.22, 1.0, 1.0);
    float3 colUnlit = float3(0.0, 0.055, 0.065);
    float3 colPeak = float3(0.45, 1.0, 1.0);

    float3 segCol = colUnlit;
    if (segI == peakIdx && peakIdx >= litCount && peakIdx >= 0) {
        segCol = colPeak;
    } else if (segI < litCount) {
        float tNorm = segIndex / segsPerBar;
        segCol = clamp(lerp(colDark, colBright, tNorm) * 1.15, 0.0, 1.0);
    }

    return float4(segCol, 1.0);
}
)HLSL";

// Scene 66: Brain Core (Shadertoy ft3yzN by gurudevbk)
inline constexpr const char* kSceneBrainCore = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float aspect = uRes.y / max(uRes.x, 1.0);
    float2 uv = fragCoord / max(uRes.x, 1.0);
    float sig = uMeta.z;

    float bassFreq = pow(max(sampleSpec(0.04) * (0.65 + 0.55 * sig) + 0.32 * (1.0 - sig), 1e-4), 0.85);
    float medFreq  = pow(max(sampleSpec(0.28) * (0.65 + 0.55 * sig) + 0.30 * (1.0 - sig), 1e-4), 0.85);

    uv -= float2(0.5, 0.5 * aspect);
    uv = rot2v(uv, 1.5707963);
    uv *= float2(0.05, aspect);
    float safeX = (abs(uv.x) < 1e-4) ? (uv.x >= 0.0 ? 1e-4 : -1e-4) : uv.x;
    uv /= float2(0.5, safeX * 200.0);

    float tAnim = uTime + uAudioTime * 0.25;
    float rot2 = 0.785398 * sin(tAnim);
    float2 pos = 150.0 * uv;
    float squareDist = length((floor(pos) + 0.05) - 1.0);
    float edge = frac(1.5 * sin(squareDist * 0.5));
    float val = frac(tAnim * 2.0);
    val = lerp(val, 1.0 - edge, step(1.0, edge));

    float denom = frac(val - edge);
    denom = (abs(denom) < 0.03) ? 0.03 : denom;
    edge = clamp((medFreq * bassFreq * 0.85) / denom, 0.0, 2.5);
    val = smoothstep(edge - 0.05, edge, 0.95 * val) + squareDist * 0.16;

    float3 colA = float3(1.0, edge * 0.5, val * 0.25) * (0.35 + 0.65 * abs(cos(rot2)));
    float3 colB = float3(0.45, 0.75, 1.0);
    float3 col = lerp(colA, colB, clamp(edge, 0.0, 1.0));
    col = col / (1.0 + col * 0.30);
    return float4(col, 1.0);
}
)HLSL";

// Scene 67: Wiggly Ring (Shadertoy 4sK3WG by mds2)
inline constexpr const char* kSceneWigglyRing = R"HLSL(
float3 wigglyAngleDiff(float3 a, float3 b) {
    float3 d = b - a;
    return float3(safeAtan2(sin(d.x), cos(d.x)),
                  safeAtan2(sin(d.y), cos(d.y)),
                  safeAtan2(sin(d.z), cos(d.z)));
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0) * 0.72;
    float sig = uMeta.z;

    float dist = length(uv);
    float angle = safeAtan2(uv.y, uv.x);

    float s0 = sampleSpec(0.02) * (0.70 + 0.50 * sig) + 0.32 * (1.0 - sig);
    float s1 = sampleSpec(0.25) * (0.70 + 0.50 * sig) + 0.25 * (1.0 - sig);
    float s2 = sampleSpec(0.50) * (0.70 + 0.50 * sig) + 0.22 * (1.0 - sig);

    float3 div = uTime + sin(0.5 * float3(0.8 * uTime, 1.0 * uTime, 1.25 * uTime));
    float3 wiggleCenter = float3(glmod(div.x, 6.2831853), glmod(div.y, 6.2831853), glmod(div.z, 6.2831853));
    float3 angleDiffs = wigglyAngleDiff(float3(angle, angle, angle), wiggleCenter);
    float3 wiggleMag = 1.0 - smoothstep(0.0, 0.8, abs(angleDiffs) + 1.0 - 2.4 * s0);

    float3 wiggleAngle = float3(angle, angle, angle) - 0.5 * s2 - float3(0.13, 0.10, 0.09) * uTime;
    wiggleAngle *= (1.0 + 0.04 * s1);

    float3 rad = 0.5 + wiggleMag * (0.11 + 0.04 * uAudio.w) * sin(5.0 * wiggleAngle);
    float3 fakeDeriv = wiggleMag * cos(wiggleAngle);
    float3 denom = sqrt(1.0 + fakeDeriv * fakeDeriv) * 0.05;
    float3 intensity = 1.0 - smoothstep(0.10, 0.30, abs(3.0 * dist - rad) / max(denom, 1e-4));

    float3 col = intensity + float3(0.02, 0.02, 0.04) * exp(-dist * 2.2);
    return float4(col, 1.0);
}
)HLSL";

// Scene 68: Neural Lava (Shadertoy WfsSWl by ArthurTent)
inline constexpr const char* kSceneNeuralLava = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 l = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0) * 0.8;
    float sig = uMeta.z;

    float snd = 0.0;
    for (int k = 1; k <= 10; ++k) {
        float fk = (float)k;
        float v = sampleSpec(fk / 14.0 * 0.45) * (0.7 + 0.5 * sig) + 0.35 * (1.0 - sig);
        snd += pow(max(v, 1e-4), 3.2) * fk;
    }
    snd /= 35.0;

    float2 n = float2(0.0, 0.0);
    float S = 4.0;
    float h = 0.0;
    float L = dot(l, l);
    for (int i = 1; i <= 24; ++i) {
        float fi = (float)i;
        l = rot2v(l, 5.0);
        float fBand = sampleSpec(clamp(fi / 48.0, 0.01, 0.95)) * (0.7 + 0.5 * sig) + 0.25 * (1.0 - sig);
        n = rot2v(n, 5.0 - pow(max(fBand, 1e-4), 3.5) * 0.5);
        float2 q = l * S * fi + n;
        h += (sin(q.x) + sin(q.y)) / S * 1.8;
        n += cos(q);
        S *= 1.1;
    }

    h = snd + 0.72 - h * 0.34 - L * 0.40;
    float3 col = max(float3(h, h * 0.52, h * 0.22), 0.0) * (0.78 + snd * 2.5 + 0.45 * uAudio.x);
    col = col / (1.0 + col * 0.28);
    return float4(col, 1.0);
}
)HLSL";

// Scene 69: MusicBoy EQ (Shadertoy WXdBD8 by TorstenH)
inline constexpr const char* kSceneMusicBoyEq = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uvNorm = fragCoord / uRes;
    float sig = uMeta.z;

    float cols = 32.0;
    float pixelSize = max(floor(uRes.x / cols), 4.0);
    float lcdCols = floor(uRes.x / pixelSize);
    float lcdRows = floor(uRes.y / pixelSize);
    float2 res = float2(max(lcdCols, 8.0), max(lcdRows, 6.0));

    float2 gridSizeUv = (res * pixelSize) / uRes;
    float2 margin = (1.0 - gridSizeUv) * 0.5;
    float2 uv = (uvNorm - margin) / max(gridSizeUv, 1e-4);

    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
        return float4(0.16, 0.18, 0.08, 1.0);
    }

    float2 st = uv * res;
    float2 id = floor(st);
    float2 fuv = frac(st);

    float freq = clamp((id.x / res.x) * 0.85, 0.005, 0.96);
    float level = sampleSpec(freq) * (0.85 + 0.45 * sig)
                + (0.30 + 0.18 * sin(id.x * 0.45 - uTime * 2.3)) * (1.0 - sig);
    level = clamp(level * 1.15 + 0.10 * uAudio.w, 0.04, 1.0);
    float barH = floor(level * res.y);
    float pixelActive = (id.y < barH) ? 1.0 : 0.0;

    float2 f = abs(fuv - 0.5);
    float pShape = invstep(0.42, 0.49, max(f.x, f.y));

    float3 nokiaDark  = float3(0.18, 0.21, 0.10);
    float3 nokiaLight = float3(0.62, 0.69, 0.15);
    float3 col = lerp(nokiaLight, nokiaDark, pixelActive * pShape);
    col -= (1.0 - pShape) * 0.14;
    col -= hash21(id) * 0.025;
    return float4(max(col, 0.0), 1.0);
}
)HLSL";

// Scene 70: Lissajous Beam (Shadertoy NcSGDD by QuantizedVision)
inline constexpr const char* kSceneLissajousBeam = R"HLSL(
float2 lissajousPt(float u, float t, float ax, float ay, float sig) {
    float wx = sampleWave(frac(u + 0.07 * t)) * (0.55 + 0.65 * sig) + 0.22 * sin(u * 18.0 + t * 2.0) * (1.0 - sig);
    float wy = sampleWave(frac(u * 0.73 + 0.11 * t)) * (0.55 + 0.65 * sig) + 0.22 * cos(u * 14.0 - t * 1.7) * (1.0 - sig);
    return float2(0.75, 0.62) * float2(
        sin(6.2831853 * (ax * u + 0.09 * t) + 0.8 * wx),
        sin(6.2831853 * (ay * u - 0.07 * t) + 0.8 * wy)
    );
}

float lissSegDist(float2 p, float2 a, float2 b) {
    float2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
    return length(pa - ba * h);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float bass = sampleSpec(0.02) * (0.65 + 0.55 * sig) + 0.32 * (1.0 - sig);
    float mid  = sampleSpec(0.14) * (0.65 + 0.55 * sig) + 0.28 * (1.0 - sig);
    float high = sampleSpec(0.34) * (0.65 + 0.55 * sig) + 0.25 * (1.0 - sig);
    float t = uTime * 0.65 + uAudioTime * 0.35;
    float ax = 2.0 + floor(3.0 + 4.0 * mid);
    float ay = 3.0 + floor(2.0 + 5.0 * bass);

    float dMin = length(max(abs(uv) - float2(0.95, 0.80), 0.0)) + 0.20;
    if (abs(uv.x) < 1.35 && abs(uv.y) < 1.15) {
        dMin = 1e9;
        float2 prev = lissajousPt(0.0, t, ax, ay, sig);
        for (int i = 1; i <= 32; ++i) {
            float u = (float)i / 32.0;
            float2 cur = lissajousPt(u, t, ax, ay, sig);
            dMin = min(dMin, lissSegDist(uv, prev, cur));
            prev = cur;
        }
    }

    float beam = 0.016 / (dMin + 0.0025);
    float core = invstep(0.0, 0.028, dMin);

    float3 col = float3(0.006, 0.010, 0.022);
    col += beam * float3(0.20, 0.62, 1.15) * (0.65 + 1.65 * high + 0.35 * uAudio.w);
    col += core * float3(1.0, 0.92, 0.75) * (0.25 + 1.15 * bass);
    col = col / (1.0 + col * 0.30);
    return float4(col, 1.0);
}
)HLSL";

// Scene 71: Music Tunnel (Shadertoy s3jSWz by nayk)
inline constexpr const char* kSceneMusicTunnel = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float bass = sampleSpec(0.05) * (0.65 + 0.55 * sig) + 0.30 * (1.0 - sig);
    float mids = sampleSpec(0.40) * (0.65 + 0.55 * sig) + 0.25 * (1.0 - sig);
    float musicPulse = 1.0 + bass * 0.8;
    float neonGlow = 0.6 + bass * 3.5;

    float numLines = 25.0;
    float cycleDur = 1.5;
    float decayRate = 3.0;

    float dScreen = length(uv);
    float zTunnel = (0.45 * (1.0 + bass * 0.07)) / max(dScreen, 0.002);
    float angleTunnel = safeAtan2(uv.y, uv.x);
    float pz = zTunnel - (uTime * 0.8 + uAudioTime * 0.35);

    float mappedLat = (pz / 3.14159265 + 0.5) * numLines;
    float distH = abs(frac(mappedLat) - 0.5);
    float maskH = invstep(0.08, 0.14, distH) + exp(-distH * 15.0) * 0.8;

    float mappedLon = (angleTunnel / 3.14159265 + 0.5) * numLines;
    float distV = abs(frac(mappedLon) - 0.5);
    float maskV = invstep(0.08, 0.14, distV) + exp(-distV * 15.0) * 0.8;

    float2 cellId = floor(float2(mappedLat, mappedLon));
    float randVal = hash21(cellId);
    float boxTime = uTime * (1.0 + randVal * 1.5) + randVal * 10.0 + bass * 2.0;
    float boxIntensity = smoothstep(0.1, 0.5, sin(boxTime)) * invstep(0.5, 0.9, sin(boxTime));
    float2 localCoord = frac(float2(mappedLat, mappedLon)) - 0.5;
    float distEdge = max(abs(localCoord.x), abs(localCoord.y));
    float boxMask = invstep(0.27, 0.35, distEdge);
    float boxCore = invstep(0.20, 0.23, distEdge);
    float activeBox = step(randVal, 0.10 + bass * 0.16) * boxIntensity;
    float finalBoxGlow = activeBox * (boxCore + boxMask * neonGlow);

    float prog0 = frac(pz * 0.15);
    float prog1 = 1.0 - prog0;
    float prog2 = angleTunnel / 6.2831853 + 0.5;
    float prog3 = 1.0 - prog2;
    float tGlobal = uTime / cycleDur;

    float age0 = frac((tGlobal - 0.0) * 0.25 - prog0 * 0.25) * 4.0;
    float age1 = frac((tGlobal - 1.0) * 0.25 - prog1 * 0.25) * 4.0;
    float age2 = frac((tGlobal - 2.0) * 0.25 - prog2 * 0.25) * 4.0;
    float age3 = frac((tGlobal - 3.0) * 0.25 - prog3 * 0.25) * 4.0;

    float i0 = exp(-age0 * decayRate) + invstep(0.0, 0.06, age0) * 4.0;
    float i1 = exp(-age1 * decayRate) + invstep(0.0, 0.06, age1) * 4.0;
    float i2 = exp(-age2 * decayRate) + invstep(0.0, 0.06, age2) * 4.0;
    float i3 = exp(-age3 * decayRate) + invstep(0.0, 0.06, age3) * 4.0;

    float tX = sin(angleTunnel) * 0.5 + 0.5;
    float3 colH = lerp(lerp(float3(1.0, 0.0, 0.2), float3(0.0, 0.3, 1.0), smoothstep(0.0, 0.5, tX)),
                       float3(0.0, 1.0, 0.2), smoothstep(0.5, 1.0, tX));
    float tY = frac(pz * 0.2);
    float3 colV = lerp(lerp(float3(1.0, 0.0, 0.2), float3(0.0, 0.3, 1.0), smoothstep(0.0, 0.5, tY)),
                       float3(0.0, 1.0, 0.2), smoothstep(0.5, 1.0, tY));

    float3 col = (((i0 + i1) * maskH * colH) + ((i2 + i3) * maskV * colV)) * (0.8 + bass * 0.45);
    col += finalBoxGlow * (lerp(colH, colV, 0.5) * 1.5 + float3(0.2, 0.5, 1.0));
    col *= smoothstep(0.0, 8.0, zTunnel);
    col += float3(0.1, 0.4, 0.8) * exp(-dScreen * 3.0) * (0.3 + mids * 0.6);
    col += float3(0.05, 0.1, 0.3) * smoothstep(0.0, 0.8, dScreen) * 0.12 * musicPulse;
    col = col / (1.0 + col * 0.28);
    return float4(col, 1.0);
}
)HLSL";

// Scene 72: 12-EDO Spiral (Shadertoy X3jXDw by cinix)
inline constexpr const char* kScene12EdoSpiral = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float radius = length(uv) * 2.0;
    float angle = safeAtan2(uv.y, uv.x);
    if (angle < 0.0) angle += 6.2831853;

    float a = 0.015;
    float mini = 1.0;
    float T = 0.0;
    for (int it = 0; it <= 12; ++it) {
        float t = (float)it;
        float spiralRadius = a * (angle + t * 6.2831853);
        float d = abs(spiralRadius - radius);
        if (d < mini) {
            mini = d;
            T = t;
        }
    }

    float baseMask = clamp(1.5 - mini / (0.6 * a * 3.14159265), 0.0, 1.5);
    float po = T + angle / 6.2831853;
    float k = max(min(max(0.0, min(1.0, po)), 11.0 - po), 0.0);
    baseMask *= (1.0 - (1.0 - k) * (1.0 - k)) * k + (1.0 - k) * k * k;

    float sampleIndex = pow(2.0, clamp(T + angle / 6.2831853, 0.0, 9.0));
    float fx = clamp(sampleIndex / 512.0, 0.005, 0.96);
    float sVal = sampleSpec(fx) * (0.78 + 0.45 * sig)
               + (0.45 + 0.25 * sin(po * 3.2 - uTime * 2.4)) * (1.0 - sig);
    float amp = pow(clamp(sVal * 1.15 + 0.18 * uAudio.w, 0.05, 1.1), 2.0);

    float lum = baseMask * amp * (pow(2.0, (6.2831853 * T + angle) / 15.0) * 0.45 + 0.25);
    lum *= 0.25 + 0.75 * pow(sin(6.0 * (angle + 0.785398)), 2.0);

    float ph = (6.2831853 * T + angle) / 15.0 + uTime * 0.25;
    float3 col = float3(
        cos(3.14159265 + ph) * 0.5 + 0.5,
        cos(-1.5707963 + ph) * 0.5 + 0.5,
        cos(ph) * 0.5 + 0.5
    ) * lum;

    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 73: Bass Speaker (Shadertoy sflXz4 by JWhinny)
inline constexpr const char* kSceneBassSpeaker = R"HLSL(
float2 spkHexCenter(float2 id) {
    return float2(id.x * 1.7320508 * 0.5, id.y - id.x * 0.5);
}

float4 spkHexVoronoi(float2 p) {
    float2 q = float2(p.x * 2.0 / 1.7320508, p.y + p.x * 0.5);
    float2 base = floor(q);
    float f1 = 1e9, f2 = 1e9;
    float2 bestId = float2(0.0, 0.0);
    for (int j = -2; j <= 2; ++j) {
        for (int i = -2; i <= 2; ++i) {
            float2 id = base + float2((float)i, (float)j);
            float d = length(p - spkHexCenter(id));
            if (d < f1) { f2 = f1; f1 = d; bestId = id; }
            else if (d < f2) { f2 = d; }
        }
    }
    return float4(f1, f2, bestId.x, bestId.y);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0) * 16.0;
    float sig = uMeta.z;

    float r = length(uv);
    float2 dir = normalize(uv + float2(1e-4, 1e-4));

    float bass = sampleSpec(0.01) * 0.40 + sampleSpec(0.02) * 0.30 + sampleSpec(0.04) * 0.20 + sampleSpec(0.08) * 0.10;
    bass = pow(clamp(bass * (0.65 + 0.55 * sig) + 0.30 * (1.0 - sig), 0.0, 1.0), 0.75);
    float lowMid = sampleSpec(0.12) * 0.6 + sampleSpec(0.18) * 0.4;
    float wave = sampleWave(frac(uTime * 0.25)) * (0.55 + 0.55 * sig) + 0.20 * sin(uTime * 6.0) * (1.0 - sig);
    float audioDrive = clamp(bass * 2.2 + lowMid * 0.6 + 0.35 * uAudio.w, 0.1, 1.6);

    float coneRadius = 2.4;
    float coneCore = exp(-pow(r / coneRadius, 2.0) * 2.2);
    float surround = exp(-pow((r - coneRadius) / 0.9, 2.0) * 2.0);
    float ripple = sin(r * 7.5 - uTime * 18.0) * 0.65 + sin(r * 4.0 - uTime * 10.0) * 0.35;
    ripple = (ripple >= 0.0 ? 1.0 : -1.0) * pow(max(abs(ripple), 1e-4), 1.15);

    float2 tangent = float2(-dir.y, dir.x);
    float2 disp = dir * (coneCore * audioDrive * 0.24 + ripple * audioDrive * exp(-r * 0.22) * 0.10 + wave * coneCore * 0.018)
                + tangent * (surround * wave * audioDrive * 0.008);
    float2 p = uv + disp;

    float4 hv = spkHexVoronoi(p);
    float f1 = hv.x, f2 = hv.y;
    float2 cellId = hv.zw;
    float bm = f2 - f1;
    float wall = 0.050;
    float frameMask = invstep(wall, wall + 0.008, bm);
    float innerMask = smoothstep(wall + 0.010, wall + 0.040, bm);
    float rimMask = smoothstep(wall + 0.003, wall + 0.012, bm) - smoothstep(wall + 0.012, wall + 0.030, bm);

    float rnd = hash21(cellId);
    float grime = (sin(p.x * 18.0 + p.y * 11.0 + rnd * 2.0) + sin(p.x * 36.0 - p.y * 24.0)) * 0.25 + 0.5;
    float pressureShade = 0.5 + 0.5 * sin(f1 * 20.0 - uTime * 10.0);
    float metalLift = clamp(audioDrive * 0.30 + coneCore * (0.22 + audioDrive * 0.32) + surround * 0.14, 0.0, 0.72);

    float3 metalBase = float3(0.18, 0.20, 0.22);
    float3 metalMid = float3(0.36, 0.40, 0.44);
    float3 metalHi = float3(0.70, 0.75, 0.80);
    float3 metal = lerp(metalBase, metalMid, rimMask * 0.9);
    metal = lerp(metal, metalHi, pressureShade * 0.16 + metalLift) + grime * 0.03;
    metal = lerp(metal, metalHi, smoothstep(wall + 0.002, wall + 0.010, bm) * 0.48);

    float3 bg = float3(0.04, 0.045, 0.05);
    float3 cavity = bg + float3(0.035, 0.042, 0.05) * (0.25 + audioDrive * 0.14);
    float3 col = lerp(lerp(bg, cavity, innerMask), metal, frameMask);
    col += float3(0.16, 0.20, 0.24) * (coneCore * (0.12 + audioDrive * 0.18) + surround * 0.06) * innerMask;

    float2 suv = fragCoord / uRes;
    col *= clamp(1.0 - dot(suv - 0.5, suv - 0.5) * 0.45, 0.4, 1.0);
    col *= 0.985 + 0.015 * (0.5 + 0.5 * sin(fragCoord.y * 0.35));
    return float4(col, 1.0);
}
)HLSL";

// Scene 74: Cosmic Disc (Shadertoy NX2Szy by enbe - fast volumetric 36-ring filament disc)
inline constexpr const char* kSceneCosmicDisc = R"HLSL(
struct CosmicState {
    float bass, mid, treble, level;
    float roll, tilt;
    float sig;
};

float cdReadSpec(float t, float sig) {
    float freq = 0.008 * pow(110.0, clamp(t, 0.0, 1.0));
    float w = 0.0024 + 0.0035 * freq;
    float val = 0.25 * (sampleSpec(clamp(freq - w, 0.004, 0.996))
                      + 2.0 * sampleSpec(clamp(freq, 0.004, 0.996))
                      + sampleSpec(clamp(freq + w, 0.004, 0.996)));
    float liveV = pow(clamp(val * 4.8, 0.0, 1.45), 0.68);
    float idleV = 0.36 + 0.14 * sin(uTime * (1.1 + t * 2.2) + t * 4.8);
    return lerp(idleV, liveV, 0.35 + 0.65 * sig);
}

float3 cdWarpDisc(float3 q, CosmicState st) {
    float rad = length(q.xy);
    float ang = safeAtan2(q.y, q.x);
    float twist = 0.020 * sin(rad * 2.7 - uTime * 0.17) * (0.25 + 0.75 * st.mid)
                + 0.010 * rad * sin(uTime * 0.11 + st.bass * 1.7);
    q.xy = rot2v(q.xy, twist);
    q.z -= 0.016 * rad * sin(ang * 2.0 + rad * 2.1 - uTime * 0.19) * (0.20 + 0.80 * st.mid);
    return q;
}

float4 cdMapSlab(float3 q, CosmicState st) {
    float rad = length(q.xy);
    float ang = safeAtan2(q.y, q.x);
    float ringStart = 0.190;
    float ringStep = 0.073;
    float ringCount = 36.0;
    float approxRing = floor((rad - ringStart) / ringStep);

    float4 nearest = float4(1000.0, 0.0, 0.0, 0.0);
    for (int off = 0; off <= 1; ++off) {
        float id = clamp(approxRing + (float)off, 0.0, ringCount - 1.0);
        float rp = id / (ringCount - 1.0);
        float audio = clamp(lerp(st.bass, st.treble, rp) * 0.80 + st.mid * 0.20, 0.0, 1.45);
        float wf = abs(sampleWave(frac(ang / 6.2831853 + id * 0.137 + uTime * 0.012))) * (0.4 + 0.6 * st.sig)
                 + (0.30 + 0.18 * sin(uTime * 2.4 + id)) * (1.0 - st.sig);
        float reps = 1.0 + floor(id / 12.0);
        float ringR = ringStart + id * ringStep + 0.0045 * sin(id * 5.17 + uTime * 0.12)
                    + 0.010 * (0.25 + 0.75 * rp) * audio * sin(ang * (1.0 + 0.5 * reps) + id * 1.31 - uTime * 0.16);
        float spd = (0.075 + 0.040 * sin(id * id * 0.173)) * (0.78 + 0.52 * audio);
        float ph = ang * reps + uTime * spd + id * id * 0.355 + 0.23 * sin(id * 1.71 + uTime * 0.09);
        float cosArc = cos(ph);
        float env = smoothstep(-0.12, 0.70, cosArc)
                  * lerp(1.0, smoothstep(-0.48, 0.72, cos(ph * 0.47 + id * 1.93 - uTime * 0.031)), 0.18 + 0.34 * rp);
        env = pow(max(env, 1e-4), 0.72) * (0.82 + 0.24 * wf);

        float sep = 0.0070 + 0.0035 * rp;
        float rDist = min(abs(rad - ringR), abs(rad - (ringR + sep * (0.82 + 0.18 * sin(id * 2.2)))));
        if (rp > 0.16) rDist = min(rDist, abs(rad - (ringR - sep * (1.16 + 0.12 * cos(id * 1.7)))));

        float thick = (0.0042 + 0.0012 * hash21(float2(id * 13.17, 2.4)) + 0.0018 * audio * (0.28 + 0.72 * rp))
                    * (0.14 + 0.86 * pow(max(env, 1e-4), 1.45));
        float layerZ = 0.012 * sin(id * 1.91 + uTime * 0.10) + 0.009 * rp * sin(ang * 3.0 - id * 0.47 - uTime * 0.14) * (0.25 + 0.75 * st.mid);
        float dFinal = length(float2(rDist, q.z - layerZ)) - thick;

        if (dFinal < nearest.x) {
            nearest = float4(dFinal, id, env, audio);
        }
    }
    return nearest;
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    uv.x -= 0.035;

    CosmicState st;
    st.sig = uMeta.z;
    st.bass = cdReadSpec(0.08, st.sig);
    st.mid = cdReadSpec(0.42, st.sig);
    st.treble = cdReadSpec(0.84, st.sig);
    st.level = clamp(st.bass * 0.43 + st.mid * 0.35 + st.treble * 0.22, 0.0, 1.4);
    st.roll = -0.555 + 0.018 * sin(uTime * 0.071);
    st.tilt = 1.015 + 0.022 * sin(uTime * 0.093 + 1.3);

    float scale = 1.0 + 0.045 * st.bass;
    float3 ro = float3(0.0, 0.0, 6.75 - 0.17 * st.bass);
    float3 fwd = normalize(-ro);
    float3 rgt = normalize(cross(fwd, float3(0.0, 1.0, 0.0)));
    float3 upv = cross(rgt, fwd);
    float3 rd = normalize(rgt * uv.x + upv * uv.y + fwd * 1.27);

    float3 roQ = ro;
    roQ.xy = rot2v(roQ.xy, st.roll);
    roQ.yz = rot2v(roQ.yz, st.tilt);
    roQ /= scale;

    float3 rdQ = rd;
    rdQ.xy = rot2v(rdQ.xy, st.roll);
    rdQ.yz = rot2v(rdQ.yz, st.tilt);
    rdQ /= scale;

    float slabHalf = 0.14;
    float denom = (abs(rdQ.z) > 1e-4) ? rdQ.z : (rdQ.z >= 0.0 ? 1e-4 : -1e-4);
    float ta = (-slabHalf - roQ.z) / denom;
    float tb = ( slabHalf - roQ.z) / denom;
    float tNear = max(min(ta, tb), 0.1);
    float tFar  = min(max(ta, tb), 12.5);

    float3 wideGlow = float3(0.0, 0.0, 0.0);
    float3 tightGlow = float3(0.0, 0.0, 0.0);
    float3 core = float3(0.0, 0.0, 0.0);

    float midR = length(roQ.xy + 0.5 * (tNear + tFar) * rdQ.xy);
    if (tFar > tNear && midR < 3.15) {
        float stepLen = (tFar - tNear) / 8.0;
        float trans = 1.0;
        for (int stepIdx = 0; stepIdx < 8; ++stepIdx) {
            float travel = tNear + ((float)stepIdx + 0.5) * stepLen;
            float3 q = cdWarpDisc(roQ + rdQ * travel, st);
            float4 sc = cdMapSlab(q, st);
            float dSurf = abs(sc.x);
            float env = sc.z;
            float aud = sc.w;
            float hue = sc.y * 0.041 + safeAtan2(q.y, q.x) * 0.07 + uTime * 0.012;
            float3 filCol = palette(hue, float3(0.55, 0.55, 0.62), float3(0.42, 0.40, 0.42),
                                    float3(1.0, 1.0, 1.0), float3(0.00, 0.33, 0.67))
                          * (0.88 + 0.20 * smoothstep(-0.055, 0.055, q.z));
            float depthFade = exp(-0.011 * travel * travel);
            float resp = 0.65 + 1.65 * pow(max(aud, 0.0), 0.72) + 0.25 * st.level;
            float wideD = exp(-dSurf * (20.0 - 5.0 * clamp(aud, 0.0, 1.0)));
            float tightD = exp(-dSurf * (72.0 - 15.0 * clamp(aud, 0.0, 1.0)));
            float coreD = invstep(0.001, 0.014, dSurf);

            wideGlow  += trans * filCol * env * wideD  * stepLen * resp * 1.45 * depthFade;
            tightGlow += trans * filCol * env * tightD * stepLen * resp * 4.20 * depthFade;
            core      += trans * lerp(filCol, float3(1.0, 1.0, 1.0), 0.58) * env * coreD * stepLen * resp * 18.0 * depthFade;
            trans *= exp(-coreD * stepLen * 1.5);
        }
    }

    float3 col = float3(0.004, 0.006, 0.012)
               + float3(0.016, 0.036, 0.054) * exp(-2.8 * dot(uv - float2(-0.34, 0.20), uv - float2(-0.34, 0.20)))
               + float3(0.040, 0.020, 0.008) * exp(-4.0 * dot(uv - float2(0.18, -0.24), uv - float2(0.18, -0.24)));
    col += wideGlow * 1.05 + tightGlow * 1.30 + core * 1.65;
    col *= 1.45;
    col = clamp((col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14), 0.0, 1.0);
    col = pow(max(col, 1e-4), float3(0.4545, 0.4545, 0.4545));
    return float4(col, 1.0);
}
)HLSL";

// Scene 75: Dot Globe (Shadertoy tf3fDf by ankurrabha)
inline constexpr const char* kSceneDotGlobe = R"HLSL(
float3 dotHash33(float3 p3) {
    p3 = frac(p3 * float3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    return frac((p3.xxy + p3.yxx) * p3.zyx);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (fragCoord - 0.5 * uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float rawVol = sampleSpec(0.05) * (0.75 + 0.45 * sig) + (0.42 + 0.22 * sin(uTime * 2.2)) * (1.0 - sig);
    float dotAudio = clamp(pow(max(0.0, rawVol - 0.12) / 0.88, 1.65) * 1.65 + 0.20 * uAudio.w, 0.15, 1.0);

    float smoothVol = (sampleSpec(0.02) + sampleSpec(0.05) + sampleSpec(0.10)) / 3.0;
    smoothVol = smoothVol * (0.75 + 0.45 * sig) + (0.35 + 0.15 * sin(uTime * 1.6)) * (1.0 - sig);
    float radiusAudio = max(0.0, smoothVol - 0.10) / 0.90;

    float3 ro = float3(0.0, 0.0, -2.15);
    float3 rd = normalize(float3(uv, 1.0));
    float radius = 0.58 + radiusAudio * 0.14;

    float b = dot(ro, rd);
    float t = b * b - (dot(ro, ro) - radius * radius);
    float3 col = float3(0.015, 0.018, 0.025) * exp(-length(uv) * 2.2);

    if (t > 0.0) {
        float d = -b - sqrt(t);
        float3 pOnSphere = ro + rd * d;
        float3 pRot = pOnSphere;
        pRot.xz = rot2v(pRot.xz, uTime * 0.22 + uAudioTime * 0.08);
        pRot.xy = rot2v(pRot.xy, uTime * 0.10);

        float3 pScaled = pRot * 30.0;
        float3 id = floor(pScaled);
        float3 loc = frac(pScaled);
        float minDist = 100.0;
        float3 closestId = float3(0.0, 0.0, 0.0);

        for (int z = -1; z <= 1; ++z) {
            for (int y = -1; y <= 1; ++y) {
                for (int x = -1; x <= 1; ++x) {
                    float3 off = float3((float)x, (float)y, (float)z);
                    float3 curId = id + off;
                    float dist = length(off + dotHash33(curId) - loc);
                    if (dist < minDist) {
                        minDist = dist;
                        closestId = curId;
                    }
                }
            }
        }

        float rnd = dotHash33(closestId).x;
        float vis = (dotAudio > rnd) ? smoothstep(rnd, rnd + 0.15, dotAudio) : 0.0;
        if (vis > 0.01) {
            float dotSize = 0.42 * vis;
            float mask = invstep(dotSize - 0.1, dotSize, minDist);
            float3 norm = normalize(pOnSphere);
            float shade = max(0.0, dot(norm, float3(0.0, 0.0, -1.0)));
            col += float3(2.0, 2.0, 2.0) * mask * vis * (0.25 + 0.80 * shade);
        }
    }

    col = pow(max(col, 0.0), float3(0.4545, 0.4545, 0.4545));
    col = col / (1.0 + col * 0.22);
    return float4(col, 1.0);
}
)HLSL";

// Scene 76: My Beat Ring (Shadertoy t3ScRD by raulrmb - O(1) sector edition)
inline constexpr const char* kSceneMyBeatRing = R"HLSL(
float beatSmoothFft(float freq, float sig) {
    float w = 0.02;
    float s = sampleSpec(clamp(freq - w, 0.005, 0.96)) * 0.25
            + sampleSpec(clamp(freq,     0.005, 0.96)) * 0.50
            + sampleSpec(clamp(freq + w, 0.005, 0.96)) * 0.25;
    return s * (0.75 + 0.45 * sig) + (0.28 + 0.18 * sin(freq * 14.0 - uTime * 2.4)) * (1.0 - sig);
}

float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = (2.0 * fragCoord - uRes) / max(uRes.y, 1.0);
    float sig = uMeta.z;

    float fftBass = beatSmoothFft(0.10, sig);
    float shakeS = 0.004 + fftBass * 0.016;
    uv = rot2v(uv, sin(uTime * 9.0) * (0.002 + fftBass * 0.01));
    uv += float2(sin(uTime * 15.0), cos(uTime * 11.0)) * shakeS;

    float baseRadius = 0.22;
    float radius = baseRadius + fftBass * 0.36 + 0.05 * uAudio.w;
    float dist = length(uv);
    float angleNorm = safeAtan2(uv.y, uv.x) / 6.2831853 + 0.5;

    float3 circleCol = palette(angleNorm + uTime * 0.1 + 0.25,
                               float3(0.5, 0.5, 0.5), float3(0.5, 0.5, 0.5),
                               float3(2.0, 1.0, 0.0), float3(0.5, 0.2, 0.25));
    float circumference = invstep(0.010, 0.015, abs(dist - radius));
    float glow = pow(clamp(1.0 - abs(dist - radius) / 0.10, 0.0, 1.0), 3.0);
    float3 col = circleCol * (glow + circumference);

    float numRects = 40.0;
    float angleStep = 6.2831853 / numRects;
    float baseIdx = floor(angleNorm * numRects);
    for (int dr = -1; dr <= 1; ++dr) {
        float idx = glmod(baseIdx + (float)dr + numRects, numRects);
        float curAng = (idx + 0.5) * angleStep - 3.14159265;
        float freq = idx / numRects;
        float fftR = beatSmoothFft(clamp(freq * 0.88, 0.01, 0.96), sig);
        float rectW = 0.022 + 0.005 * hash21(float2(idx, 1.0)) * sin(uTime);
        float2 halfSize = float2(rectW, 0.008 + fftR * 0.18);

        float2 localUv = rot2v(uv, 1.5707963 - curAng);
        localUv.y -= (radius + 0.06 + halfSize.y);
        float2 dRect = abs(localUv) - halfSize;
        float sd = length(max(dRect, 0.0)) + min(max(dRect.x, dRect.y), 0.0);

        float fill = step(sd, 0.0);
        float glowR = pow(clamp(1.0 - sd / 0.04, 0.0, 1.0), 2.0);
        float3 rectHue = palette(freq + uTime * 0.1,
                                 float3(0.5, 0.5, 0.5), float3(0.5, 0.5, 0.5),
                                 float3(2.0, 1.0, 0.0), float3(0.5, 0.2, 0.25));
        col = max(col, rectHue * (glowR + fill));
    }

    // Subtle moving cosmic background & stars
    float2 sp = fragCoord * 0.08 + float2(20.0 * sin(uTime * 0.25), -20.0 * cos(uTime * 0.25));
    float starH = hash21(floor(sp));
    float star = (starH > 0.97) ? pow((starH - 0.97) / 0.03, 4.0) * invstep(0.1, 0.45, length(frac(sp) - 0.5)) : 0.0;
    float3 starCol = float3(0.14, 0.14, 0.16) * (fragCoord.y / uRes.y) + float3(star, star, star);
    col = max(col, starCol);
    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

// Scene 77: Pixel Frequencies (Shadertoy tfV3WG by gilkcagla)
inline constexpr const char* kScenePixelFrequencies = R"HLSL(
float4 main(PSIn inp) : SV_Target {
    float2 fragCoord = float2(inp.pos.x, uRes.y - inp.pos.y);
    float2 uv = fragCoord / uRes - 0.5;
    uv.x *= uRes.x / max(uRes.y, 1.0);
    float sig = uMeta.z;

    uv = uv * 42.0 + 0.5;
    float2 pre = floor(uv) * 0.015;
    float2 cell = frac(uv) - 0.5;

    float angle = (safeAtan2(pre.y, pre.x) + 3.14159265) / 6.2831853;
    float offset = clamp(frac(length(pre)) * 0.90, 0.005, 0.96);
    float fft = sampleSpec(offset) * (0.78 + 0.45 * sig)
              + (0.35 + 0.22 * sin(length(pre) * 20.0 - uTime * 2.5)) * (1.0 - sig);
    fft = clamp(fft + 0.15 * uAudio.w, 0.08, 1.15);

    float brightness = tanh(0.45 / max(length(cell), 0.04)) * fft;
    brightness = smoothstep(-0.02, 1.0, brightness);

    float3 col = palette(angle + uTime * 0.35,
                         float3(0.65, 0.65, 0.65),
                         float3(0.45, 0.45, 0.45),
                         float3(1.0, 1.0, 1.0),
                         float3(0.0, 0.33, 0.67)) * brightness;
    col = col / (1.0 + col * 0.25);
    return float4(col, 1.0);
}
)HLSL";

inline constexpr SceneDef kScenes[] = {
    { "Glow Cubes",       "Radial Glowing Wireframe Cube Wheel", kSceneGlowCubes },
    { "Monster Spectrum", "Wide Pink Mirrored EQ & Space Bokeh", kSceneMonsterSpectrum },
    { "Top & Bottom",     "Mirrored Vertical Neon Light Pillars",kSceneTopAndBottom },
    { "Ring of Fire",     "Volumetric Blackbody Fire Ring",      kSceneRingOfFire },
    { "PlaneState",       "Swirling Electropaint 5-Petal Helix", kScenePlaneState },
    { "Starburst",        "Volumetric Cyan Radial Light Rays",   kSceneStarburst },
    { "LineBounce",       "Bouncing Neon Laser Polyline",        kSceneLineBounce },
    { "Spider's Web",     "Crisscrossing 3D Neon Web Strands",   kSceneSpidersWeb },
    { "Line of Fire",     "Airy Blackbody Flame Wall",           kSceneLineOfFire },
    { "Trinity",          "Swirling 3-Lobed Electropaint Loop",  kSceneTrinity },
    { "Ribbon Dance",     "Interlocking Rainbow Spirograph",     kSceneRibbonDance },
    { "Particle Star",    "6-Arm Swirling Cyan Particle Star",   kSceneParticleStar },
    { "Information Flow", "Digital Matrix Data Stream Grid",     kSceneInfoFlow },
    { "Beyond the Stars", "Sweeping Green-Blue Harmonic Harp",   kSceneBeyondStars },
    { "Turn Table",       "Tilted Glowing Green Vinyl Discs",    kSceneTurnTable },
    { "Disco Ball",       "Golden Faceted Sphere & God Rays",    kSceneDiscoBall },
    { "Block Spectrum",   "Green LED Block Equalizer Matrix",    kSceneBlockSpectrum },
    { "Color Blocks",     "Multicolor Rainbow LED Equalizer",    kSceneColorBlocks },
    { "Nebula Tunnel",    "3D Audio-Warped Space Vortex",        kSceneNebulaTunnel },
    { "Plasma Ribbon",    "Harmonic Waves & Orbital Halo",       kScenePlasmaRibbon },
    { "Kaleido Mandala",  "Symmetrical Geometric Pulse",         kSceneKaleidoMandala },
    { "Aurora Drift",     "Calm Ambient Idle Screensaver",       kSceneAuroraDrift },
    { "Basic Visualizer", "Center Spectrum Flame & Wave Halo",   kSceneBasicVisualizer },
    { "Retro Waves",      "80s Skewed Neon Mosaic Waveform",     kSceneRetroWaves },
    { "Pulse Waves",      "5 Glowing Harmonic Pulse Filaments",  kScenePulseWaves },
    { "Chroma Beats",     "Arching Rainbow Pinstripe & Mist",    kSceneChromaBeats },
    { "Audiosurf III",    "Mirrored Polar Eclipse Corona Ring",  kSceneAudiosurfIII },
    { "Circular Dots",    "80-Dot Rainbow Circular Spectrum",    kSceneCircularDots },
    { "Spectrum Wheel",   "Segmented Cyan Radial FFT & Violet Ring", kSceneSpectrumWheel },
    { "Polyrhythm",       "21 Pentatonic Orbital Rings & Chimes",kScenePolyrhythm },
    { "Arcane Reactor",   "Swirling Cyan Reactor & Stippled Rings", kSceneArcaneReactor },
    { "Radial Spectrum",  "72-Bar Rainbow EQ Ring on Starry Sky",kSceneRadialSpectrum },
    { "Fiber Optics",     "Spinning Fiber Cable Tunnel & Pulses",kSceneFiberOptics },
    { "MIDI Pad Matrix",  "3D Lit Translucent Controller Pads",  kSceneMidiPadMatrix },
    { "Cathode Scope",    "Sweeping Phosphor CRT Oscilloscope",  kSceneCathodeScope },
    { "Polar Arcs",       "32 Concentric Rainbow Floor-Lit Arcs",kScenePolarVisualizer },
    { "Bouncing Bars",    "Horizon-Mirrored Rainbow Capsule Bars", kSceneBouncingBars },
    { "Neon Ripples",     "Concentric Wavy Cyan & Magenta Rings",kSceneNeonRipples },
    { "Neon Pulse",       "Kaleidoscopic Morphing Mandala & Grid", kSceneNeonPulse },
    { "Radial Vortex",    "30-Cone Equalizer & Cosmic Mist",     kSceneRadialVortex },
    { "Losange Fractal",  "Recursive Glowing Diamond Tiling",    kSceneLosangeFractal },
    { "Neon Ring EQ",     "Radial Dashed Neon Ring & Sweep Arc", kSceneNeonRingSpectrum },
    { "Jellify",          "Liquid 10-Fold Kaleidoscope Orbs",    kSceneJellify },
    { "Cyber HUD Ring",   "Orbiting Frosted Glass Telemetry EQ", kSceneCyberHudRing },
    { "Singularity Bars", "Gravity-Warped Starfield & FFT Ring", kSceneSingularityBars },
    { "Spectral Mosaic",  "Palette-Shifted Symmetrical FFT Grid",kSceneSpectralMosaic },
    { "LED Matrix",       "Full-Screen Glowing Rainbow LED Dots",kSceneLedMatrix },
    { "Fractal Beat Grid","3D Raymarched Lattice & Strobe Wave", kSceneFractalBeatGrid },
    { "Snowflake Fractal","Koch Fractal Ring & Spectral Contour",kSceneSnowflakeFractal },
    { "Polar Wave Scope", "Polar Spectral Burst & Crimson Trace",kScenePolarWaveScope },
    { "HexaFFT",          "Layered Multi-Scale Hexagonal FFT",   kSceneHexaFft },
    { "Cyan Gold Ring",   "Rotating 32-Bar Sunburst & Glow",     kSceneCyanGoldSunburst },
    { "Prism Singularity","8-Scene Audio Tunnel Medley",         kScenePrismSingularity },
    { "Infernal Spectrum","128-Bar Blazing Fire Equalizer",      kSceneInfernalSpectrum },
    { "Polar Ring Scope", "Dual Split Rainbow Ring & Wave",      kScenePolarRingScope },
    { "Fractal Music",    "Quantized Angle Fractal Bloom Chain", kSceneFractalMusic },
    { "Chromatic Waves",  "5-Layer Pastel Sine & Noise Horizon", kSceneChromaticResonance },
    { "Sound Flower",     "Waveform-Deformed Golden Lotus",      kSceneSoundFlower },
    { "Particles Dance",  "Polar Orbiting Bokeh & Mesh Grid",    kSceneParticlesDance },
    { "Crimson Aura",     "Mirrored Ruby-Magenta Polar Burst",   kSceneCrimsonAura },
    { "All Night",        "Radial Plasma Interference Ripples",  kSceneAllNight },
    { "Halo Rainbow",     "7-Tap Smoothed Rainbow Angular Halo", kSceneHaloRainbow },
    { "Synesthetic Rings","Overlapping Orbital Circle Interference", kSceneSynestheticRings },
    { "LED Disco Globe",  "3D Beveled Grid Globe & EQ Ring",     kSceneLedDiscoGlobe },
    { "Teal Segment EQ",  "24-Bar Teal Segmented Peak Equalizer",kSceneTealSegmentEq },
    { "Brain Core",       "Folded Kaleidoscopic Neural Mosaic",  kSceneBrainCore },
    { "Wiggly Ring",      "RGB-Diverged Audio-Wiggling Ring",    kSceneWigglyRing },
    { "Neural Lava",      "Molten Amber Cellular Interference",  kSceneNeuralLava },
    { "MusicBoy EQ",      "Retro Olive Monochrome LCD Matrix",   kSceneMusicBoyEq },
    { "Lissajous Beam",   "Glowing Blue-Gold Lissajous Ribbon",  kSceneLissajousBeam },
    { "Music Tunnel",     "3D Neon Cube Tunnel & Traveling Waves", kSceneMusicTunnel },
    { "12-EDO Spiral",    "Musical Pitch Chromatic Spiral",      kScene12EdoSpiral },
    { "Bass Speaker",     "Rippling Metallic Hex Speaker Grill", kSceneBassSpeaker },
    { "Cosmic Disc",      "Volumetric 36-Ring Filament Accretion", kSceneCosmicDisc },
    { "Dot Globe",        "3D White Voronoi Dot-Matrix Sphere",  kSceneDotGlobe },
    { "My Beat Ring",     "Shaking Beat Ring, Bars & Starfield", kSceneMyBeatRing },
    { "Pixel Frequencies","72-Row Rainbow Circular Dot Lattice", kScenePixelFrequencies },
};

inline constexpr int kSceneCount = static_cast<int>(sizeof(kScenes) / sizeof(kScenes[0]));
