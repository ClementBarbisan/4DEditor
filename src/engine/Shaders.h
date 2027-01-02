#pragma once
// The built-in shaders. Shaders from the project are inserted between the two parts; see CustomShader.h.
static const char* kShaderCommon = R"HLSL(
cbuffer Frame : register(b0) {
    row_major float4x4 gProj;      // view xyz -> clip
    row_major float4x4 gShadow;    // view xyz -> shadow clip
    row_major float4x4 gBasis;     // view 4D -> world 4D
    float4 gCamPos;
    float4 gSunDir;                // towards the light, view 4D
    float4 gSunColor;
    float4 gSkyTop, gSkyHorizon, gGround;
    float4 gUp;                    // world up, view 4D
    float4 gLens;                  // tan half fov x, y, fog density, shadows on
    float4 gScreen;                // width, height, light count, ambient
    float4 gLightPos[8];           // view 4D
    float4 gLightColor[8];         // rgb, range
    float time;                    // seconds
    float2 gShift;                 // middle of the view, for lopsided VR views
};
cbuffer Object : register(b1) {
    row_major float4x4 oView;      // local -> view 4D (linear part)
    row_major float4x4 oNormal;    // local normal -> view 4D
    row_major float4x4 oRotation;  // local -> view 4D without scale
    float4 oOffset, oScale;
    float4 oColor, oColor2, oEmissive;
    float4 oMaterial;              // roughness, specular, pattern, pattern size
    float4 oWire;                  // mode (0 straight down W, 1 perspective), eye distance, fade range, thickness
    float4 oWireColor;             // rgb, opacity; negative red means colour by W
    float4 oTexture;               // mapping (0 fit, 1 world size), repeats per unit, normal strength, has image
    float4 oTextureOffset;
    float4 oExtra;                 // opacity, blend (0 opaque, 1 cutout, 2 transparent, 3 additive), hide back faces (sprites: lit), softness of sprites
    float4 oParticle;              // age 0 to 1, random
};
Texture2D gShadowMap : register(t0);
SamplerComparisonState gShadowSampler : register(s0);
Texture2D gImage : register(t1);
Texture2D gBump : register(t2);
SamplerState gImageSampler : register(s1);

struct VSIn { float4 p : POSITION; float4 n : NORMAL; float4 t : TEXCOORD0; };
struct V2G { float4 v : TEXCOORD0; float4 n : TEXCOORD1; float4 l : TEXCOORD2; float4 ln : TEXCOORD3; float4 t : TEXCOORD4; };
struct G2P { float4 pos : SV_Position; float3 v : TEXCOORD0; float4 n : TEXCOORD1; float4 l : TEXCOORD2; float4 ln : TEXCOORD3;
#ifdef SPRITE
    float2 uv : TEXCOORD4; nointerpolation float4 tint : TEXCOORD5; nointerpolation float4 particle : TEXCOORD6; nointerpolation float3 centre : TEXCOORD7;
#else
    float4 t : TEXCOORD4;
#endif
};

#ifdef SPRITE
// Particles drawn as pictures that face the camera. All sizes and places are in view space.
struct Sprite { float4 centre, x, y, tint, size; };   // centre.w: age; x.w: random; size.x: radius of the 4D ball, size.y: distance from the slice
#ifdef PORTABLE
struct SpriteIn { float4 centre : POSITION, x : NORMAL, y : TEXCOORD0, tint : TEXCOORD1, size : TEXCOORD2; };
G2P SpriteVS(SpriteIn p, uint id : SV_VertexID) {
#else
StructuredBuffer<Sprite> gSprites : register(t0);
G2P SpriteVS(uint id : SV_VertexID) {
    Sprite p = gSprites[id / 6];
#endif
    static const float2 corners[6] = { float2(-1, -1), float2(-1, 1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(1, -1) };
    float2 c = corners[id % 6]; G2P o;
    o.v = p.centre.xyz + p.x.xyz * c.x + p.y.xyz * c.y; o.pos = mul(gProj, float4(o.v, 1)); o.centre = p.centre.xyz;
    o.uv = c * float2(0.5, -0.5) + 0.5; o.n = float4(normalize(p.x.xyz) * c.x + normalize(p.y.xyz) * c.y, 0);
    o.l = mul(gBasis, float4(o.n.xyz * p.size.x, p.size.y)); o.ln = o.l; o.tint = p.tint; o.particle = float4(p.centre.w, p.x.w, 0, 0); return o;
}
#endif
V2G SliceVS(VSIn i) {
    V2G o;
    o.v = mul(oView, i.p) + oOffset;
    o.n = mul(oNormal, i.n);
    o.l = i.p * oScale;
    o.ln = i.n;
    o.t = i.t;
    return o;
}

#ifdef PORTABLE
// For graphics without geometry shaders: the meshes arrive already cut, as triangles.
G2P FlatVS(VSIn i) { V2G a = SliceVS(i); G2P o = (G2P)0; o.v = a.v.xyz; o.n = a.n; o.l = a.l; o.ln = a.ln;
#ifndef SPRITE
    o.t = a.t;
#endif
    o.pos = mul(gProj, float4(o.v, 1)); return o; }
float4 FlatShadowVS(float4 p : POSITION) : SV_Position { float4 q = mul(gShadow, float4((mul(oView, p) + oOffset).xyz, 1)); q.z = max(q.z, 0); return q; }
void NothingPS() {}
#endif
// View-space w is the signed distance from the camera's hyperplane. Points where it is zero are visible.
G2P Cut(V2G a, V2G b, float4x4 proj) {
    float t = a.v.w / (a.v.w - b.v.w);
    G2P o;
    o.v = lerp(a.v.xyz, b.v.xyz, t);
    o.n = lerp(a.n, b.n, t);
    o.l = lerp(a.l, b.l, t);
    o.ln = lerp(a.ln, b.ln, t);
#ifndef SPRITE
    o.t = lerp(a.t, b.t, t);
#endif
    o.pos = mul(proj, float4(o.v, 1));
    return o;
}
void SliceTet(V2G t[4], float4x4 proj, inout TriangleStream<G2P> s) {
    int pos[4] = { 0, 0, 0, 0 }, neg[4] = { 0, 0, 0, 0 }, np = 0, nn = 0;
    [unroll] for (int i = 0; i < 4; i++) { if (t[i].v.w >= 0) pos[np++] = i; else neg[nn++] = i; }
    if (np == 0 || nn == 0) return;
    if (np == 2) {
        s.Append(Cut(t[pos[0]], t[neg[0]], proj)); s.Append(Cut(t[pos[0]], t[neg[1]], proj));
        s.Append(Cut(t[pos[1]], t[neg[0]], proj)); s.Append(Cut(t[pos[1]], t[neg[1]], proj));
    } else if (np == 1) {
        [unroll] for (int k = 0; k < 3; k++) s.Append(Cut(t[pos[0]], t[neg[k]], proj));
    } else {
        [unroll] for (int k = 0; k < 3; k++) s.Append(Cut(t[pos[k]], t[neg[0]], proj));
    }
}
// Only the cut itself, in the mesh's own axes. It is kept and then drawn as often as needed by FlatVS, which does not cut anything.
// Moves the vertices of a model with its bones: the same as ModelRig::Apply.
struct BendCorner { float4 p, n, core; int4 joint; float4 part; }; struct BendStation { float w, s, a, dw, ds, da; };      // core.w: how far along W
StructuredBuffer<BendCorner> bendCorners : register(t0); StructuredBuffer<uint2> bendFrom : register(t1); StructuredBuffer<BendStation> bendStations : register(t2);
StructuredBuffer<float4> bendJoints : register(t3); StructuredBuffer<float4> bendCenters : register(t4); StructuredBuffer<float4> bendUvs : register(t5);
RWByteAddressBuffer bendOut : register(u0); cbuffer BendBuffer : register(b0) { uint bendCount, bendPer, bendOne, bendBody; uint bendEdges; uint3 bendNone; }
[numthreads(64, 1, 1)] void BendCS(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x; if (i >= bendCount) return; const uint2 f = bendFrom[i]; const BendStation s = bendStations[f.x]; const BendCorner c = bendCorners[f.y]; const uint list = bendOne ? 0 : f.x;
    float4 row[3] = { float4(0, 0, 0, 0), float4(0, 0, 0, 0), float4(0, 0, 0, 0) }; bool any = false; const bool whole = c.part[0] >= 0.9999;
    for (int k = 0; k < (whole ? 1 : 4); k++) if (c.part[k] > 0) { any = true; const uint j = (list * bendPer + c.joint[k]) * 3; const float much = whole ? 1 : c.part[k]; for (int r = 0; r < 3; r++) row[r] += bendJoints[j + r] * much; }
    if (!any) { row[0] = float4(1, 0, 0, 0); row[1] = float4(0, 1, 0, 0); row[2] = float4(0, 0, 1, 0); }
    const float3 middle = bendCenters[list].xyz, p = float3(dot(row[0], float4(c.p.xyz, 1)), dot(row[1], float4(c.p.xyz, 1)), dot(row[2], float4(c.p.xyz, 1))) - middle;
    const float3 core = bendBody ? float3(dot(row[0], float4(c.core.xyz, 1)), dot(row[1], float4(c.core.xyz, 1)), dot(row[2], float4(c.core.xyz, 1))) - middle : float3(0, 0, 0);
    const float3 q = core + (p - core) * s.s; const float4 at = float4(q + middle, s.w * c.core.w);
    if (bendEdges) { bendOut.Store4(i * 16, asuint(at)); return; }
    float4 n = c.n; if (n.w == 0) {
        const float3 a = float3(row[0].x, row[1].x, row[2].x), b = float3(row[0].y, row[1].y, row[2].y), d = float3(row[0].z, row[1].z, row[2].z); float3 m = cross(b, d) * n.x + cross(d, a) * n.y + cross(a, b) * n.z; const float l = length(m); m = l > 1e-20 ? m / l : m;
        n = float4(m * (s.dw * c.core.w), -dot(m, (p - core) * s.ds)); const float l2 = dot(n, n); n = l2 < 1e-12 ? float4(m, 0) : n / sqrt(l2);
    }
    bendOut.Store4(i * 48, asuint(at)); bendOut.Store4(i * 48 + 16, asuint(n)); bendOut.Store4(i * 48 + 32, asuint(bendUvs[i]));
}
cbuffer Box : register(b3) { float4 bLow, bHigh; }
float4 BoxVS(uint id : SV_VertexID) : SV_Position {       // the box around an object, to ask whether anything of it can be seen
    static const uint corner[36] = { 0,1,2, 2,1,3, 4,6,5, 5,6,7, 0,4,1, 1,4,5, 2,3,6, 6,3,7, 0,2,4, 4,2,6, 1,5,3, 3,5,7 }; const uint c = corner[id];
    return mul(gProj, float4(c & 1 ? bHigh.x : bLow.x, c & 2 ? bHigh.y : bLow.y, c & 4 ? bHigh.z : bLow.z, 1));
}
struct Kept { float4 p : POSITION; float4 n : NORMAL; float4 t : TEXCOORD0; };
struct ToKeep { float4 p : POSITION; float4 n : NORMAL; float4 t : TEXCOORD0; float w : TEXCOORD1; };
ToKeep KeepVS(VSIn i) { ToKeep o; o.p = i.p; o.n = i.n; o.t = i.t; o.w = (mul(oView, i.p) + oOffset).w; return o; }
Kept KeepCut(ToKeep a, ToKeep b) { float t = a.w / (a.w - b.w); Kept o; o.p = lerp(a.p, b.p, t); o.n = lerp(a.n, b.n, t); o.t = lerp(a.t, b.t, t); return o; }
[maxvertexcount(4)] void KeepGS(lineadj ToKeep t[4], inout TriangleStream<Kept> s) {
    int pos[4] = { 0, 0, 0, 0 }, neg[4] = { 0, 0, 0, 0 }, np = 0, nn = 0;
    [unroll] for (int i = 0; i < 4; i++) { if (t[i].w >= 0) pos[np++] = i; else neg[nn++] = i; }
    if (np == 0 || nn == 0) return;
    if (np == 2) { s.Append(KeepCut(t[pos[0]], t[neg[0]])); s.Append(KeepCut(t[pos[0]], t[neg[1]])); s.Append(KeepCut(t[pos[1]], t[neg[0]])); s.Append(KeepCut(t[pos[1]], t[neg[1]])); }
    else if (np == 1) { [unroll] for (int k = 0; k < 3; k++) s.Append(KeepCut(t[pos[0]], t[neg[k]])); }
    else { [unroll] for (int k = 0; k < 3; k++) s.Append(KeepCut(t[pos[k]], t[neg[0]])); }
}
[maxvertexcount(4)] void SliceGS(lineadj V2G t[4], inout TriangleStream<G2P> s) { SliceTet(t, gProj, s); }
[maxvertexcount(4)] void ShadowGS(lineadj V2G t[4], inout TriangleStream<G2P> s) { SliceTet(t, gShadow, s); }

float3 ToLinear(float3 c) { return pow(max(c, 0), 2.2); }
float3 ToScreen(float3 c) {
    c = c * (2.51 * c + 0.03) / (c * (2.43 * c + 0.59) + 0.14);   // filmic curve
    return pow(saturate(c), 1 / 2.2);
}
float3 SkyColor(float3 dir) {
    float h = dot(dir, gUp.xyz);
    float3 c = lerp(ToLinear(gSkyHorizon.rgb), ToLinear(gSkyTop.rgb), pow(saturate(h), 0.55));
    return lerp(c, ToLinear(gGround.rgb), smoothstep(0.0, -0.25, h));
}
float Shadow(float3 v, float4 n) {
    if (gLens.w < 0.5) return 1;
    float3 p = mul(gShadow, float4(v + n.xyz * 0.05, 1)).xyz;
    if (any(abs(p.xy) > 0.99) || p.z > 1) return 1;
    float2 uv = p.xy * float2(0.5, -0.5) + 0.5;
    float s = 0;
    [unroll] for (int y = -1; y <= 1; y++) [unroll] for (int x = -1; x <= 1; x++)
        s += gShadowMap.SampleCmpLevelZero(gShadowSampler, uv + float2(x, y) / 2048.0, p.z - 0.0006);
    float edge = saturate((max(abs(p.x), abs(p.y)) - 0.85) / 0.14);
    return lerp(s / 9, 1, edge);
}
float3 Lit(float3 albedo, float roughness, float specular, float4 N, float4 V, float4 L, float3 light) {
    float nl = saturate(dot(N, L));
    float4 H = normalize(L + V);
    float gloss = exp2(10 * (1 - roughness) + 1);
    float spec = specular * pow(saturate(dot(N, H)), gloss) * (gloss + 8) / 24;
    return (albedo + spec) * light * nl;
}
// The surface of a 4D object is three-dimensional, but an image has two dimensions. What you see of it is a
// 2D face, so the image is projected along the pair of axes which that face spans. When the face is tilted
// between several of the six axis planes, their projections are blended. Returns colour and coverage; slope is
// the normal map's tilt in local axes.
// q: position in image repeats; n: local normal.
float4 Project(Texture2D image, Texture2D bump, bool bumps, float4 q, float4 n, out float4 slope) {
    static const int4 planes[6] = { int4(0, 1, 2, 3), int4(0, 2, 1, 3), int4(2, 1, 0, 3), int4(0, 3, 1, 2), int4(3, 1, 0, 2), int4(2, 3, 0, 1) };   // u, v, the other two
    static const float parity[6] = { 1, -1, -1, 1, 1, 1 };
    float4 dx = ddx(q), dy = ddy(q), a = oRotation[3];
    float m[6], w[6], sum = 0; int k;
    [unroll] for (k = 0; k < 6; k++) {           // the face is perpendicular to n and to the slice's own normal a
        m[k] = parity[k] * (n[planes[k].z] * a[planes[k].w] - n[planes[k].w] * a[planes[k].z]);
        w[k] = pow(m[k] * m[k] + 1e-6, 4); sum += w[k];
    }
    float4 c = 0; slope = 0;
    [unroll] for (k = 0; k < 6; k++) {
        float weight = w[k] / sum, turn = m[k] > 0 ? -1 : 1;   // turn: keeps images readable from outside on every side
        [branch] if (weight > 0.004) {
            int u = planes[k].x, v = planes[k].y; float2 f = float2(turn, -1);
            float2 uv = float2(q[u], q[v]) * f + 0.5, gx = float2(dx[u], dx[v]) * f, gy = float2(dy[u], dy[v]) * f;
            c += image.SampleGrad(gImageSampler, uv, gx, gy) * weight;
            if (bumps) {
                float3 b = bump.SampleGrad(gImageSampler, uv, gx, gy).xyz * 2 - 1;
                float2 s = b.xy / max(b.z, 0.2) * weight;
                slope += (int4(0, 1, 2, 3) == u) * (s.x * turn) + (int4(0, 1, 2, 3) == v) * s.y;
            }
        }
    }
    return c;
}

// ---- what shaders from the project can use
struct SurfaceInfo {
    float4 world, position;        // 4D position in the scene, and in the object's own axes
    float4 normal, localNormal;    // 4D direction in the scene (may be changed), and in the object's axes
    float facing, distance;        // 1 where the surface faces the camera, 0 at its rim; distance to the camera
    float3 color, emission;        // linear light
    float opacity, roughness, specular, unlit;   // unlit 1: show `color` as it is
    float mapped;                  // 1 when the model says where the picture goes, see uv
    float2 uv; float age, random;  // particles: place in the picture, age from 0 to 1, a number that differs between particles
};
struct ScreenInfo {
    float2 uv; float3 color;       // 0 to 1 from the top left; the image so far
    float depth; uint stencil;     // distance along the view, the far plane for the sky; stencil value of what is visible
    float3 ray;                    // view direction with length 1 along the view: ray * depth is the position
};
float Hash(float4 p) { p = frac(p * float4(0.1031, 0.1030, 0.0973, 0.1099)); p += dot(p, p.wzxy + 33.33); return frac((p.x + p.y) * (p.z + p.w)); }
float Noise(float4 p) {            // smooth 4D noise, 0 to 1
    float4 i = floor(p), f = p - i; f = f * f * (3 - 2 * f); float r = 0;
    [unroll] for (int k = 0; k < 16; k++) { float4 c = float4(k & 1, k >> 1 & 1, k >> 2 & 1, k >> 3 & 1), w = lerp(1 - f, f, c); r += Hash(i + c) * w.x * w.y * w.z * w.w; }
    return r;
}
float Fbm(float4 p) { return (Noise(p) * 8 + Noise(p * 2.03 + 7) * 4 + Noise(p * 4.01 + 19) * 2 + Noise(p * 8.07 + 31)) / 15; }   // four layers of noise
float4 SampleSurface(Texture2D image, SurfaceInfo s, float size) {   // wraps an image around the shape
#ifdef SPRITE
    return image.Sample(gImageSampler, (s.uv - 0.5) / size + 0.5);
#else
    if (s.mapped > 0.5) return image.Sample(gImageSampler, s.uv / size);
    float4 slope; return Project(image, image, false, s.position / size, s.localNormal, slope);
#endif
}
#ifdef FULLSCREEN
Texture2D sScreen : register(t3);
#ifdef PORTABLE
Texture2D<float> sDepth : register(t4);
Texture2D<float> sStencil : register(t5);
#else
Texture2DMS<float> sDepth : register(t4);
Texture2DMS<uint2> sStencil : register(t5);
#endif
SamplerState sClamp : register(s2);
int3 ScreenTexel(float2 uv) { return int3(clamp(uv * gScreen.xy, 0, gScreen.xy - 1), 0); }
float3 ScreenColor(float2 uv) { return sScreen.SampleLevel(sClamp, uv, 0).rgb; }
#ifdef PORTABLE
float RawDepth(int3 at) { return sDepth.Load(at); }
uint ScreenStencil(float2 uv) { return (uint)(sStencil.Load(ScreenTexel(uv)) * 255 + 0.5); }
#else
float RawDepth(int3 at) { return sDepth.Load(at.xy, 0); }
uint ScreenStencil(float2 uv) { return sStencil.Load(ScreenTexel(uv).xy, 0).g; }
#endif
float ScreenDepth(float2 uv) { float z = RawDepth(ScreenTexel(uv)); return gProj[2][3] / (min(z, 0.9999999) - gProj[2][2]); }
float3 ScreenRay(float2 uv) { return float3((uv * float2(2, -2) + float2(-1, 1)) * gLens.xy + gShift, 1); }
float4 ScreenWorld(float2 uv) { return gCamPos + mul(gBasis, float4(ScreenRay(uv) * ScreenDepth(uv), 0)); }   // 4D position of what is visible
#endif
)HLSL";

static const char* kShaderMain = R"HLSL(
#ifdef FULLSCREEN
struct ScreenP { float4 pos : SV_Position; float2 ndc : TEXCOORD0; };
float4 EffectPS(ScreenP i) : SV_Target {
    ScreenInfo s; s.uv = i.ndc * float2(0.5, -0.5) + 0.5;
    s.color = ScreenColor(s.uv); s.depth = ScreenDepth(s.uv); s.stencil = ScreenStencil(s.uv); s.ray = ScreenRay(s.uv);
    return float4(fullscreen(s).rgb, sScreen.SampleLevel(sClamp, s.uv, 0).a);   // 0 where the real room shows
}
#endif
float4 SlicePS(G2P i) : SV_Target {
    // Shading uses the full 4D normal, so faces leaning along W receive less light.
    float4 N = normalize(i.n), slope = 0, image = 0;
#ifdef SPRITE
    float2 at = i.uv * 2 - 1; float disc = length(at), shape = 1;
    if (oTexture.w > 0.5) { image = gImage.Sample(gImageSampler, i.uv); if (oParticle.z > 0.5) image.rgb = ToLinear(saturate(image.rgb / max(image.a, 0.002))); } else shape = saturate((1 - disc) / max(oExtra.w, fwidth(disc)));
    N = float4(normalize(i.n.xyz - normalize(i.v) * sqrt(saturate(1 - disc * disc)) + 1e-6), 0);   // lit like a ball
    float4 V = float4(-normalize(i.v), 0); float2 particle = i.particle.xy;
#else
    float2 particle = oParticle.xy;
    if (i.t.w > 0.5 && oTexture.w > 0.5) image = gImage.Sample(gImageSampler, i.t.xy * oTexture.y - oTextureOffset.xy);      // models bring their own places
    else if (oTexture.w > 0.5 || oTexture.z > 0) image = Project(gImage, gBump, oTexture.z > 0, (oTexture.x < 0.5 ? i.l / oScale : i.l) * oTexture.y - oTextureOffset, normalize(i.ln / oScale), slope);
    float4 V = float4(-normalize(i.v), 0);
    if (dot(N, V) < 0) {
#ifdef CLIPPED
        if (oExtra.z > 0.5) discard;
#endif
        N = -N; slope = -slope;
    }
    N = normalize(N + mul(oRotation, slope) * oTexture.z);
#endif

    float3 base = ToLinear(oColor.rgb);
    if (oMaterial.z > 0.5) {
        float4 q = (i.l - i.ln * 0.01) / oMaterial.w + 0.0007;   // nudged to stay off cell boundaries
        float k;
        if (oMaterial.z < 1.5) {
            float4 f = floor(q);
            k = frac((f.x + f.y + f.z + f.w) * 0.5) * 2;
            float4 fw = fwidth(q);
            k = lerp(k, 0.5, saturate(max(max(fw.x, fw.y), max(fw.z, fw.w)) * 1.2 - 0.4));
        } else {
            float4 raw = fwidth(q), fw = max(raw, 1e-5);
            float widest = max(max(raw.x, raw.y), max(raw.z, raw.w));
            float4 d = abs(frac(q - 0.5) - 0.5);
            float4 lines = saturate(1.2 - (d - 0.02) / fw) * step(widest * 0.03, raw) * saturate(1.4 - fw * 3);   // ignore axes that are constant on this face
            k = max(max(lines.x, lines.y), max(lines.z, lines.w));
        }
        base = lerp(base, ToLinear(oColor2.rgb), k);
    }
    float opacity = oExtra.x, roughness = oMaterial.x, specular = oMaterial.y, unlit = 0;
    float3 emission = ToLinear(oEmissive.rgb) * oEmissive.w;
#ifdef SPRITE
    base *= ToLinear(i.tint.rgb); emission *= ToLinear(i.tint.rgb); opacity *= i.tint.a * shape; unlit = 1 - oExtra.z;
#endif
    if (oTexture.w > 0.5) {
        if (oExtra.y > 0.5) { base *= image.rgb; opacity *= image.a; }
        else base *= lerp(1, image.rgb, image.a);   // transparent parts show the plain colour
    }
#ifdef CUSTOM
    SurfaceInfo s; s.world = gCamPos + mul(gBasis, float4(i.v, 0)); s.position = i.l; s.normal = mul(gBasis, N); s.localNormal = normalize(i.ln / oScale);
    s.facing = saturate(dot(N, V)); s.distance = length(i.v); s.color = base; s.emission = emission; s.opacity = opacity; s.roughness = roughness; s.specular = specular; s.unlit = unlit; s.age = particle.x; s.random = particle.y; s.uv = 0; s.mapped = 0;
#ifdef SPRITE
    s.uv = i.uv;
#else
    s.uv = i.t.xy; s.mapped = i.t.w;
#endif
    surface(s);
    N = normalize(mul(s.normal, gBasis)); base = s.color; emission = s.emission; opacity = s.opacity; roughness = clamp(s.roughness, 0.02, 1); specular = s.specular; unlit = s.unlit;
#endif
#ifdef CLIPPED
    if (oExtra.y > 0.5 && oExtra.y < 1.5) { clip(opacity - 0.5); opacity = 1; }
#endif
#ifdef SPRITE
    if (oExtra.y < 0.5) clip(opacity - 0.5);
#endif
    if (oExtra.y < 0.5) opacity = 1;

    float hemi = dot(N, gUp) * 0.5 + 0.5;
    float3 ambient = lerp(ToLinear(gGround.rgb), lerp(ToLinear(gSkyHorizon.rgb), ToLinear(gSkyTop.rgb), 0.4), hemi) * gScreen.w;
    float3 c = base * ambient;
    if (any(gSunColor.rgb > 0)) c += Lit(base, roughness, specular, N, V, gSunDir, gSunColor.rgb * Shadow(i.v, N));
    for (int k = 0; k < (int)gScreen.z; k++) {
        float4 d = gLightPos[k] - float4(i.v, 0);
        float r = length(d), a = saturate(1 - pow(r / gLightColor[k].w, 4));
        c += Lit(base, roughness, specular, N, V, d / max(r, 1e-4), gLightColor[k].rgb * a * a / (1 + r * r));
    }
    c = lerp(c, base, unlit) + emission;
    float3 dir = normalize(i.v);
    float fog = exp(-length(i.v) * gLens.z);
    if (oExtra.y > 2.5) return float4(ToScreen(c), opacity * fog);
    return float4(ToScreen(lerp(SkyColor(dir), c, fog)), opacity);
}

)HLSL"

R"HLSL(
// ---- wireframe of the whole 4D shape, flattened into the visible 3D space
struct WireV { float3 v : TEXCOORD0; float w : TEXCOORD1; };
#ifdef PORTABLE
#define noperspective
#endif
struct WireP { float4 pos : SV_Position; float w : TEXCOORD0; noperspective float side : TEXCOORD1; };
WireV WireVS(float4 p : POSITION) {
    float4 v = mul(oView, p) + oOffset;
    WireV o;
    if (oWire.x > 0.5) {                 // perspective along W: the far cell shrinks (the classic cube in a cube)
        float w = v.w - oOffset.w;
        o.v = oOffset.xyz + (v.xyz - oOffset.xyz) * oWire.y / max(oWire.y + w, 0.05);
        o.w = w;
    } else { o.v = v.xyz; o.w = v.w; }
    return o;
}
[maxvertexcount(4)] void WireGS(line WireV i[2], inout TriangleStream<WireP> s) {
    float3 a = i[0].v, b = i[1].v; float wa = i[0].w, wb = i[1].w;
    const float n = 0.02;
    if (a.z < n && b.z < n) return;
    if (a.z < n) { float t = (n - a.z) / (b.z - a.z); a = lerp(a, b, t); wa = lerp(wa, wb, t); }
    if (b.z < n) { float t = (n - b.z) / (a.z - b.z); b = lerp(b, a, t); wb = lerp(wb, wa, t); }
    float4 pa = mul(gProj, float4(a, 1)), pb = mul(gProj, float4(b, 1));
    float2 d = (pb.xy / pb.w - pa.xy / pa.w) * gScreen.xy;
    float len = length(d);
    d = len > 1e-4 ? d / len : float2(1, 0);
    float2 o = float2(-d.y, d.x) * (oWire.w + 1) / gScreen.xy;
    WireP v;
    v.w = wa; v.side = 1;  v.pos = float4(pa.xy + o * pa.w, pa.zw); s.Append(v);
    v.side = -1;           v.pos = float4(pa.xy - o * pa.w, pa.zw); s.Append(v);
    v.w = wb; v.side = 1;  v.pos = float4(pb.xy + o * pb.w, pb.zw); s.Append(v);
    v.side = -1;           v.pos = float4(pb.xy - o * pb.w, pb.zw); s.Append(v);
}
#ifdef PORTABLE
WireP LineVS(float4 p : POSITION, float4 q : NORMAL, uint id : SV_VertexID) {      // one line per instance, corners 0 to 3
    WireV i[2] = { WireVS(p), WireVS(q) }; float3 a = i[0].v, b = i[1].v; float wa = i[0].w, wb = i[1].w; const float n = 0.02; WireP v;
    if (a.z < n && b.z < n) { v.pos = float4(2, 2, 2, 1); v.w = v.side = 0; return v; }
    if (a.z < n) { float t = (n - a.z) / (b.z - a.z); a = lerp(a, b, t); wa = lerp(wa, wb, t); }
    if (b.z < n) { float t = (n - b.z) / (a.z - b.z); b = lerp(b, a, t); wb = lerp(wb, wa, t); }
    float4 pa = mul(gProj, float4(a, 1)), pb = mul(gProj, float4(b, 1)); float2 d = (pb.xy / pb.w - pa.xy / pa.w) * gScreen.xy; float len = length(d);
    d = len > 1e-4 ? d / len : float2(1, 0); float2 o = float2(-d.y, d.x) * (oWire.w + 1) / gScreen.xy;
    float4 e = id < 2 ? pa : pb; v.w = id < 2 ? wa : wb; v.side = (id & 1) ? -1 : 1; v.pos = float4(e.xy + o * e.w * v.side, e.zw); return v;
}
#endif
float4 WirePS(WireP i) : SV_Target {
    float k = i.w / oWire.z;
    float3 c = oWireColor.rgb;
    if (oWireColor.r < 0) {              // blue towards kata (-W), white in the slice, orange towards ana (+W)
        float t = saturate(abs(k) * 1.5);
        c = lerp(float3(0.92, 0.94, 1), k > 0 ? float3(1, 0.55, 0.15) : float3(0.25, 0.6, 1), t);
    }
    float a = oWireColor.a * (oWire.x > 0.5 ? 1 : saturate(1 - abs(k)));
    a *= saturate((1 - abs(i.side)) * (oWire.w + 1) * 0.5 + 0.25);
    return float4(c, a);
}

// ---- sky and editor grid
struct FullP { float4 pos : SV_Position; float2 ndc : TEXCOORD0; };
FullP FullVS(uint id : SV_VertexID) {
    FullP o; o.ndc = float2(id == 1 ? 3 : -1, id == 2 ? 3 : -1); o.pos = float4(o.ndc, 1, 1); return o;
}
float4 SkyPS(FullP i) : SV_Target {
    float3 d = normalize(float3(i.ndc * gLens.xy + gShift, 1));
    float3 c = SkyColor(d);
    float s = saturate(dot(d, gSunDir.xyz));
    c += ToLinear(gSunColor.rgb) * (pow(s, 1500) * 6 + pow(s, 24) * 0.12);
    return float4(ToScreen(c), 1);
}
struct GridOut { float4 c : SV_Target; float z : SV_Depth; };
GridOut GridPS(FullP i) {
    float4 d = mul(gBasis, float4(i.ndc * gLens.xy + gShift, 1, 0));
    float dy = abs(d.y) < 1e-6 ? 1e-6 : d.y;
    float t = -gCamPos.y / dy;
    float3 p = (gCamPos + d * t).xzw, fw = fwidth(p);
    clip(t);
    float widest = max(fw.x, max(fw.y, fw.z));
    float3 on = step(widest * 0.03, fw);   // skip axes that do not change across the view
    float3 fine = saturate(1.1 - (0.5 - abs(frac(p) - 0.5)) / max(fw, 1e-6)) * saturate(1 - fw * 2) * on;
    float3 coarse = saturate(1.3 - (0.5 - abs(frac(p / 10) - 0.5)) * 10 / max(fw, 1e-6)) * saturate(1 - fw * 0.2) * on;
    float a = max(max(fine.x, max(fine.y, fine.z)) * 0.22, max(coarse.x, max(coarse.y, coarse.z)) * 0.42);
    float3 c = 0.75;
    float3 axis = saturate(1.6 - abs(p) / max(fw, 1e-6)) * on;
    // The X axis is where z = 0, the Z axis is where x = 0; rotated views also show where w = 0.
    if (axis.y > 0) { c = float3(0.95, 0.3, 0.3); a = max(a, axis.y * 0.8); }
    if (axis.x > 0) { c = float3(0.35, 0.55, 1); a = max(a, axis.x * 0.8); }
    if (axis.z > 0) { c = float3(0.8, 0.45, 1); a = max(a, axis.z * 0.8); }
    a *= saturate(1 - t / 120);
    clip(a - 0.004);
    float4 clipPos = mul(gProj, float4(0, 0, t * 0.9995, 1));
    GridOut o; o.c = float4(c, a); o.z = clipPos.z / clipPos.w;
    return o;
}
)HLSL";
