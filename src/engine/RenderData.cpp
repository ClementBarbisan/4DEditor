#include "RenderData.h"
#include "UI.h"
#include "VR.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <string>

namespace {
Vec4 Linear(const Vec4& c, float k) { return { std::pow(std::max(c.x, 0.0f), 2.2f) * k, std::pow(std::max(c.y, 0.0f), 2.2f) * k, std::pow(std::max(c.z, 0.0f), 2.2f) * k, 0 }; }
}

std::vector<DrawItem> RenderData::Collect(const Scene& scene, const Camera4* viewer) {
    std::vector<DrawItem> items;
    static MeshRenderer plain = [] { MeshRenderer m; m.color = { 1, 1, 1, 1 }; return m; }();
    auto rod = [&](uint64_t id, const Vec4& a, const Vec4& b, float thick, const Vec4& color, float shift) {      // a box from one end to the other
        const Vec4 way = b - a; const float l = Length(way); if (l < 1e-3f) return;
        const Vec4 z = way / l; Mat4 turn; turn.SetCol(2, z); int most = 0, n = 0; for (int i = 1; i < 4; i++) if (std::fabs(z[i]) > std::fabs(z[most])) most = i;
        for (int i = 0; i < 4; i++) if (i != most) { Vec4 v = Axis(i) - z * z[i]; for (int k = 0; k < n; k++) if (k != 2) v -= turn.Col(k) * Dot(v, turn.Col(k)); turn.SetCol(n, Normalize(v)); n += n == 1 ? 2 : 1; }
        DrawItem d; d.id = id; d.mesh = GetMesh("Tesseract"); d.rotation = turn; d.scale = { thick, thick, l, thick }; d.world.m = turn * Diagonal(d.scale); d.world.t = (a + b) / 2; d.world.t.w += shift; d.worldRadius = d.mesh->radius * std::max(l, thick);
        d.material = &plain; d.tint = color; d.outline = false; items.push_back(d);
    };
    if (viewer) {           // the interface that floats in the scene
        static const ParticleSystem none; static std::map<std::string, MeshRenderer> looks; if (looks.size() > 500) looks.clear();
        for (auto& b : UI::Boards(scene, UI::Viewer(scene, *viewer))) {
            MeshRenderer& look = looks[b.picture]; look.texture = b.picture; look.color = { 1, 1, 1, 1 }; look.blend = Surface::Transparent; look.depth = b.onTop ? Surface::AlwaysOnTop : Surface::DepthNormal; look.renderOrder = b.onTop ? 1 : 0;
            DrawItem d; d.id = b.object->id; d.board = true; d.particles = &none; d.material = &look; d.castShadow = d.outline = false; d.world.t = b.center; d.scale = { 1, 1, 1, 1 }; d.tint.w = b.opacity; d.right = b.right * (1 + 2 * UI::kEdge / b.width); d.up = b.up * (1 + 2 * UI::kEdge / b.height); d.worldRadius = Length(d.right) + Length(d.up); items.push_back(d);
        }
        if (VR::IsActive() && scene.ui.ray) { static const Vec4 beam(0.55f, 0.75f, 1, 1); rod(0, scene.ui.rayFrom, scene.ui.rayTo, 0.004f, beam, 0); }
    }
    scene.ForEach([&](GameObject& o) {
        auto* r = o.Get<MeshRenderer>();
        if (!o.IsActiveInHierarchy()) return;
        const float shift = viewer ? o.WholeShift(viewer->pos.w) : 0;
        for (auto& c : o.components) if (auto* p = dynamic_cast<ParticleSystem*>(c.get()); p && p->enabled && !p->particles.empty()) {
            const Mesh4D* pm = p->look == ParticleSystem::Mesh ? GetMesh(p->mesh) : nullptr;
            DrawItem d; d.id = o.id; d.material = p; d.world.t = o.WorldPosition(); d.world.t.w += shift; d.scale = { 1, 1, 1, 1 };
            if (p->look == ParticleSystem::Sprite) { d.particles = p; d.worldRadius = p->Reach(); items.push_back(d); }
            else if (pm) for (auto& q : p->particles) {
                float size = p->SizeOf(q); if (size < 1e-4f) continue; Vec4 tint = p->ColorOf(q);
                d.outline = false; d.mesh = pm; d.tint = tint; d.age = q.age / q.life; d.random = q.random; d.scale = Vec4(1, 1, 1, 1) * size; d.rotation = p->RotationOf(q);
                d.world.m = d.rotation * Diagonal(d.scale); d.world.t = p->PositionOf(q); d.world.t.w += shift; d.worldRadius = pm->radius * size; items.push_back(d);
            }
        }
        for (auto& c : o.components) if (auto* j = dynamic_cast<Joint*>(c.get()); j && j->enabled && j->thickness > 0 && (j->kind == Joint::Rope || j->kind == Joint::Spring)) { Vec4 a, b; if (j->Ends(scene, a, b)) rod(o.id, a, b, j->thickness, j->color, shift);
        }
        if (!r || !r->enabled) return;
        const Mesh4D* m = r->Shape();
        if (!m) return;
        DrawItem d; d.id = o.id; d.mesh = m; d.world = o.World(); d.world.t.w += shift; d.rotation = o.WorldRotation(); d.material = r; d.castShadow = r->castShadow; d.outline = r->outline;
        for (int i = 0; i < 4; i++) { d.scale[i] = Length(d.world.m.Col(i)); }
        d.worldRadius = m->radius * std::max({ d.scale.x, d.scale.y, d.scale.z, d.scale.w });
        items.push_back(d);
    });
    for (size_t i = 0; i < items.size(); i++) items[i].cut = i;
    return items;
}

static Vec4 Extent(const DrawItem& it) {        // how long it is along each axis of the scene
    Vec4 e; for (int i = 0; i < 4; i++) for (int c = 0; c < 4; c++) e[i] += std::fabs(it.world.m.Col(c)[i]) * it.mesh->halfExtent[c] * 2; return e;
}
std::vector<DrawItem> RenderData::Seen(const Scene& scene, const Camera4& cam, const RenderOptions& opt, float aspect) {
    const EndlessSpace* space = EndlessSpace::Of(scene); if (!space) return Collect(scene, &cam);
    // The viewer is always in the middle of the repetitions, whichever one it is in, so that it never sees them end.
    const Vec4 here = space->Cell(cam.pos); int reach[3] = {}; for (int i = 0; i < 3; i++) if (space->Repeats(i)) reach[i] = std::min((int)std::ceil(space->viewDistance / space->size[i]), 12);
    const Camera4& mid = opt.shadowCamera ? *opt.shadowCamera : cam; const Vec4 lit = cam.ToView(mid.pos + mid.basis.Col(2) * 19.2f); const float shadows = 46, wide = cam.tanX > 0 ? cam.tanX + std::fabs(cam.shiftX) : std::tan(cam.fovY / 2) * aspect, slant = std::sqrt(1 + wide * wide); std::vector<DrawItem> all; const Vec4 ana = cam.basis.Col(3);
    for (int w = space->Repeats(3) ? -1 : 0; w <= (space->Repeats(3) ? 1 : 0); w++) {
        const Vec4 byW = space->Offset({ 0, 0, 0, here.w + w }); Camera4 viewer = cam; viewer.pos -= byW; auto items = Collect(scene, &viewer);
        for (auto& it : items) {
            it.cut = it.cut * 3 + w + 1; const bool real = byW.w == 0, big = it.mesh && it.worldRadius > 2 && space->Larger(Extent(it));
            if (big) { if (w) continue; it.world.t += space->Offset(here); if (Dot(here, here) > 0) it.outline = false; all.push_back(it); continue; }
            for (int x = -reach[0]; x <= reach[0]; x++) for (int y = -reach[1]; y <= reach[1]; y++) for (int z = -reach[2]; z <= reach[2]; z++) {
                const Vec4 cell(here.x + x, here.y + y, here.z + z, 0); const bool own = real && cell.x == 0 && cell.y == 0 && cell.z == 0;
                DrawItem d = it; d.world.t += space->Offset(cell) + byW; 
                const Vec4 v = cam.ToView(d.world.t); const float away = Length(Vec4(v.x, v.y, v.z, 0)) - d.worldRadius; d.ghost = away < 25; if (own) { all.push_back(d); continue; } d.id = 0; if (std::fabs(Dot(ana, space->Offset({ (float)x, (float)y, (float)z, 0 }))) > 1e-5f) d.cut += items.size() * 3 * (size_t)((x + reach[0]) + (y + reach[1]) * 25 + (z + reach[2]) * 625 + 1); if (away > space->viewDistance ) continue; const bool cut = std::fabs(v.w) <= d.worldRadius; if (!cut && (!d.ghost || !d.outline)) continue;
                d.castShadow = d.castShadow && cut && opt.shadows && Length(Vec4(v.x - lit.x, v.y - lit.y, v.z - lit.z, 0)) < shadows + d.worldRadius;       // the corners of the picture of the shadows, see Frame
                if (!d.castShadow && (v.z < -d.worldRadius || std::fabs(v.x) > v.z * wide + d.worldRadius * slant)) continue;
                all.push_back(std::move(d));
            }
        }
    }
    return all;
}
std::vector<const Light*> RenderData::Lights(const Scene& scene) {
    std::vector<const Light*> r; scene.ForEach([&](GameObject& o) { if (auto* l = o.Get<Light>(); l && l->enabled && o.IsActiveInHierarchy()) r.push_back(l); }); return r;
}
std::vector<const FullscreenEffect*> RenderData::Effects(const Scene& scene) {
    std::vector<const FullscreenEffect*> r; scene.ForEach([&](GameObject& g) { if (g.IsActiveInHierarchy()) for (auto& c : g.components) if (auto* e = dynamic_cast<FullscreenEffect*>(c.get()); e && e->enabled) r.push_back(e); }); return r;
}
FrameData RenderData::Frame(const Camera4& cam, int width, int height, const std::vector<const Light*>& lights, const Environment& env, const RenderOptions& opt, bool& useShadow) {
    FrameData f{};
    float ty = std::tan(cam.fovY / 2), tx = ty * width / height; if (cam.tanX > 0) { tx = cam.tanX; ty = cam.tanY; }
    f.proj = Diagonal({ 1 / tx, 1 / ty, cam.farZ / (cam.farZ - cam.nearZ), 0 });
    f.proj[2][3] = -cam.nearZ * cam.farZ / (cam.farZ - cam.nearZ);
    f.proj[3][2] = 1; f.proj[0][2] = -cam.shiftX / tx; f.proj[1][2] = -cam.shiftY / ty;
    f.basis = cam.basis; f.camPos = cam.pos;
    f.skyTop = env.skyTop; f.skyHorizon = env.skyHorizon; f.ground = env.ground;
    f.up = cam.DirToView(Axis(1));

    const Light* sun = nullptr; int count = 0;
    for (auto* l : lights) {
        if (l->type == Light::Directional) { if (!sun) sun = l; }
        else if (count < 8) {
            f.lightPos[count] = cam.ToView(l->owner->WorldPosition() + Vec4(0, 0, 0, l->owner->WholeShift(cam.pos.w)));
            Vec4 c = Linear(l->color, l->intensity); c.w = l->range;
            f.lightColor[count++] = c;
        }
    }
    useShadow = false;
    if (!sun && opt.lamp) { f.sunDir = cam.DirToView(Normalize(Vec4(0.35f, 0.8f, -0.5f, 0))); f.sunColor = Linear(Vec4(1, 1, 1, 1), 2.2f); }
    if (sun) {
        Vec4 dir = sun->owner->Up();   // towards the light
        f.sunDir = cam.DirToView(dir);
        f.sunColor = Linear(sun->color, sun->intensity);
        // Shadows are cast inside the visible hyperplane, along the light's projection into it.
        Vec4 ana = cam.basis.Col(3), l4 = dir - ana * Dot(dir, ana);
        if (opt.shadows && opt.mode != ViewMode::Projection && Length(l4) > 0.05f) {
            useShadow = true;
            Vec4 l = Normalize(l4), ref = Axis(std::fabs(l.y) > 0.95f ? 2 : 1);
            ref -= ana * Dot(ref, ana);
            Vec4 u = Normalize(ref - l * Dot(ref, l)), r = Normalize(Cross(u, l, ana));
            const float half = 32, depth = 120;
            const Camera4& mid = opt.shadowCamera ? *opt.shadowCamera : cam; Vec4 center = mid.pos + mid.basis.Col(2) * (half * 0.6f);
            // Snap to whole texels in world space so shadow edges do not shimmer as the camera moves.
            float texel = 2 * half / kShadowSize;
            float cu = std::round(Dot(center, u) / texel) * texel - Dot(cam.pos, u), cr = std::round(Dot(center, r) / texel) * texel - Dot(cam.pos, r);
            Vec4 vu = cam.DirToView(u), vr = cam.DirToView(r), vl = cam.DirToView(l);
            float cl = Dot(center - cam.pos, l);
            for (int i = 0; i < 3; i++) { f.shadow[0][i] = vr[i] / half; f.shadow[1][i] = vu[i] / half; f.shadow[2][i] = -vl[i] / depth; f.shadow[3][i] = 0; }
            f.shadow[0][3] = -cr / half; f.shadow[1][3] = -cu / half; f.shadow[2][3] = 0.5f + cl / depth; f.shadow[3][3] = 1;
        }
    }
    f.lens = { tx, ty, opt.sky ? env.fogDensity : 0, useShadow ? 1.0f : 0.0f };
    f.screen = { (float)width, (float)height, (float)count, env.ambient };
    f.time = { opt.time, cam.shiftX, cam.shiftY, 0 };
    return f;
}
ObjectData RenderData::Object(const DrawItem& it, const Camera4& cam, const Surface* m, bool hasImage, bool hasBump, const float wireParams[4], const Vec4& wireColor) {
    ObjectData o;
    Mat4 toView = Transpose(cam.basis);
    o.view = toView * it.world.m;
    if (!it.particles) o.normal = toView * Transpose(Inverse(it.world.m));
    o.offset = cam.ToView(it.world.t);
    o.scale = it.scale;
    o.rotation = toView * it.rotation;
    if (m) {
        o.extra = { m->opacity, (float)m->blend, (m->SeeThrough() || m->depth == Surface::OnlyBehind) && it.mesh && it.mesh->closed ? 1.0f : 0.0f, 0 };
        if (it.particles) { o.extra.z = it.particles->lit ? 1.0f : 0.0f; o.extra.w = it.particles->softness; }
        o.particle = { it.age, it.random, 0, 0 }; o.extra.x *= it.tint.w; if (it.board) { o.particle.z = 1; if (!hasImage) o.extra.x = 0; }      // its colors are multiplied by its opacity already; not drawn yet: nothing to see
        o.texture = { m->mapping == Surface::FitObject ? 0.0f : 1.0f, 1 / std::max(m->textureSize, 0.001f), hasBump ? m->normalStrength : 0, hasImage ? 1.0f : 0.0f };
        o.textureOffset = m->textureOffset;
        auto tint = [&](const Vec4& c) { return Vec4(c.x * it.tint.x, c.y * it.tint.y, c.z * it.tint.z, c.w); };
        o.color = tint(m->color); o.color2 = tint(m->color2);
        o.emissive = { m->emissive.x, m->emissive.y, m->emissive.z, m->emission };
        o.material = { m->roughness, m->specular, (float)m->pattern, std::max(m->patternSize, 0.001f) };
    }
    o.wire = { wireParams[0], wireParams[1], wireParams[2], wireParams[3] };
    o.wireColor = wireColor;
    return o;
}
void RenderData::Sprites(const DrawItem& it, const Camera4& cam, const Surface& m, std::vector<SpriteData>& list) {
    list.clear(); if (it.board) {
        const Vec4 v = cam.ToView(it.world.t); SpriteData q; q.center = { v.x, v.y, v.z, 0 }; q.x = cam.DirToView(it.right); q.y = cam.DirToView(it.up); q.x.w = q.y.w = 0; q.tint = { 1, 1, 1, 1 }; q.size = { 1, 0, 0, 0 };
#if !defined(_WIN32) && !defined(ENGINE_VULKAN)
        q.y = q.y * -1.0f;      // OpenGL keeps what ImGui draws with the bottom row first
#endif
        list.push_back(q); return;
    }
    const ParticleSystem& s = *it.particles; const float shift = s.owner ? s.owner->WholeShift(cam.pos.w) : 0;
    for (auto& p : s.particles) {
        // A ball in 4D, longer along W by `thickness`: its slice is a ball that shrinks with the distance from the visible space.
        float r = s.SizeOf(p) * 0.5f; Vec4 v = cam.ToView(s.PositionOf(p) + Vec4(0, 0, 0, shift)); float away = v.w / std::max(s.thickness * 0.5f, 1e-4f);
        if (r < 1e-5f || std::fabs(away) >= 1 || v.z < cam.nearZ) continue;
        float cut = r * std::sqrt(1 - away * away), turn = s.spin != 0 ? p.random * 6.2831853f + p.age * s.spin * kDeg * (p.random > 0.5f ? 1 : -1) : 0;
        Vec4 x, y;
        if (s.stretch > 0) {                      // along the movement, as seen by the camera
            Vec4 d = cam.DirToView(s.VelocityOf(p)); d.w = 0; Vec4 look = Normalize(Vec4(v.x, v.y, v.z, 0)); d = d - look * Dot(d, look); float l = Length(d);
            y = l > 1e-4f ? d * (1 / l) : Vec4(0, 1, 0, 0); x = Vec4(y.y * look.z - y.z * look.y, y.z * look.x - y.x * look.z, y.x * look.y - y.y * look.x, 0) * cut; y = y * (cut + l * s.stretch * 0.5f);
        } else { float c = std::cos(turn), n = std::sin(turn); x = Vec4(c, n, 0, 0) * cut; y = Vec4(-n, c, 0, 0) * cut; }
        SpriteData q; q.center = { v.x, v.y, v.z, p.age / p.life }; q.x = x; q.x.w = p.random; q.y = y; q.tint = s.ColorOf(p); q.size = { cut, away * r, 0, 0 }; list.push_back(q);
    }
    if (m.blend != Surface::Additive) std::sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.center.z > b.center.z; });
}
void RenderData::Properties(const ShaderInfo& info, const std::vector<ScriptProperty>& values, bool linear, PropertyData& data, std::vector<std::string>& textures) {
    data = {}; textures.clear(); int slot = 0;
    for (auto& d : info.properties) {
        const ScriptProperty* p = &d; bool vec = d.type == ScriptProperty::Color || d.type == ScriptProperty::Vector, text = d.type == ScriptProperty::Texture;
        for (auto& v : values) if (v.name == d.name && (v.type == d.type || (vec && v.type == ScriptProperty::Vector) || (text && v.type == ScriptProperty::String))) p = &v;
        if (text) { textures.push_back(p->text); continue; }
        Vec4& o = data.v[slot++];
        if (d.type == ScriptProperty::Number) o.x = p->number; else if (d.type == ScriptProperty::Bool) o.x = p->flag ? 1.0f : 0.0f;
        else if (d.type == ScriptProperty::Color && linear) { o = Linear(p->vec, 1); o.w = p->vec.w; } else o = p->vec;
    }
}
RenderData::Entry RenderData::MakeEntry(const DrawItem& it, const Surface& m, const Camera4& cam) {
    Vec4 v = cam.ToView(it.world.t); bool mask = m.stencil == Surface::StencilWrite || m.stencil == Surface::StencilWriteInvisible || m.depth == Surface::HidesOnly;
    return { &it, &m, m.SeeThrough() ? 2 : mask ? 0 : 1, m.SeeThrough() ? Length(Vec4(v.x, v.y, v.z, 0)) : 0 };
}
// The material's own number, then stencil masks, then solid objects, then see-through ones from far to near.
bool RenderData::InPicture(const DrawItem& it, const Camera4& cam, const Mat4& proj, SliceBox& box) {
    if (!it.mesh) { box.atEye = true; return true; } const Vec4 c = cam.ToView(it.world.t); Vec4 side[4], p[16]; const float more = it.mesh->radius * 1e-3f + 1e-4f;
    for (int a = 0; a < 4; a++) side[a] = cam.DirToView(it.world.m.Col(a)) * (it.mesh->halfExtent[a] * 1.001f + more);
    for (int i = 0; i < 16; i++) { p[i] = c; for (int a = 0; a < 4; a++) p[i] += side[a] * (i >> a & 1 ? 1.0f : -1.0f); }
    box.low = Vec4(1, 1, 1, 1) * 1e30f; box.high = box.low * -1.0f; bool any = false; auto add = [&](const Vec4& v) { any = true; for (int k = 0; k < 3; k++) { box.low[k] = std::min(box.low[k], v[k]); box.high[k] = std::max(box.high[k], v[k]); } };
    for (int i = 0; i < 16; i++) for (int a = 0; a < 4; a++) if (const int j = i | 1 << a; j != i && (p[i].w <= 0) != (p[j].w <= 0)) add(p[i] + (p[j] - p[i]) * (p[i].w / (p[i].w - p[j].w)));
    if (!any) return false;
    // For the picture: |proj x + shift z| <= z, at the corner that is most likely to be inside.
    if (box.high.z < cam.nearZ || box.low.z > cam.farZ) return false; box.atEye = box.low.z < cam.nearZ * 1.1f + 1e-3f;
    for (int k = 0; k < 2; k++) for (float s : { -1.0f, 1.0f }) {       // s (proj x + shift z) <= z
        const float a = s * proj[k][k], b = s * proj[k][2] - 1; const float least = std::min(a * box.low[k], a * box.high[k]) + std::min(b * std::max(box.low.z, 0.0f), b * box.high.z); if (least > 1e-4f) return false;
    }
    return true;
}
void RenderData::Order(std::vector<Entry>& list) {
    std::stable_sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.s->renderOrder != b.s->renderOrder ? a.s->renderOrder < b.s->renderOrder : a.rank != b.rank ? a.rank < b.rank : a.distance > b.distance; });
}
RenderData::Span RenderData::SpanOf(const Mesh4D& m, const Plane& p) {
    const Span whole{ 0, (uint32_t)m.tets.size(), 0, (uint32_t)m.verts.size() }; if (!m.layers || std::fabs(p.n.w) < 1e-6f) return whole;
    const Vec4& h = m.halfExtent; const float spread = std::fabs(p.n.x) * h.x + std::fabs(p.n.y) * h.y + std::fabs(p.n.z) * h.z, a = (-p.d - spread) / p.n.w, b = (-p.d + spread) / p.n.w; const double low = std::min(a, b) - 1e-5, high = std::max(a, b) + 1e-5; if (high < -0.5 || low > 0.5) return { 0, 0, 0, 0 };
    const int from = (int)std::clamp(std::floor((low + 0.5) * m.layers), 0.0, m.layers - 1.0), to = (int)std::clamp(std::floor((high + 0.5) * m.layers), 0.0, m.layers - 1.0); const uint32_t each = whole.count / m.layers, level = whole.vertices / (m.layers + 1); return { from * each, (to - from + 1) * each, from * level, (to - from + 2) * level };
}
size_t RenderData::CountSlice(const Mesh4D& mesh, const Plane& p) {
    Settle(mesh); static std::vector<uint8_t> in; const Span s = SpanOf(mesh, p); in.resize(mesh.verts.size()); const Vertex4* v = mesh.verts.data(); for (size_t i = s.vertex, n = i + s.vertices; i < n; i++) in[i] = v[i].p.x * p.n.x + v[i].p.y * p.n.y + v[i].p.z * p.n.z + v[i].p.w * p.n.w + p.d >= 0;
    static const uint8_t corners[5] = { 0, 3, 6, 3, 0 }; const uint32_t* q = mesh.tets.data(); size_t r = 0; for (size_t i = s.first, m = i + s.count; i < m; i += 4) r += corners[in[q[i]] + in[q[i + 1]] + in[q[i + 2]] + in[q[i + 3]]]; return r;
}
size_t RenderData::CutSizes::For(const Mesh4D& mesh, const Plane& p) {
    if (mesh.layers) return CountSlice(mesh, p);
    if (!seen || version != mesh.version || Length(n - p.n) * mesh.radius > 1e-6f) { seen = true; version = mesh.version; n = p.n; most.clear(); return CountSlice(mesh, p); }       // the first time in this direction
    constexpr int kSteps = 256;
    if (most.empty()) {
        static std::vector<float> side; side.resize(mesh.verts.size()); float least = 1e30f, high = -1e30f; for (size_t i = 0; i < side.size(); i++) { side[i] = Dot(mesh.verts[i].p, n); least = std::min(least, side[i]); high = std::max(high, side[i]); }
        low = least; step = std::max((high - least) / kSteps, 1e-6f); std::vector<int> change(kSteps + 1); auto at = [&](float v) { return std::clamp((int)((v - low) / step), 0, kSteps - 1); }; const uint32_t* q = mesh.tets.data(); const float soft = step * 0.01f;
        for (size_t i = 0, m = mesh.tets.size(); i < m; i += 4) { const float a = side[q[i]], b = side[q[i + 1]], c = side[q[i + 2]], d = side[q[i + 3]]; change[at(std::min({ a, b, c, d }) - soft)] += 6; change[at(std::max({ a, b, c, d }) + soft) + 1] -= 6; }
        most.resize(kSteps); int sum = 0; for (int i = 0; i < kSteps; i++) most[i] = sum += change[i];
    }
    return most[std::clamp((int)((-p.d - low) / step), 0, kSteps - 1)];
}
void RenderData::Slice(const Mesh4D& mesh, const Vec4& normal, float offset, std::vector<Vertex4>& out) {
    Settle(mesh); static std::vector<float> side; const Span some = SpanOf(mesh, { normal, offset }); out.clear(); side.resize(mesh.verts.size()); const Vertex4* v = mesh.verts.data();
    for (size_t i = some.vertex, n = i + some.vertices; i < n; i++) side[i] = v[i].p.x * normal.x + v[i].p.y * normal.y + v[i].p.z * normal.z + v[i].p.w * normal.w + offset;
    auto cut = [&](uint32_t a, uint32_t b) { float t = side[a] / (side[a] - side[b]); out.push_back({ Lerp(v[a].p, v[b].p, t), Lerp(v[a].n, v[b].n, t), Lerp(v[a].t, v[b].t, t) }); };
    const uint32_t* q = mesh.tets.data(); const float* s = side.data();
    for (size_t i = some.first, m = i + some.count; i < m; i += 4) {
        int k = (s[q[i]] >= 0) + (s[q[i + 1]] >= 0) * 2 + (s[q[i + 2]] >= 0) * 4 + (s[q[i + 3]] >= 0) * 8; if (k == 0 || k == 15) continue;
        uint32_t in[4], ex[4]; int a = 0, b = 0; for (int c = 0; c < 4; c++) if (k >> c & 1) in[a++] = q[i + c]; else ex[b++] = q[i + c];
        if (a == 1) for (int c = 0; c < 3; c++) cut(in[0], ex[c]); else if (b == 1) for (int c = 0; c < 3; c++) cut(in[c], ex[0]);
        else { cut(in[0], ex[0]); cut(in[0], ex[1]); cut(in[1], ex[0]); cut(in[1], ex[0]); cut(in[0], ex[1]); cut(in[1], ex[1]); }
    }
}
