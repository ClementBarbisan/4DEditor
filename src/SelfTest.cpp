// Headless checks: 4DSpace.exe --selftest [math|mesh|physics|convex|rest|query|player|shader|graph|graph2|graph3|particles|script|scene]
// The groups are independent, so they can run side by side; without a name all of them run.
#include "engine/Results.h"
#include "engine/Net.h"
#include "editor/FbxFile.h"
#include "engine/RenderData.h"
#include "engine/Sound.h"
#include "engine/UI.h"
#include "engine/CppScripts.h"
#include "editor/CppProject.h"
#include "editor/Platform.h"
#include <random>
#include <thread>
#include "engine/Animation.h"
#include "engine/Assets.h"
#include "engine/Convex4D.h"
#include "engine/CustomShader.h"
#include "engine/Particles.h"
#include "engine/Renderer.h"
#undef near
#undef far
#include "engine/ShaderGraph.h"
#include "engine/Actions.h"
#include "engine/Input.h"
#include "engine/Pads.h"
#include "editor/Code.h"
#include "engine/Log.h"
#include "engine/Mesh4D.h"
#include "editor/ModelImport.h"
#include "editor/Reference.h"
#include "engine/Image.h"
#include "engine/Script.h"
#include "engine/Physics4D.h"
#include "game/Behaviours.h"
#include "engine/VR.h"
#include "vr/Simulated.h"
#include <array>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <map>
#include <random>
#include <set>

static int failures = 0;
static void Check(bool ok, const char* what, double got = 0, double want = 0) {
    printf("%s  %-52s got %.4f  want %.4f\n", ok ? "ok  " : "FAIL", what, got, want);
    if (!ok) failures++;
}
static void Near(double got, double want, double tol, const std::string& what) { Check(std::fabs(got - want) <= tol, what.c_str(), got, want); }

static void TestMath() {
    // --- rotations
    Angles6 e{ { 20, -35, 50, 15, -25, 40 } };
    Mat4 r = FromAngles(e), back = FromAngles(ToAngles(r));
    float err = 0, orth = 0; Mat4 id = r * Transpose(r);
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { err = std::max(err, std::fabs(r[i][j] - back[i][j])); orth = std::max(orth, std::fabs(id[i][j] - (i == j))); }
    Near(err, 0, 1e-5, "angles round trip"); Near(orth, 0, 1e-5, "rotation is orthonormal");
    Vec4 c = Cross(r.Col(0), r.Col(1), r.Col(2));
    Near(std::fabs(Dot(c, r.Col(3))), 1, 1e-5, "4D cross product");

}

static void TestMeshes() {
    // --- meshes: hypervolume by the divergence theorem, and every tetrahedron face shared by exactly two
    const double pi = kPi;
    std::map<std::string, std::pair<double, double>> volume = {   // expected, relative tolerance (curved shapes are faceted)
        { "Tesseract", { 1, 1e-4 } }, { "Hypersphere", { pi * pi / 32, 0.03 } }, { "Spherinder", { pi / 6, 0.03 } },
        { "Cubinder", { pi / 4, 0.01 } }, { "Duocylinder", { pi * pi / 16, 0.02 } }, { "Hypercone", { pi / 24, 0.03 } },
        { "5-Cell", { std::sqrt(5.0) / 96 * std::pow(0.6 * std::sqrt(2.5), 4), 1e-3 } }, { "16-Cell", { 2.0 / 3 * std::pow(0.6, 4), 1e-3 } },
        { "24-Cell", { 2 * std::pow(0.6, 4), 1e-3 } },
        { "Spheritorus", { 2 * pi * 0.38 * 4 / 3 * pi * std::pow(0.17, 3), 0.08 } }, { "Tiger", { 4 * pi * pi * 0.36 * 0.36 * pi * 0.12 * 0.12, 0.08 } } };
    for (auto& name : MeshNames()) {
        const Mesh4D& m = *GetMesh(name);
        double vol = 0; bool outward = true;
        std::map<std::array<int, 12>, int> faces;
        for (size_t t = 0; t < m.tets.size(); t += 4) {
            Vec4 p[4], ns; for (int k = 0; k < 4; k++) { p[k] = m.verts[m.tets[t + k]].p; ns += m.verts[m.tets[t + k]].n; }
            if (!m.closed) { const float flat = 0.1f; for (auto& q : p) q.y *= flat; ns.y /= flat; }   // terrain: check at typical proportions
            Vec4 n = Cross(p[1] - p[0], p[2] - p[0], p[3] - p[0]);
            if (Length(n) < 1e-9f) continue;                      // collapsed at a pole
            if (Dot(n, ns) < 0) n = -n;
            if (Dot(Normalize(n), Normalize(ns)) < 0.6f) outward = false;
            vol += Dot(n, p[0]) / 24.0;
            for (int s = 0; s < 4; s++) {
                std::array<std::array<int, 4>, 3> q; int k = 0;
                for (int i = 0; i < 4; i++) if (i != s) { for (int a = 0; a < 4; a++) q[k][a] = (int)std::lround(p[i][a] * 5000); k++; }
                std::sort(q.begin(), q.end());
                if (q[0] == q[1] || q[1] == q[2]) continue;
                std::array<int, 12> key; for (int i = 0; i < 12; i++) key[i] = q[i / 4][i % 4];
                faces[key]++;
            }
        }
        Check(outward, (name + ": normals agree with geometry").c_str());
        if (!m.closed) continue;
        auto v = volume.find(name);
        if (v != volume.end()) Near(vol, v->second.first, v->second.first * v->second.second, name + ": hypervolume");
        else Check(vol > 0, (name + ": hypervolume positive").c_str(), vol);
        int open = 0; for (auto& f : faces) open += f.second & 1;
        Check(open == 0, (name + ": boundary is closed").c_str(), open);
    }
    Near((double)GetMesh("600-Cell")->tets.size() / 4, 600, 0, "600-cell has 600 cells");
    Near((double)GetMesh("120-Cell")->edges.size() / 2, 1200, 0, "120-cell has 1200 edges");
    Camera4 cam; Affine4 box; box.t = { 0, 0, 5, 0.3f };
    Near(RaycastSlice(*GetMesh("Tesseract"), box, Axis(2)), 4.5, 1e-4, "ray hits tesseract slice");
    box.t.w = 0.7f;
    Near(RaycastSlice(*GetMesh("Tesseract"), box, Axis(2)), -1, 0, "ray misses tesseract outside the slice");
}

static void TestPhysics() {
    // --- physics
    auto body = [](Scene& s, int shape, Vec4 pos) {
        auto* o = s.Create("body"); o->transform.position = pos;
        auto* col = o->Add<Collider>(); col->shape = shape; o->Add<Rigidbody>(); return o; };
    auto ground = [](Scene& s) { auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 40,1,40,40 }; f->Add<Collider>(); };
    auto run = [](Scene& s, float t) { Physics4D p; for (int i = 0; i < t * 120; i++) p.Step(s, 1 / 120.0f); };
    { Scene s; auto* o = body(s, Collider::Hypersphere, { 0,50,0,0 }); o->Get<Rigidbody>()->linearDamping = 0; run(s, 1);
      Near(o->transform.position.y, 50 - 4.905, 0.06, "free fall for one second"); }
    { Scene s; ground(s); auto* o = body(s, Collider::Hypersphere, { 0,3,0,0 }); run(s, 5); Near(o->transform.position.y, 0.5, 0.02, "hypersphere rests on floor"); }
    { Scene s; ground(s); auto* o = body(s, Collider::Hyperbox, { 0,3,0,0 }); o->transform.rotation = FromAngles({ { 20,10,30,15,25,5 } }); run(s, 12);
      Near(o->transform.position.y, 0.5, 0.02, "tumbled tesseract settles on a cell");
      Near(Length(o->Get<Rigidbody>()->velocity), 0, 0.05, "tumbled tesseract is still"); }
    { Scene s; ground(s); GameObject* top = nullptr; for (int i = 0; i < 5; i++) top = body(s, Collider::Hyperbox, { 0, 0.5f + i, 0, 0 }); run(s, 10);
      Near(top->transform.position.y, 4.5, 0.06, "stack of five stays up"); Near(Length(top->transform.position - Vec4(0, 4.5f, 0, 0)), 0, 0.1, "stack does not drift"); }
    { Scene s; s.env.gravity = {}; auto* a = body(s, Collider::Hyperbox, { -2,0.2f,0,0.3f }); auto* b = body(s, Collider::Hyperbox, { 2,0,0.1f,0 });
      for (auto* o : { a, b }) { o->Get<Rigidbody>()->linearDamping = o->Get<Rigidbody>()->angularDamping = 0; }
      a->Get<Rigidbody>()->velocity = { 4,0,0,0 }; run(s, 3);
      Vec4 p = a->Get<Rigidbody>()->velocity + b->Get<Rigidbody>()->velocity;
      Near(Length(p - Vec4(4, 0, 0, 0)), 0, 1e-3, "collision conserves momentum");
      float w = 0; for (int i = 3; i < 6; i++) w += std::fabs(a->Get<Rigidbody>()->angular.b[i]);
      Check(w > 0.01f, "off-centre hit spins into W", w); }
}

static const char* kConvexMeshes[] = { "5-Cell", "16-Cell", "24-Cell", "120-Cell", "600-Cell", "Duoprism 3x6", "Tesseract", "Spherinder", "Cubinder", "Duocylinder", "Hypercone", "Hypersphere" };

// Checks CollideConvex against facts that do not depend on how it works.
static void TestConvex(unsigned seed) {
    std::mt19937 rng(seed); std::normal_distribution<float> g; std::uniform_real_distribution<float> u;
    auto dir = [&] { return Normalize(Vec4(g(rng), g(rng), g(rng), g(rng))); };
    auto rotation = [&] { Mat4 m; for (int c = 0; c < 4; c++) m.SetCol(c, dir()); return Orthonormalize(m); };
    const double pi = kPi;
    auto moment = [&](const char* n, Vec4 want, float com, float tol) { auto* s = GetConvexShape(n);
        Near(Length(s->moment - want), 0, tol, std::string(n) + ": moment of inertia"); Near(Length(s->centroid - Vec4(0, com, 0, 0)), 0, 2e-3, std::string(n) + ": centre of mass"); };
    float t = 1 / 12.0f; moment("Tesseract", { t, t, t, t }, 0, 1e-4f); moment("Cubinder", { 0.0625f, t, 0.0625f, t }, 0, 1e-3f);
    moment("Duocylinder", { 0.0625f, 0.0625f, 0.0625f, 0.0625f }, 0, 1e-3f); moment("Spherinder", { 0.05f, t, 0.05f, 0.05f }, 0, 2e-3f); moment("Hypersphere", { 1 / 24.0f, 1 / 24.0f, 1 / 24.0f, 1 / 24.0f }, 0, 2e-3f);
    moment("Hypercone", { 1 / 30.0f * 1.0f, 2 / 75.0f, 1 / 30.0f, 1 / 30.0f }, -0.3f, 6e-3f); (void)pi;

    // Every support point really is on the drawn mesh's hull.
    for (auto* n : kConvexMeshes) {
        ConvexInstance s; s.shape = GetConvexShape(n); float worst = 0;
        for (int k = 0; k < 200; k++) { Vec4 d = dir(); float mesh = -1e9f; for (auto& v : GetMesh(n)->verts) mesh = std::max(mesh, Dot(v.p, d)); worst = std::max(worst, std::fabs(mesh - Dot(ConvexSupport(s, d), d))); }
        Near(worst, 0, s.shape->kind == ConvexShape::Polytope ? 1e-5 : 0.02, std::string(n) + ": support matches the mesh");
    }

    // Random pairs: moving by the reported depth must separate them, moving slightly less must not, and
    // no sampled direction may offer a clearly shorter way out.
    int hits = 0, misses = 0, notSeparated = 0, tooDeep = 0, beaten = 0, badContact = 0, wrongMiss = 0; double worst = 0;
    auto extent = [](const ConvexInstance& a, const ConvexInstance& b, const Vec4& n) { return Dot(ConvexSupport(a, n) - ConvexSupport(b, -n), n); };
    for (int k = 0; k < 6000; k++) {
        ConvexInstance a, b;
        a.shape = GetConvexShape(kConvexMeshes[rng() % 12]); b.shape = GetConvexShape(kConvexMeshes[rng() % 12]);
        a.rot = rotation(); b.rot = rotation();
        for (int i = 0; i < 4; i++) { a.scale[i] = 0.5f + 1.5f * u(rng); b.scale[i] = k % 3 ? 0.5f + 1.5f * u(rng) : 1; }
        if (k % 5 == 0) { b.shape = PointShape(); b.radius = 0.2f + u(rng) * 0.5f; b.scale = { 1, 1, 1, 1 }; }
        a.origin = Vec4(20, -3, 7, 11); b.origin = a.origin + dir() * (u(rng) * 1.6f);
        Vec4 n; float depth; std::vector<ConvexContact> c, c2;
        float shortest = 1e9f; Vec4 sd; for (int i = 0; i < 300; i++) { Vec4 d = dir(); float e = extent(a, b, d); if (e < shortest) { shortest = e; sd = d; } }
        for (float step = 0.1f; step > 1e-4f; step *= 0.8f) for (int i = 0; i < 12; i++) { Vec4 d = Normalize(sd + dir() * step); float e = extent(a, b, d); if (e < shortest) { shortest = e; sd = d; } }
        if (!CollideConvex(a, b, n, depth, c)) { misses++; if (extent(a, b, n) > 1e-4f) { wrongMiss++; printf("      missed pair %d: kinds %d/%d, radius %.2f, overlap %.4f\n", k, a.shape->kind, b.shape->kind, b.radius, shortest); } continue; }
        hits++;
        if (shortest < depth * 0.94f - 2e-3f) { beaten++; printf("      pair %d: kinds %d/%d verts %d/%d, depth %.4f, brute force %.4f\n", k, a.shape->kind, b.shape->kind, (int)a.shape->verts.size(), (int)b.shape->verts.size(), depth, shortest); }
        worst = std::max(worst, (double)(depth - shortest));
        ConvexInstance far = b, near = b; Vec4 n2; float d2;
        far.origin += n * (depth + 1e-3f); if (CollideConvex(a, far, n2, d2, c2) && d2 > 5e-4f) notSeparated++;
        near.origin += n * (depth * 0.9f - 1e-3f); if (depth > 0.01f && !CollideConvex(a, near, n2, d2, c2)) tooDeep++;
        for (auto& p : c) {   // contacts lie in both shapes (within the overlap): check against sampled planes
            for (int i = 0; i < 20; i++) { Vec4 d = dir(); if (Dot(p.p - ConvexSupport(a, d), d) > depth + 0.01f || Dot(p.p - ConvexSupport(b, d), d) > depth + 0.01f) { badContact++; printf("      stray contact in pair %d: kinds %d/%d, radius %.2f, depth %.4f, %d contacts, off by %.4f\n", k, a.shape->kind, b.shape->kind, b.radius, depth, (int)c.size(), std::max(Dot(p.p - ConvexSupport(a, d), d), Dot(p.p - ConvexSupport(b, d), d)) - depth); break; } }
        }
    }
    Check(hits > 1000 && misses > 500, "random pairs cover hits and misses", hits, misses);
    Near(wrongMiss, 0, 0, "every miss is proven by a separating direction"); Near(notSeparated, 0, 0, "reported depth separates the pair"); Near(tooDeep, 0, 0, "reported depth is not exaggerated");
    Near(beaten, 0, 0, "no shorter way out exists"); Near(badContact, 0, 0, "contact points lie in the overlap");
    printf("      largest depth excess over the brute-force minimum: %.4f\n", worst);

    // The gap that a bounding hypersphere would get wrong: a ball just past a 5-cell's flat side.
    { ConvexInstance a, b; a.shape = GetConvexShape("5-Cell"); auto& pl = a.shape->planes[0]; b.shape = PointShape(); b.radius = 0.2f; Vec4 n; float d; std::vector<ConvexContact> c;
      b.origin = pl.n * (pl.d + 0.201f); Check(!CollideConvex(a, b, n, d, c), "ball beside a 5-cell does not touch it");
      b.origin = pl.n * (pl.d + 0.199f); bool hit = CollideConvex(a, b, n, d, c); Check(hit && Dot(n, pl.n) > 0.99999f, "ball touching a 5-cell gets the cell normal", hit ? d : -1, 0.001); }
}

// Every convex shape must come to rest exactly on the floor.
static void TestRest() {
    Angles6 tilt{ { 20, 10, 30, 15, 25, 5 } };
    for (auto* n : kConvexMeshes) {
        Scene s; auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 40,1,40,40 }; f->Add<Collider>();
        auto* o = s.Create("body"); o->transform.position = { 3, 2, 2, -4 }; o->transform.rotation = FromAngles(tilt); o->Add<MeshRenderer>()->mesh = n; o->Add<Collider>()->shape = Collider::Convex; o->Add<Rigidbody>();
        Physics4D p; float peak = 0; for (int i = 0; i < 1800; i++) { p.Step(s, 1 / 120.0f); if (i > 600) peak = std::max(peak, std::fabs(o->Get<Rigidbody>()->velocity.y)); }
        Affine4 w = o->World(); float low = 1e9f; for (auto& v : GetMesh(n)->verts) low = std::min(low, w.Point(v.p).y);
        Near(low, 0, GetConvexShape(n)->kind == ConvexShape::Polytope ? 0.012 : 0.025, std::string(n) + ": rests on the floor");
        Near(peak, 0, 0.15, std::string(n) + ": does not jitter");
    }
    { Scene s; auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 40,1,40,40 }; f->Add<Collider>(); GameObject* top = nullptr;
      for (int i = 0; i < 4; i++) { top = s.Create("c"); top->transform.position = { 0, 0.5f + i, 0, 0 }; top->Add<MeshRenderer>()->mesh = "Cubinder"; top->Add<Collider>()->shape = Collider::Convex; top->Add<Rigidbody>(); }
      Physics4D p; for (int i = 0; i < 1200; i++) p.Step(s, 1 / 120.0f); Near(Length(top->transform.position - Vec4(0, 3.5f, 0, 0)), 0, 0.12, "stack of four cubinders stays up"); }
    { Scene s; auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 40,1,40,40 }; f->Add<Collider>();
      for (int i = 0; i < 36; i++) { auto* o = s.Create("b"); o->transform.position = { (i % 3) * 1.1f, 1.0f + (i / 9) * 1.3f, (i / 3 % 3) * 1.1f, (i % 2) * 0.4f }; o->Add<MeshRenderer>()->mesh = kConvexMeshes[i % 12]; o->Add<Collider>()->shape = Collider::Convex; o->Add<Rigidbody>(); }
      Physics4D p; auto t0 = std::chrono::steady_clock::now(); double worst = 0;
      for (int i = 0; i < 480; i++) { auto a = std::chrono::steady_clock::now(); p.Step(s, 1 / 120.0f); worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count()); }
      double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 480; float low = 1e9f;
      s.ForEach([&](GameObject& o) { if (o.name == "b") low = std::min(low, o.World().t.y); });
      Check(low > 0, "pile of 36 mixed shapes stays above the floor", low); printf("      pile of 36: %.2f ms per step on average, %.2f ms at worst (budget 8.33)\n", ms, worst); }
}

static void TestScene() {
    Mat4 r = FromAngles({ { 20, -35, 50, 15, -25, 40 } });
    // --- scene
    { Scene s; BuildSampleScene(s); std::string t = s.Save().Dump(), err2; Json j; bool ok = Json::Parse(t, j, err2);
      Scene u; if (ok) u.Load(j);
      std::string t2 = u.Save().Dump(); Json j2; Json::Parse(t2, j2, err2); Scene v; v.Load(j2);
      Check(ok && v.Save().Dump().size() > 1000 && u.Find("Player") && u.Find("Main Camera")->parent == u.Find("Player"), "sample scene saves and loads");
      auto* crate = s.Find("Tesseract Stack")->children.back().get(); float y0 = crate->World().t.y;
      auto* gem = s.Find("Vault Gem"); s.Find("Player")->SetWorldPosition({ -9, 0.6f, -4, 5 });
      Physics4D p;
      for (int i = 0; i < 60 * 8; i++) {   // drive the player from ana (+W) back to W = 0, inside the sealed vault
          s.Update(1 / 60.0f); auto* rb = s.Find("Player")->Get<Rigidbody>(); rb->velocity.w = -2; p.Update(s, 1 / 60.0f); }
      (void)gem;
      Near(crate->World().t.y, y0, 0.1, "sample crate pyramid stays up");
      Check(s.score == 1 && !s.Find("Vault Gem"), "vault gem reachable through W", s.score, 1); }
    { Scene a, b; BuildSampleScene(a); BuildIslandsScene(b); Json ja = a.Save(), jb = b.Save();
      auto refs = a.References().scenes; Check(std::set<std::string>(refs.begin(), refs.end()) == std::set<std::string>{ "Islands", "Showcase" }, "portal targets are found for builds");
      Scene s; s.Load(ja); Physics4D p;
      auto touch = [&](const char* what) { s.Find("Player")->SetWorldPosition(s.Find(what)->World().t); for (int i = 0; i < 3; i++) { s.Update(1 / 60.0f); p.Update(s, 1 / 60.0f); } };
      touch("Ana Gem"); Check(s.score == 1 && !s.Find("Ana Gem"), "gem collected before leaving", s.score, 1);
      touch("Portal"); Check(s.nextScene == "Islands", "portal requests its target scene");
      s.SwitchTo(jb); p.Reset(); Check(s.name == "Islands" && s.score == 1 && s.nextScene.empty(), "score survives the switch", s.score, 1);
      for (int i = 0; i < 60; i++) { s.Update(1 / 60.0f); p.Update(s, 1 / 60.0f); }
      Near(s.Find("Player")->World().t.y, 0.5, 0.05, "player stands on the first island");
      touch("Portal"); Check(s.nextScene == "Sample", "portal leads back");
      s.SwitchTo(ja); p.Reset(); s.Update(1 / 60.0f); Check(!s.Find("Ana Gem") && s.Find("Kata Gem"), "collected gem stays collected"); }
    { Scene s; auto* a = s.Create("a"); auto* b = s.Create("b", a); auto* d = s.Create("d");
      a->transform.position = { 1,2,3,4 }; a->transform.rotation = r; b->transform.position = { 1,0,0,1 };
      Vec4 before = b->World().t; s.Reparent(*b, d);
      Near(Length(b->World().t - before), 0, 1e-4, "reparent keeps world position"); Check(!s.Reparent(*d, b), "reparent rejects cycles"); }
}

// Raycasts are compared with walking along the ray and asking the collision solver at every step.
static void TestQueries() {
    std::mt19937 rng(5); std::uniform_real_distribution<float> u(-1, 1); auto rv = [&](float s) { return Vec4(u(rng), u(rng), u(rng), u(rng)) * s; };
    auto rot = [&] { Angles6 a; for (float& x : a.a) x = u(rng) * 180; return FromAngles(a); };
    std::vector<std::string> shapes{ "box", "sphere" }; for (auto& m : MeshNames()) if (GetConvexShape(m)) shapes.push_back(m);
    for (auto& name : shapes) for (float radius : { 0.0f, 0.3f }) {
        int wrong = 0, hits = 0, badNormal = 0; float worst = 0;
        for (int k = 0; k < 60; k++) {
            Scene s; auto* o = s.Create("o"); auto* c = o->Add<Collider>(); o->transform.rotation = rot(); o->transform.position = rv(1);
            if (name == "sphere") c->shape = Collider::Hypersphere; else if (name != "box") { c->shape = Collider::Convex; o->Add<MeshRenderer>()->mesh = name; }
            o->transform.scale = name == "sphere" ? Vec4(1, 1, 1, 1) * (1 + 0.5f * u(rng)) : Vec4(1, 1, 1, 1) + rv(0.5f);
            Vec4 from = o->transform.position + Normalize(rv(1)) * 4, dir = Normalize(o->transform.position + rv(0.35f) - from);
            RayHit h; bool got = Raycast(s, from, dir, 8, h, radius); float first = -1;
            for (float t = 0; t < 8 && first < 0; t += 0.02f) if (!OverlapSphere(s, from + dir * t, radius + 1e-4f).empty()) first = t;
            if (first > 0 && !got) wrong++;                  // the walk may step over a grazing touch, but a ray may not miss what it found
            if (got && first >= 0) { hits++; worst = std::max(worst, h.distance > first ? h.distance - first : std::max(0.0f, first - h.distance - 0.02f)); }
            if (got && first < 0 && OverlapSphere(s, from + dir * h.distance, radius + 0.003f).empty()) wrong++;
            if (got && (Dot(h.normal, dir) > 1e-3f || std::fabs(Length(h.normal) - 1) > 1e-3f || !OverlapSphere(s, h.point + h.normal * 0.02f, 0.005f).empty() || OverlapSphere(s, h.point, 0.005f).empty())) badNormal++;
        }
        if (wrong || hits <= 12) printf("      %d wrong, %d hits\n", wrong, hits);
        Check(wrong == 0 && hits > 12 && worst < 0.004f, (name + (radius ? ": ball sweep" : ": raycast")).c_str(), worst, 0); Near(badNormal, 0, 0, name + (radius ? ": sweep points and normals" : ": points and normals"));
    }
    { Scene s; auto* t = s.Create("t"); t->Add<Collider>()->shape = Collider::Terrain; t->transform.scale = { 110, 9, 110, 110 }; float worst = 0; int hits = 0, wrong = 0;
      for (int k = 0; k < 300; k++) {
          Vec4 from(u(rng) * 50, 14 + 4 * u(rng), u(rng) * 50, u(rng) * 50), dir = Normalize(Vec4(u(rng), -0.4f + 0.3f * u(rng), u(rng), u(rng))); RayHit h; bool got = Raycast(s, from, dir, 200, h); float first = -1;
          auto under = [&](float d) { Vec4 p = from + dir * d; return std::fabs(p.x) < 55 && std::fabs(p.z) < 55 && std::fabs(p.w) < 55 && p.y < TerrainHeight(p.x / 110, p.z / 110, p.w / 110) * 9; };
          for (float d = 0; d < 200 && first < 0; d += 0.02f) if (under(d)) first = d;
          if (got != (first >= 0)) wrong++; else if (got) { hits++; worst = std::max(worst, std::fabs(h.distance - first)); } }
      Check(hits > 100 && wrong <= 1 && worst < 0.05f, "terrain raycasts", worst, wrong); }
    { Scene s; auto add = [&](const char* n, Vec4 p, GameObject* parent = nullptr) { auto* o = s.Create(n, parent); o->transform.position = p; o->Add<Collider>(); return o; };
      auto* a = add("a", { 0,0,3,0 }); auto* b = add("b", { 0,0,6,0 }); auto* t = add("t", { 0,0,1.5f,0 }); t->Get<Collider>()->isTrigger = true; auto* w = add("w", { 0,0,4.5f,2 }); auto* kid = add("kid", { 0,0,1.4f,0 }, a);
      Vec4 z(0, 0, 1, 0); auto all = RaycastAll(s, {}, z, 100); Check(all.size() == 3 && all[0].object == a && all[1].object == kid && all[2].object == b, "all hits, nearest first", (double)all.size(), 3);
      Near(all[0].distance, 2.5, 1e-4, "distance to a cell"); Near(Length(all[0].normal + z), 0, 1e-4, "normal of a cell"); QueryFilter f; f.ignore = { a }; RayHit h; Check(Raycast(s, {}, z, 100, h, 0, f) && h.object == b, "ignored objects include their children");
      f = {}; f.triggers = true; Check(Raycast(s, {}, z, 100, h, 0, f) && h.object == t, "triggers on request"); Check(!Raycast(s, {}, z, 2, h), "reach is limited"); Check(Raycast(s, { 0,0,3,0 }, z, 100, h) && h.object == kid, "a ray may start inside a collider");
      Check(Raycast(s, { 0,0,4.5f,0 }, { 0,0,0,1 }, 100, h) && h.object == w, "rays along W"); Check(!Raycast(s, {}, Vec4(), 100, h), "a zero direction hits nothing");
      Check(OverlapSphere(s, { 0,0,4.5f,0 }, 1.45f).size() == 3 && OverlapSphere(s, { 0,0,4.5f,0 }, 1.55f).size() == 4, "overlap reaches along W"); Check(OverlapBox(s, { 0,0,4.5f,0 }, { 1,1,1.9f,1 }, Mat4()).empty() == false && OverlapBox(s, { 5,0,4.5f,0 }, { 1,1,9,9 }, Mat4()).empty(), "box overlap");
      b->active = false; Check(OverlapSphere(s, { 0,0,6,0 }, 0.5f).empty(), "inactive colliders are left out"); }
    { Scene s; auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 20,1,20,20 }; f->Add<Collider>(); std::vector<GameObject*> o; int k = 0;
      for (const char* m : { "Tesseract", "Hypersphere", "24-Cell", "Duocylinder" }) { auto* b = s.Create(m); b->transform.position = { k++ * 3.0f - 4, 1.2f, 0, 0 }; b->Add<MeshRenderer>()->mesh = m; b->Add<Collider>()->shape = k == 1 ? Collider::Hyperbox : k == 2 ? Collider::Hypersphere : Collider::Convex; b->Add<Rigidbody>(); o.push_back(b); }
      for (auto* b : o) Check(!AreTouching(s, *b, *f), "not touching while in the air"); Physics4D p; for (int i = 0; i < 240; i++) p.Update(s, 1 / 60.0f);
      int lost = 0; for (int i = 0; i < 120; i++) { p.Update(s, 1 / 60.0f); bool g = o[0]->Get<Rigidbody>()->grounded; for (auto* b : o) lost += !AreTouching(s, *b, *f) || !AreTouching(s, *f, *b); Touching(s, *f); RayHit h; Raycast(s, { 0,5,0,0 }, { 0,-1,0,0 }, 50, h); if (g != o[0]->Get<Rigidbody>()->grounded) lost += 1000; }
      Near(lost, 0, 0, "resting shapes keep touching; questions change nothing"); Near((double)Touching(s, *f).size(), 4, 0, "list of touching objects"); }
    { Scene s; for (int i = 0; i < 300; i++) { auto* o = s.Create("o"); o->transform.position = rv(20); o->Add<MeshRenderer>()->mesh = i % 2 ? "24-Cell" : "120-Cell"; o->Add<Collider>()->shape = Collider::Convex; }
      auto t0 = std::chrono::steady_clock::now(); RayHit h; for (int i = 0; i < 1000; i++) Raycast(s, rv(20), rv(1), 100, h);
      printf("      raycast among 300 shapes: %.1f us\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 1000); }
}

static void TestInput() {
    using namespace Actions; const float dt = 1 / 60.0f; SetProject(Defaults()); auto frames = [](const char* keys, int n = 1, float dx = 0, float dy = 0) { Input::Simulate(keys); Input::SimulateMouse(dx, dy); for (int i = 0; i < n; i++) Input::NewFrame(nullptr); };
    // --- text of bindings
    for (const char* t : { "E", "-Q", "Shift+Wheel", "-MouseRight+MouseY", "PadRightX*0.5", "-PadLT+PadRightX*2", "0", "F12", "VRRightY" }) { Binding b; Check(Parse(t, b) && Text(b) == t, (std::string("reads and writes ") + t).c_str()); }
    for (const char* t : { "", "-", "Nope", "E*", "E*0", "Nope+E", "E+E", "E*x", "MouseX+E", "Shift+" }) { Binding b; Check(!Parse(t, b), (std::string("refuses '") + t + "'").c_str()); }
    for (int i = 0; i < (int)Key::Count; i++) if (Input::FromName(Input::Name((Key)i)) != (Key)i) Check(false, Input::Name((Key)i)); for (int i = 0; i < (int)Analog::Count; i++) if (Input::AnalogFromName(Input::Name((Analog)i)) != (Analog)i || Input::FromName(Input::Name((Analog)i)) != Key::Count) Check(false, Input::Name((Analog)i));
    // --- values and presses
    frames(""); frames("E"); Near(Value(kMoveW).held, 1, 0, "E moves ana"); frames("EQ"); Near(Value(kMoveW).held, 0, 0, "both keys cancel out"); frames("[PadLB]"); Near(Value(kMoveW).held, -1, 0, "a gamepad works too"); Check(Input::LastUsed() == Device::Pad && Hint(kJump, Device::Pad) == "Pad A", "and is noticed");
    frames(""); frames("_"); Check(Pressed("Jump") && Down("Jump"), "a press begins"); frames("_"); Check(!Pressed("Jump") && Down("Jump"), "and lasts"); frames("_[PadA]"); Check(Pressed("Jump"), "another binding presses again"); frames(""); Check(!Down("Jump"), "until all are released");
    frames("[PadLeftX=0.5]"); Near(Value(kMoveRight).held, 0.5, 1e-5, "sticks go halfway"); frames("", 1, 50, 20); Near(Value(kLookRight).moved, 0.5, 1e-5, "the mouse moves"); Near(Value(kLookUp).moved, -0.2, 1e-5, "up is up"); Near(Value(kTurnW).moved, 0, 0, "and does not turn into W");
    frames("[MouseRight]", 1, 50, 20); Near(Value(kTurnW).moved, 0.5, 1e-5, "unless the right button is held"); Near(Value(kLookRight).moved, 0, 0, "which pauses looking");
    Map m = Defaults(); m.Set(kMoveW, { "Wheel" }, true); m.Set(kMoveW, { "E", "-Q" }, false); m.Set(kMoveW, { "Shift+Wheel*3" }, true); SetProject(m); frames("E"); Near(Value(kMoveW).held, 0, 0, "a key that was taken away does nothing"); frames("[Wheel=1]"); Near(Value(kMoveW).moved, 1, 0, "the wheel does"); frames("[Shift][Wheel=-1]"); Near(Value(kMoveW).moved, -3, 0, "with Shift only the other binding counts"); frames(""); Near(Value(kMoveW).moved, 0, 0, "the wheel stops by itself");
    // --- listening for a new key
    frames(""); frames("K"); Check(Listen(false) == "K", "hears a key"); frames("K"); Check(Listen(false).empty(), "only once"); frames("[Wheel=-1]"); Check(Listen(true) == "-Wheel" && Listen(false) == "WheelDown", "hears the wheel"); frames(""); frames("[PadLeftY=-1]"); Check(Listen(true) == "-PadLeftY", "hears a stick"); frames("");
    // --- files
    Action own; own.name = "Zoom"; own.axis = true; own.plus = "In"; own.minus = "Out"; { Binding b; Parse("PageUp", b); own.bindings.push_back(b); } m.actions.push_back(own); m.w.mode = WStyle::Steps; m.w.step = 2; m.w.drift = false; std::string text = m.Save().Dump(), e; Json j; Map r = Defaults(); Check(Json::Parse(text, j, e), "the file is JSON"); r.Load(j); Check(r.Save().Dump() == text, "a map comes back as it was"); Check(r.Find("Zoom") && r.Find("Zoom")->minus == "Out" && !GoodName(r, "Zoom") && !GoodName(r, "Space") && GoodName(r, "Dash"), "own actions too");
    Json bad; Json::Parse("{\"w\":{\"mode\":\"no\",\"step\":-5},\"actions\":[{\"name\":\"Jump\",\"bindings\":[\"Nope\",\"J\",3]},{\"bindings\":[]},7]}", bad, e); Map d = Defaults(); d.Load(bad); Check(d.Find("Jump")->bindings.size() == 1 && d.w.step == 0.01f && d.w.mode == WStyle::Glide && d.actions.size() == Defaults().actions.size(), "a strange file does no harm");
    static std::string kept; kept.clear(); SetProject(r); SetUserStore([](const std::string& t) { kept = t; }, ""); { Binding b; Parse("J", b); Current().Find("Jump")->bindings = { b }; } SaveUser(); Check(kept.find("Jump") != std::string::npos && kept.find("Zoom") == std::string::npos && kept.find("mode") == std::string::npos, "a player's file has only what differs"); Restore(); Check(Current().Find("Jump")->bindings.size() == 1 && Current().w.step == 2, "and lies on top of the project's"); SetUserStore(nullptr, ""); SetUserFile(""); Check(Current().Find("Jump")->bindings.size() == 3, "without it the project's count");
    // --- the player
    for (const char* type : { "FirstPersonController", "ThirdPersonController" }) {
        auto play = [&](const Map& map, auto what) { SetProject(map); Scene s; Physics4D ph; auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 200,1,200,200 }; f->Add<Collider>(); auto* p = s.Create("Player"); p->transform.position = { 0,0.5f,0,0 }; p->Add(type); s.gameInput = true; auto run = [&](const char* keys, int n, float dy = 0) { Input::Simulate(keys); Input::SimulateMouse(0, dy); for (int i = 0; i < n; i++) { Input::NewFrame(nullptr); s.Update(dt); ph.Update(s, dt); } }; run("", 60); what(s, p, run); Input::Simulate(""); Input::SimulateMouse(0, 0); };
        const std::string n = type; Map wheel = Defaults(); wheel.Set(kMoveW, { "E", "-Q" }, false); wheel.Set(kMoveW, { "Wheel" }, true);
        play(wheel, [&](Scene& s, GameObject* p, auto run) { run("E", 60); Near(p->World().t.w, 0, 0.01, n + ": the wheel replaces the keys"); run("[Wheel=1]", 1); run("", 90); Near(p->World().t.w, 0.5, 0.02, n + ": a notch is one step"); run("[Wheel=-1]", 4); run("", 120); Near(p->World().t.w, -1.5, 0.03, n + ": notches add up"); Check(!s.hud.empty() && s.hud.back().find("Mouse wheel kata/ana") != std::string::npos, "the help names the wheel"); });
        Map steps = Defaults(); steps.w.mode = WStyle::Steps; steps.w.step = 1;
        play(steps, [&](Scene&, GameObject* p, auto run) { run("E", 90); Near(p->World().t.w, 1, 0.03, n + ": holding a key is one step"); run("", 5); run("Q", 5); run("", 5); run("Q", 90); Near(p->World().t.w, -1, 0.03, n + ": every press is one more"); });
        Map off = Defaults(); off.w.mode = WStyle::Off; off.w.drift = false; play(off, [&](Scene&, GameObject* p, auto run) { run("EW", 90); Near(p->World().t.w, 0, 0.01, n + ": W can stay as it is"); Check(p->World().t.z > 4, "while walking"); });
        Map slow = Defaults(); slow.w.speed = 0.5f; play(slow, [&](Scene&, GameObject* p, auto run) { run("E", 90); Near(p->World().t.w, 4.3, 0.4, n + ": half the speed along W"); });
        Map drag = Defaults(); drag.Set(kMoveW, { "-MouseRight+MouseY" }, true); play(drag, [&](Scene&, GameObject* p, auto run) { run("[MouseRight]", 10, -20); run("", 90); Near(p->World().t.w, 1, 0.05, n + ": the mouse moves along W while its button is held"); });
        play(Defaults(), [&](Scene&, GameObject* p, auto run) { p->Get<PlayerController>()->alongW = false; p->Get<PlayerController>()->wPerMove = {}; run("E", 60); Near(p->World().t.w, 0, 0.01, n + ": one player can be kept from W"); });
        play(wheel, [&](Scene& s, GameObject* p, auto run) { auto* w = s.Create("wall"); w->transform.position = { 0, 1, 0, 2 }; w->transform.scale = { 20, 4, 20, 1 }; w->Add<Collider>(); run("[Wheel=1]", 20); run("", 120); Check(p->World().t.w < 1.1f && p->World().t.w > 0.7f, (n + ": steps stop at walls").c_str(), p->World().t.w, 1); });
    }
    SetProject(Defaults());
    // --- the way to the source code
    { std::string home = std::filesystem::current_path().generic_u8string(); if (Code::HasSource(home)) { auto a = Code::Find(home, "FirstPersonController", false), b = Code::Find(home, "FirstPersonController", true), c = Code::Find(home, "BallLauncher", false); std::string t; ReadTextFile(a.file, t); size_t p = 0; for (int i = 1; i < a.line; i++) p = t.find('\n', p) + 1; Check(a.line > 0 && t.compare(p, 29, "void PlayerController::Update") == 0 && b.file.find("Behaviours.h") != std::string::npos && c.line > a.line, "finds the code of a behaviour", a.line, c.line); Check(!Code::Find(home, "Nothing", false).line, "or says that there is none");
        auto errors = Code::Errors("  Behaviours.cpp\r\n" + home + "/src/game/Behaviours.cpp(12,3): error C2065: 'x': undeclared [" + home + "/4DSpace.vcxproj]\r\n" + home + "/src/game/Behaviours.cpp(12,3): error C2065: 'x': undeclared [y]\r\nLINK : fatal error LNK1104: no\r\n", home); Check(errors.size() == 2 && errors[0] == "src/game/Behaviours.cpp(12,3): error C2065: 'x': undeclared", "reads the compiler's errors", (double)errors.size(), 2); auto at = Code::FromMessage(home, errors.empty() ? "" : errors[0]); Check(at.line == 12 && at.file == home + "/src/game/Behaviours.cpp" && !Code::FromMessage(home, "src/../x(3)").line, "and finds their place"); } }
}

static void TestReference() {
    for (auto& m : Reference::Missing()) Check(false, ("docs/Reference.md explains " + m).c_str());
    const std::string now = Reference::Text(); Check(now.size() > 20000, "the reference has content", (double)now.size(), 20000); Check(Scripts::Names().size() > 100, "the script functions are found", (double)Scripts::Names().size(), 100);
    std::string file; if (!ReadTextFile("docs/Reference.md", file)) return;          // only where the source is
    file.erase(std::remove(file.begin(), file.end(), '\r'), file.end()); Check(file == now, "docs/Reference.md is up to date; if not: 4DSpace.exe --write-reference docs/Reference.md");
}
static void TestInputEvents() {
    using namespace Actions; const float dt = 1 / 60.0f; SetProject(Defaults()); namespace fs = std::filesystem;
    InputTracker t; std::vector<InputEvent> all; auto go = [&](const char* keys, int n = 1, bool input = true, float dx = 0) { all.clear(); Input::Simulate(keys); Input::SimulateMouse(dx, 0); for (int i = 0; i < n; i++) { Input::NewFrame(nullptr); for (auto& e : t.Step(dt, input)) all.push_back(e); } };
    auto phases = [&](const char* action) { std::string r; for (auto& e : all) if (e.action == action) { const char c = "SPCX"[e.phase]; if (r.empty() || r.back() != c) r += c; } return r; }; auto last = [&](const char* action) { InputEvent r; for (auto& e : all) if (e.action == action) r = e; return r; };
    auto is = [&](const char* action, const char* want, const char* what) { const std::string p = phases(action); Check(p == want, (std::string(what) + ": " + p + " instead of " + want).c_str()); };
    // --- S start, P progress, C complete, X cancel
    go("", 2); is("Jump", "", "nothing happens"); go("_"); is("Jump", "S", "a press starts"); Check(last("Jump").device == "keyboard" && last("Jump").controller.empty() && last("Jump").value == 1, "it names the keyboard"); go("_", 30); is("Jump", "P", "holding goes on"); Near(last("Jump").time, 0.5, 0.01, "for half a second"); Check(all.size() == 30, "in every frame"); go(""); is("Jump", "X", "letting go cancels"); Near(last("Jump").value, 0, 0, "the value is gone"); go("", 5); is("Jump", "", "once");
    go("_[PadA]"); is("Jump", "S", "two bindings start once"); go("[PadA]", 3); is("Jump", "P", "and go on with one of them"); go(""); is("Jump", "X", "until both are released");
    go("[PadKind=1][PadRT][PadRightTrigger=0.7]"); { auto e = last("Throw"); Check(phases("Throw") == "S" && e.device == "gamepad" && e.controller == "PlayStation", "it names the gamepad"); } go("[PadKind=2][VRRightTrigger]"); Check(last("Throw").device == "vr" && last("Throw").controller.empty(), "and VR controllers"); go("[MouseLeft]"); Check(last("Throw").device == "mouse", "and the mouse"); go("[PadKind=0]");
    go("[PadLeftX=0.05]"); is("Move Right", "", "a stick at rest"); go("[PadLeftX=0.5]"); is("Move Right", "S", "a stick starts"); go("[PadLeftX=-0.25]", 2); is("Move Right", "P", "goes on"); Near(last("Move Right").value, -0.25, 1e-5, "with its value"); go("[PadLeftX=0.05]"); is("Move Right", "P", "also when it is nearly back"); go(""); is("Move Right", "X", "and ends in the middle");
    go("DA"); is("Move Right", "", "opposite keys do nothing"); go("D"); is("Move Right", "S", "one of them does"); go("");
    go("", 1, true, 50); is("Look Right", "S", "the mouse starts"); go("", 5); is("Look Right", "", "waits a little"); go("", 2, true, 20); is("Look Right", "P", "moves on"); go("", 20); is("Look Right", "X", "and ends");
    // --- losing the controls
    go("_", 3); go("_", 1, false); is("Jump", "X", "losing the controls cancels"); go("_", 3, false); is("Jump", "", "once"); go("_", 5); is("Jump", "", "what is still held does not start again"); go(""); go("_"); is("Jump", "S", "the next press does"); go("_"); { InputTracker other; t = other; go("_", 5); is("Jump", "", "a new scene waits for a new press"); go("", 2); }
    // --- hold
    Map m = Defaults(); m.Find("Jump")->hold = 0.5f; std::string text = m.Save().Dump(), e; Json j; Map back = Defaults(); Json::Parse(text, j, e); back.Load(j); Near(back.Find("Jump")->hold, 0.5, 0, "the hold time is kept in the file"); SetProject(m);
    go("_"); is("Jump", "S", "a hold starts"); go("_", 15); is("Jump", "P", "goes on"); Near(last("Jump").progress, 0.5, 0.02, "to the half"); go(""); is("Jump", "X", "and is cancelled when it is too short"); go("_", 40); is("Jump", "SPC", "a long one is complete"); Near(last("Jump").progress, 1, 0, "to the end"); go("_", 20); is("Jump", "", "nothing follows"); go(""); is("Jump", "", "not even a cancel"); go("_"); is("Jump", "S", "and it can start again"); go("");
    // --- scripts, components and C++
    const std::string before = Assets::Root(), root = (fs::temp_directory_path() / "4dspace_inputevents").generic_u8string(); std::error_code ec; fs::remove_all(fs::u8path(root), ec); fs::create_directories(fs::u8path(root + "/scripts"), ec); Assets::SetRoot(root);
    WriteTextFile(root + "/scripts/a.lua", R"(
function start()
    input.on("Jump", { start = function(e) game.s = (game.s or 0) + 1 end, progress = function(e) game.p = e.progress end, complete = function(e) game.c = e.time end, cancel = function(e) game.x = (game.x or 0) + 1 end })
    one = input.on("Throw", "start", function(e) game.t = (game.t or 0) + 1; assert(e.device == "gamepad" and e.controller == "Xbox" and e.phase == "start" and e.action == "Throw"); one:disconnect() end)
    event("jumped"):connect(function(e) game.everyone = e.value end)
    self:event("mine"):connect(function(e) game.mine = e.value end)
    assert(not pcall(input.on, "Nope", "start", function() end)); assert(not pcall(input.on, "Jump", "begin", function() end)); assert(not pcall(input.on, "Jump", { begin = function() end })); assert(not pcall(input.on, "Jump", { start = 3 }))
end
function on_input(e) if e.action == "Jump" and e.phase == "start" then game.all = (game.all or 0) + 1 end end
function charge(e) game.charge = e.progress end
)");
    struct Native : Component { std::string got; const char* TypeName() const override { return "Native"; } void OnInput(Scene&, const InputEvent& e) override { if (e.action == "Jump" && e.phase != InputEvent::Progress) got += InputEvent::Name(e.phase)[0]; } };
    { Scene s; auto* o = s.Create("o"); auto* l = o->Add<LuaScript>(); l->script = "a.lua"; auto* n = o->Add<Native>(); auto add = [&](int call, const char* start, const char* progress) { auto* c = o->Add<InputEvents>(); c->call = call; c->start = start; c->progress = progress; }; add(0, "jumped", ""); add(1, "mine", ""); add(2, "", "charge"); s.gameInput = true;
      auto run = [&](const char* keys, int n) { Input::Simulate(keys); for (int i = 0; i < n; i++) { Input::NewFrame(nullptr); s.Update(dt); } }; auto& g = s.globals; run("", 2); run("_", 15); Check(!l->failed && g["s"] == 1 && g["all"] == 1 && g["everyone"] == 1 && g["mine"] == 1, "scripts hear the start in every way", g["s"], 1); Near(g["p"], 14 / 30.0, 0.01, "and the progress"); Near(g["charge"], 14 / 30.0, 0.01, "also as a function by its name");
      run("", 1); Check(g["x"] == 1, "and the cancel"); run("_", 40); Near(g["c"], 0.5, 0.02, "and the completion"); Check(g["x"] == 1 && n->got == "scsc", "components in C++ too"); run("[PadRT]", 2); run("", 2); run("[PadRT]", 2); Check(!l->failed && g["t"] == 1, "a connection can end", g["t"], 1); s.gameInput = false; run("_", 5); Check(g["s"] == 2, "a game without the controls hears nothing", g["s"], 2);
      Scene copy; copy.Load(s.Save()); auto* c = copy.Find("o")->Get<InputEvents>(); Check(c && c->start == "jumped" && c->action == "Jump", "the component is saved"); }
    Assets::SetRoot(before); fs::remove_all(fs::u8path(root), ec); SetProject(Defaults());
    // --- controllers of every kind
    auto pad = [](PadKind k, std::vector<int> buttons, std::vector<float> axes, int hat = -1) { Pad p; p.kind = k; p.id = "test"; p.buttons.resize(16); for (int b : buttons) p.buttons[b] = true; p.axes = axes; p.axes.resize(8); p.hat = hat; return p; }; auto on = [](const Pad& p, Key k) { return Pads::Read(p, Pads::Standard(p.kind)).keys[(int)k - (int)Key::PadA]; };
    { Pad p = pad(PadKind::PlayStation, { 1, 9 }, { 1, -1, 0.5f, 1, -1, 0.5f }, 45); auto r = Pads::Read(p, Pads::Standard(p.kind)); Check(on(p, Key::PadA) && on(p, Key::PadStart) && !on(p, Key::PadB) && on(p, Key::PadUp) && on(p, Key::PadRight) && !on(p, Key::PadDown) && on(p, Key::PadLT) && !on(p, Key::PadRT), "PlayStation buttons"); Check(r.axes[0] == 1 && r.axes[1] == 1 && r.axes[2] > 0.3f && r.axes[3] < -0.3f && r.axes[4] == 1 && r.axes[5] == 0, "PlayStation sticks and triggers"); Pad fresh = pad(PadKind::PlayStation, {}, {}); Check(!on(fresh, Key::PadLT), "a trigger is not pressed before it reports"); }
    { Pad p = pad(PadKind::Switch, { 0, 7 }, { 0, 0, 0, 1, -1 }); auto r = Pads::Read(p, Pads::Standard(p.kind)); Check(on(p, Key::PadA) && on(p, Key::PadRT) && r.axes[2] == 1 && r.axes[3] == 1, "Switch controllers"); } { Pad p = pad(PadKind::Other, { 2, 6 }, {}, 270); Check(on(p, Key::PadB) && on(p, Key::PadLT) && on(p, Key::PadLeft) && !on(p, Key::PadUp), "other controllers"); }
    Check(Pads::KindOf(0x054C) == PadKind::PlayStation && Pads::KindOf(0x057E) == PadKind::Switch && Pads::KindOf(0x1234) == PadKind::Other && Pads::IdOf(0x54C, 0xCE6) == "054c:0ce6", "makers are recognized"); for (const char* s : { "", "b0", "h270", "a3:-1:1" }) Check(Pads::GoodSource(s), s); for (const char* s : { "x", "b", "b-1", "a1", "a1:0:0", "a99:0:1", "b1x", "h400" }) Check(!Pads::GoodSource(s), s);
    Input::UsePad(PadKind::PlayStation); Check(Hint(kJump, Device::Pad) == "Cross" && Hint(kMoveW, Device::Pad) == "L1/R1", Hint(kMoveW, Device::Pad).c_str()); Input::UsePad(PadKind::Switch); Check(Hint(kJump, Device::Pad) == "Pad B", "names fit the controller"); Input::UsePad(PadKind::Xbox);
    { Pad rest = pad(PadKind::Other, {}, { 0, 0, 0, -1 }), a = rest; Check(Pads::Moved(rest, a, true).empty(), "nothing moved"); a.buttons[5] = true; Check(Pads::Moved(rest, a, false) == "b5", "setup hears buttons"); a.axes[3] = 1; Check(Pads::Moved(rest, a, true) == "a3:-1:1" && Pads::Moved(rest, a, false) == "b5", "and triggers"); a = rest; a.axes[1] = -1; Check(Pads::Moved(rest, a, true) == "a1:0:-1", "and sticks"); a = rest; a.hat = 90; Check(Pads::Moved(rest, a, false) == "h90", "and the cross"); }
    { static std::string kept; kept.clear(); Pads::SetStore([](const std::string& t) { kept = t; }, ""); Pad p = pad(PadKind::Other, { 9 }, {}); PadLayout l = Pads::Standard(PadKind::Other); l[0] = "b9"; Pads::SetLayout("test", &l); Check(Pads::Read(p, Pads::LayoutOf(p)).keys[0] && kept.find("b9") != std::string::npos, "an own layout counts and is kept"); Pads::SetLayout("test", nullptr); Check(!Pads::HasOwnLayout("test") && !Pads::Read(p, Pads::LayoutOf(p)).keys[0], "until it is reset"); Pads::SetStore([](const std::string&) {}, "{\"test\":[1,2],\"x\":3}"); Check(!Pads::HasOwnLayout("test"), "damaged layouts are left out"); }
    { Pad p = pad(PadKind::PlayStation, { 1 }, { 1 }); Pads::Report({ p }, false); Check(Pads::Connected().size() == 1 && !Pads::Connected()[0].state.keys[0], "a window in the background hears nothing"); Pads::Report({ p }, true); Check(Pads::Connected()[0].state.keys[0] && Input::PadInUse() == PadKind::PlayStation, "the pad in use gives the names"); Pads::Report({}, true); Input::UsePad(PadKind::Xbox); }
    Input::Simulate(""); Input::SimulateMouse(0, 0); Input::NewFrame(nullptr);
}

static void TestPlayers() {
    auto world = [](Scene& s, const char* type) { auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 200,1,200,200 }; f->Add<Collider>(); auto* p = s.Create("Player"); p->transform.position = { 0,0.5f,0,0 }; p->Add(type); s.gameInput = true; return p; };
    auto run = [](Scene& s, Physics4D& p, const char* keys, float dx, float seconds, float dy = 0) { Input::Simulate(keys); Input::SimulateMouse(dx, dy); for (int i = 0; i < seconds * 60; i++) { Input::NewFrame(nullptr); s.Update(1 / 60.0f); p.Update(s, 1 / 60.0f); } Input::Simulate(""); Input::SimulateMouse(0, 0); };
    auto camera = [](GameObject* p) { for (auto& c : p->children) if (c->Get<Camera>()) return c.get(); return (GameObject*)nullptr; };
    for (const char* type : { "FirstPersonController", "ThirdPersonController" }) {
        std::string n = type; bool third = n[0] == 'T'; Scene s; Physics4D ph; auto* p = world(s, type); run(s, ph, "", 0, 1); auto* c = camera(p);
        Check(p->Get<Rigidbody>() && p->Get<Collider>() && c, (n + " completes its object").c_str()); bool body = false; s.ForEach([&](GameObject& o) { body |= o.name == "Character"; }); Check(body == third, (n + ": visible character only in third person").c_str());
        run(s, ph, "W", 0, 1); Vec4 a = p->World().t; Check(a.z > 4 && std::fabs(a.x) < 0.01f, (n + ": walks forward").c_str(), a.z, 5.6);
        auto owed = [&] { Vec4 q = p->World().t; return q.w - 0.1f * (q.x + q.y - 0.5f + q.z); }; Near(owed(), 0, 0.06, n + ": forward also moves along W");
        Vec4 before = camera(p)->WorldRotation().Col(2); run(s, ph, "D", 0, 1); Vec4 b = p->World().t; Check(b.x > 4, (n + ": walks right").c_str(), b.x, 5.6); Near(owed(), 0, 0.06, n + ": and so does right");
        run(s, ph, "_", 0, 0.3f); { Vec4 q = p->World().t; Check(q.y > 1.5f, "jumps", q.y); Near(owed(), 0, 0.06, n + ": and up"); } run(s, ph, "", 0, 2); Near(owed(), 0, 0.01, n + ": down brings it back"); run(s, ph, "A", 0, 1); run(s, ph, "S", 0, 1); run(s, ph, "", 0, 1); Near(owed(), 0, 0.01, n + ": the way back leads back in W"); run(s, ph, "W", 0, 1); run(s, ph, "D", 0, 1);
        Near(Length(c->WorldRotation().Col(2) - before), 0, 1e-3, n + ": walking does not turn the view"); Near(p->WorldRotation().Col(2).x, third ? 1 : 0, 1e-3, n + (third ? ": the character faces where it walks" : ": the body keeps facing forward"));
        { float w0 = p->World().t.w; run(s, ph, "E", 0, 1); b = p->World().t; Check(b.w - w0 > 4, (n + ": walks along W").c_str(), b.w, 5.6); Near(std::fabs((c->World().t - b).w), 0, 0.01, n + ": stays in the visible slice"); }
        run(s, ph, "", 10, 1); Vec4 f = c->WorldRotation().Col(2); Near(std::atan2(f.x, f.z) / kDeg, 72, 1, n + ": the mouse turns the view right"); run(s, ph, "", 0, 0.5f);
        if (third) Near(p->WorldRotation().Col(2).x, 1, 0.02, "the character keeps facing the same way while the camera orbits");
        run(s, ph, "_", 0, 0.15f); Check(p->World().t.y > 0.9f, (n + ": jumps").c_str(), p->World().t.y); run(s, ph, "", 0, 2); Near(p->World().t.y, 0.5, 0.02, n + ": lands again");
        p->SetWorldPosition({ 0, -30, 0, 0 }); run(s, ph, "", 0, 0.5f); Near(Length(p->World().t - Vec4(0, 0.5f, 0, 0)), 0, 0.05, n + ": returns after falling"); }
    { Scene s; Physics4D ph; auto* p = world(s, "ThirdPersonController"); run(s, ph, "", 0, 2); auto* c = camera(p); auto away = [&] { return Length(c->World().t - (p->World().t + Vec4(0, 1, 0, 0))); }; Near(away(), 5, 0.02, "camera distance");
      auto* wall = s.Create("wall"); wall->transform.position = { 0,2,-3,0 }; wall->transform.scale = { 20,10,1,20 }; wall->Add<Collider>(); run(s, ph, "", 0, 0.1f); float z = c->World().t.z; Check(z > -2.4f && z < -2.2f, "a wall pushes the camera in", z, -2.3);
      wall->Get<Collider>()->isTrigger = true; run(s, ph, "", 0, 2); Near(away(), 5, 0.02, "and it moves back when the way is clear"); run(s, ph, "", 0, 2, -20); Check(c->World().t.y > 0.15f, "looking up keeps the camera above the floor", c->World().t.y);
      p->Get<ThirdPersonController>()->faceCamera = true; run(s, ph, "D", 0, 1); Near(p->WorldRotation().Col(2).z, 1, 1e-3, "face camera makes it strafe"); }
    { Scene s; std::string err; Json j; Json::Parse("{\"name\":\"old\",\"objects\":[{\"id\":1,\"name\":\"p\",\"components\":[{\"type\":\"PlayerController4D\",\"enabled\":true,\"Speed\":3}]}]}", j, err); s.Load(j); auto* c = s.Find("p")->Get<FirstPersonController>(); Check(c && c->speed == 3, "scenes with the old controller name still load"); }
}

// Bumping into things moves them along W, never the player, who would see another slice of the world all of a sudden.
static void TestBumps() {
    auto run = [](Scene& s, Physics4D& p, const char* keys, float seconds) { Input::Simulate(keys); for (int i = 0; i < seconds * 60; i++) { Input::NewFrame(nullptr); s.Update(1 / 60.0f); p.Update(s, 1 / 60.0f); } Input::Simulate(""); };
    auto world = [](Scene& s, const char* type, bool drift) { auto* f = s.Create("floor"); f->transform.position = { 0, -0.5f, 0, 0 }; f->transform.scale = { 200, 1, 200, 200 }; f->Add<Collider>(); auto* p = s.Create("Player"); p->transform.position = { 0, 0.5f, 0, 0 }; auto* c = dynamic_cast<PlayerController*>(p->Add(type)); if (!drift) c->wPerMove = {}; s.gameInput = true; return p; };
    auto thing = [](Scene& s, const char* mesh, Vec4 at, float size, bool body) { auto* o = s.Create(mesh); o->transform.position = at; o->transform.scale = Vec4(1, 1, 1, 1) * size; o->Add<MeshRenderer>()->mesh = mesh; o->Add<Collider>()->shape = Collider::For(mesh); if (body) o->Add<Rigidbody>(); return o; };
    for (const char* type : { "FirstPersonController", "ThirdPersonController" }) for (const char* mesh : { "Hypersphere", "24-Cell", "Tesseract" }) for (bool drift : { false, true }) {
        const std::string n = std::string(type).substr(0, 5) + (drift ? " with drift, " : ", ") + mesh;
        { Scene s; Physics4D ph; auto* p = world(s, type, drift); auto* o = thing(s, mesh, { 0.1f, 0.5f, 2, 0.35f }, 1, false); run(s, ph, "W", 1.5f); const Vec4 q = p->World().t; Near(q.w, drift ? 0.1f * (q.x + q.z) : 0, 0.05, n + ": walking into a fixed one keeps the W"); Check(Length(q - o->World().t) > 0.9f || std::string(mesh) != "Hypersphere", "and does not enter it", Length(q - o->World().t), 1); }
        { Scene s; Physics4D ph; auto* p = world(s, type, drift); auto* o = thing(s, mesh, { 0, 0.5f, 2, 0.35f }, 1, true); run(s, ph, "W", 1.5f); const Vec4 q = p->World().t; Near(q.w, drift ? 0.1f * (q.x + q.z) : 0, 0.05, n + ": pushing a loose one keeps the W"); if (*mesh != 'T') Check(o->World().t.w > 0.5f, "but moves that along W", o->World().t.w, 0.35); }
        { Scene s; Physics4D ph; auto* p = world(s, type, drift); run(s, ph, "", 0.5f); auto* o = thing(s, mesh, { 0, 0.6f, 4, 0.35f }, 1, true); auto* b = o->Get<Rigidbody>(); b->mass = 20; b->startVelocity = { 0, 0, -12, 0 }; run(s, ph, "", 1); const Vec4 q = p->World().t; Check(q.z < -0.3f, (n + ": a heavy one knocks the player back").c_str(), q.z); Near(q.w, 0, 0.05, "at the same W"); }
        { Scene s; Physics4D ph; auto* p = world(s, type, drift); auto* o = thing(s, mesh, { 0, 0.5f, 0, 0.3f }, 1, true); p->transform.position.y = 2.5f; run(s, ph, "", 1.5f); const Vec4 q = p->World().t; Near(q.w, drift ? 0.1f * (q.y - 2.5f) : 0, 0.06, n + ": falling on one keeps the W"); (void)o; }
    }
    { Scene s; Physics4D ph; auto* p = world(s, "FirstPersonController", false); auto* w = thing(s, "Tesseract", { 0, 1, 0, 3 }, 1, false); w->transform.scale = { 20, 6, 20, 1 }; run(s, ph, "E", 2); Near(p->World().t.w, 2, 0.05, "a wall along W still stops the player"); }
    { Scene s; Physics4D ph; auto* p = world(s, "FirstPersonController", false); auto* o = thing(s, "Tesseract", { 0, 0.5f, 0, 2 }, 1, true); run(s, ph, "E", 1.5f); Check(p->World().t.w > 1.5f && o->World().t.w > p->World().t.w + 0.9f, "moving along W pushes things that way", o->World().t.w, p->World().t.w + 1); }
    { Scene s; Physics4D ph; auto* p = world(s, "FirstPersonController", false); auto* o = thing(s, "Tesseract", { 0, 1, 0, -2 }, 1, true); o->transform.scale = { 6, 2, 6, 1 }; o->Get<Rigidbody>()->kinematic = true; auto* m = dynamic_cast<Oscillator4D*>(o->Add("Oscillator4D")); m->offset = { 0, 0, 0, 3 }; m->period = 4; run(s, ph, "", 2); Check(p->World().t.w - o->World().t.w > 0.9f, "a moving wall that nothing stops still takes the player along", p->World().t.w - o->World().t.w, 1); }
}
// Every shape thrown at every other from random sides, at normal and high speed, and through W: nothing may pass or stay inside.
static void TestCollisions(int part) {
    struct Kind { const char* mesh; int shape; }; const Kind kinds[] = { { "Tesseract", Collider::Hyperbox }, { "Hypersphere", Collider::Hypersphere }, { "Tesseract", Collider::Convex }, { "Spherinder", Collider::Convex }, { "Cubinder", Collider::Convex }, { "Duocylinder", Collider::Convex }, { "Duoprism 3x6", Collider::Convex }, { "Hypercone", Collider::Convex }, { "5-Cell", Collider::Convex }, { "16-Cell", Collider::Convex }, { "24-Cell", Collider::Convex }, { "120-Cell", Collider::Convex }, { "600-Cell", Collider::Convex } };
    const int n = (int)std::size(kinds); std::mt19937 rng(77 + part); std::uniform_real_distribution<float> u(-1, 1); auto unit = [&] { Vec4 v; do v = { u(rng), u(rng), u(rng), u(rng) }; while (Dot(v, v) > 1 || Dot(v, v) < 0.01f); return Normalize(v); };
    auto turn = [&] { Mat4 m; for (int p = 0; p < 6; p++) m = m * RotatePlane((Plane)p, u(rng) * 3.14f); return m; };
    auto make = [&](Scene& s, const Kind& k, Vec4 pos, Vec4 scale, bool body) { auto* o = s.Create(k.mesh); o->transform.position = pos; o->transform.scale = scale; o->Add<MeshRenderer>()->mesh = k.mesh; auto* c = o->Add<Collider>(); c->shape = k.shape; c->bounciness = 0; if (body) { auto* r = o->Add<Rigidbody>(); r->gravityScale = 0; r->linearDamping = 0; } return o; };
    if (part < 3) {                            // a: fixed, b: flies at its centre
        int missed = 0, stuck = 0, count = 0; std::string which;
        for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) { if ((i * n + j) % 3 != part) continue; for (float speed : { 3.0f, 20.0f, 120.0f }) {
            Scene s; Physics4D p; auto* a = make(s, kinds[i], {}, { 1, 1, 1, 1 }, false); a->transform.rotation = turn(); Vec4 d = unit(); auto* b = make(s, kinds[j], d * 3, Vec4(1, 1, 1, 1) * 0.6f, true); b->transform.rotation = turn(); b->Get<Rigidbody>()->velocity = d * -speed;
            for (int k = 0; k < (int)(6 / speed * 120) + 4; k++) p.Step(s, 1 / 120.0f); const float through = -Dot(b->World().t, d); count++; bool bad = false;
            if (through > 0.3f && Length(b->World().t + d * Dot(b->World().t, d) * -1.0f) < 0.45f) { missed++; bad = true; } for (int k = 0; k < 60; k++) p.Step(s, 1 / 120.0f);
            std::vector<ConvexContact> c; Vec4 nn; float depth = 0; auto inst = [&](GameObject* o, const Kind& k) { ConvexInstance x; x.origin = o->World().t; x.rot = o->WorldRotation(); if (k.shape == Collider::Hypersphere) { x.shape = PointShape(); x.radius = 0.5f * o->transform.scale.x; } else { x.shape = GetConvexShape(k.mesh); x.scale = o->transform.scale; } return x; };
            if (CollideConvex(inst(a, kinds[i]), inst(b, kinds[j]), nn, depth, c) && depth > 0.03f) { stuck++; bad = true; } if (bad && which.size() < 300) which += std::string(" ") + kinds[j].mesh + ">" + kinds[i].mesh + "@" + std::to_string((int)speed);
        } }
        Check(missed == 0, ("nothing flies through anything" + which).c_str(), missed, 0); Check(stuck == 0, "nothing stays inside anything", stuck, 0); printf("      %d throws\n", count); return;
    }
    int through = 0, count = 0; std::string which;
    for (int j = 0; j < n; j++) for (float speed : { 5.0f, 30.0f, 100.0f, 300.0f }) for (float thick : { 0.02f, 0.3f }) for (int axis = 0; axis < 4; axis++) for (int moving = 0; moving < 2; moving++) {   // small things against thin walls, also walls that are thin in W
        Scene s; Physics4D p; Vec4 size(8, 8, 8, 8); size[axis] = thick; make(s, kinds[0], {}, size, false); auto* b = make(s, kinds[j], Axis(axis) * -2, Vec4(1, 1, 1, 1) * 0.1f, true); b->transform.rotation = turn(); auto* r = b->Get<Rigidbody>(); r->velocity = Axis(axis) * speed; if (moving) r->angular = Wedge(unit(), unit()) * 5.0f;
        for (int k = 0; k < (int)(4 / speed * 120) + 6; k++) p.Step(s, 1 / 120.0f); count++; if (b->World().t[axis] > thick / 2) { through++; if (which.size() < 300) which += std::string(" ") + kinds[j].mesh + "@" + std::to_string((int)speed) + "/" + std::to_string(thick).substr(0, 4); }
    }
    Check(through == 0, ("thin walls hold" + which).c_str(), through, 0); printf("      %d shots\n", count);
    { int sunk = 0; for (int j = 0; j < n; j++) { Scene s; Physics4D p; auto* g = s.Create("ground"); g->transform.scale = { 120, 7, 120, 120 }; g->Add<MeshRenderer>()->mesh = "Terrain"; g->Add<Collider>()->shape = Collider::Terrain; auto* b = make(s, kinds[j], { 30, 40, 20, 10 }, { 1, 1, 1, 1 }, true); b->Get<Rigidbody>()->gravityScale = 1; b->Get<Rigidbody>()->velocity = { 0, -60, 0, 0 }; float low = 0;
        for (int k = 0; k < 360; k++) { p.Step(s, 1 / 120.0f); Vec4 q = b->World().t; low = std::min(low, q.y - TerrainHeight(q.x / 120, q.z / 120, q.w / 120) * 7); } if (low < -0.3f) { sunk++; printf("      %s sinks %.2f into the terrain\n", kinds[j].mesh, low); } } Check(sunk == 0, "the terrain carries every shape", sunk, 0); }
    { int crushed = 0; for (int j = 0; j < n; j++) for (float speed : { 2.0f, 10.0f }) { Scene s; Physics4D p; auto* w = make(s, kinds[0], { -3, 0, 0, 0 }, { 0.5f, 4, 4, 4 }, true); w->Get<Rigidbody>()->kinematic = true; auto* b = make(s, kinds[j], {}, Vec4(1, 1, 1, 1) * 0.6f, true); for (int k = 0; k < 120; k++) { if (k % 2) w->transform.position.x += speed / 60; if (k % 2) p.Update(s, 1 / 60.0f); } if (b->World().t.x < w->World().t.x + 0.3f) { crushed++; printf("      a wall moves through %s at %.0f\n", kinds[j].mesh, speed); } } Check(crushed == 0, "a wall moved by a script pushes everything", crushed, 0); }
    for (const char* ring : { "Spheritorus", "Tiger" }) {     // shapes with holes: solid where they look solid, open where they look open
        const bool tiger = ring[0] == 'T'; const Kind k{ ring, Collider::Convex }; const float r = tiger ? 0.12f : 0.17f;
        { Scene s; auto* a = make(s, k, {}, { 2, 2, 2, 2 }, false); a->transform.rotation = turn(); Mat4 inv = Transpose(a->WorldRotation()); int wrong = 0, inside = 0;
          for (int i = 0; i < 20000; i++) { Vec4 q(u(rng), u(rng), u(rng), u(rng)), l = inv * q * 0.5f; float xz = std::sqrt(l.x * l.x + l.z * l.z), yw = std::sqrt(l.y * l.y + l.w * l.w); float d = tiger ? std::sqrt((xz - 0.36f) * (xz - 0.36f) + (yw - 0.36f) * (yw - 0.36f)) - r : std::sqrt((xz - 0.38f) * (xz - 0.38f) + yw * yw) - r;
              bool hit = !OverlapSphere(s, q, 0.02f).empty(); inside += d < 0; if (hit != (d * 2 < 0.02f) && std::fabs(d * 2 - 0.02f) > 0.03f) wrong++; }
          Check(wrong == 0 && inside > 200, (std::string(ring) + ": solid exactly where it is drawn").c_str(), wrong, 0);
          wrong = 0; int hits = 0; for (int i = 0; i < 3000; i++) { Vec4 from = unit() * 3, d = Normalize(Vec4(u(rng), u(rng), u(rng), u(rng)) * 0.8f - from); RayHit h; bool hit = Raycast(s, from, d, 10, h); float nearest = 1; for (int j = 0; j < 600; j++) { Vec4 l = inv * (from + d * (j * 0.01f)) * 0.5f; float xz = std::sqrt(l.x * l.x + l.z * l.z), yw = std::sqrt(l.y * l.y + l.w * l.w); nearest = std::min(nearest, tiger ? std::sqrt((xz - 0.36f) * (xz - 0.36f) + (yw - 0.36f) * (yw - 0.36f)) - r : std::sqrt((xz - 0.38f) * (xz - 0.38f) + yw * yw) - r); }
              hits += hit; if (hit != (nearest < 0) && std::fabs(nearest) > 0.012f) wrong++; } Check(wrong == 0 && hits > 100, (std::string(ring) + ": rays hit it and pass its hole").c_str(), wrong, 0); }
        { Scene s; Physics4D p; make(s, kinds[0], { 0, -0.5f, 0, 0 }, { 20, 1, 20, 20 }, false); auto* a = make(s, k, { 0, 1.5f, 0, 0 }, { 1, 1, 1, 1 }, true); a->transform.rotation = turn(); a->Get<Rigidbody>()->gravityScale = 1; auto* b = make(s, k, { 0.1f, 3, 0, 0 }, { 1, 1, 1, 1 }, true); b->transform.rotation = turn(); b->Get<Rigidbody>()->gravityScale = 1;
          float worst = 0; for (int i = 0; i < 1200; i++) { p.Step(s, 1 / 120.0f); if (i > 200) for (auto* o : { a, b }) { float low = 1e9f; const Mat4 m = o->WorldRotation(); for (auto& v : GetMesh(ring)->verts) low = std::min(low, (m * v.p).y + o->World().t.y); worst = std::min(worst, low); } }
          Check(worst > -0.03f, (std::string(ring) + ": two of them settle on the floor").c_str(), worst, 0); Check(Length(a->Get<Rigidbody>()->velocity) + Length(b->Get<Rigidbody>()->velocity) < 0.3f, "and calm down", Length(a->Get<Rigidbody>()->velocity) + Length(b->Get<Rigidbody>()->velocity), 0); }
        { Scene s; Physics4D p; make(s, k, {}, { 3, 3, 3, 3 }, false); auto* b = make(s, kinds[1], { 0, 3, 0, 0 }, Vec4(1, 1, 1, 1) * 0.5f, true); b->Get<Rigidbody>()->gravityScale = 1; for (int i = 0; i < 240; i++) p.Step(s, 1 / 120.0f); Check(b->World().t.y < -3, "a ball falls through the middle", b->World().t.y, -10); }
    }
    { Scene s; Physics4D p; s.gameInput = true; auto* f = make(s, kinds[0], { 0, -0.5f, 0, 0 }, { 40, 1, 40, 40 }, false); (void)f; make(s, kinds[0], { 0, 2, 3, 0 }, { 8, 4, 0.1f, 8 }, false); auto* q = s.Create("Player"); q->transform.position = { 0, 0.6f, 0, 0 }; auto* c = q->Add<FirstPersonController>(); c->speed = 60; Input::Simulate("W"); for (int i = 0; i < 120; i++) { Input::NewFrame(nullptr); s.Update(1 / 60.0f); p.Update(s, 1 / 60.0f); } Check(q->World().t.z < 3, "the player does not run through a thin wall", q->World().t.z, 2.45); Input::Simulate(""); }
}

// The scene for mixed reality with a room that the headset "scanned".
static void TestRoomScan() {
    auto& v = VR::Get(); v = {}; v.active = v.focused = true; v.head.tracked = true; Input::Simulate(""); Scene s; Physics4D ph; BuildMixedRealityScene(s); s.gameInput = true;
    auto run = [&](float seconds) { for (int i = 0; i < std::lround(seconds * 60); i++) { VR::ApplyControls(); Input::NewFrame(nullptr); s.Update(1 / 60.0f); ph.Update(s, 1 / 60.0f); } };
    auto lowest = [&](const char* n) { auto* o = s.Find(n); float y = 1e9f; const Mat4 r = o->WorldRotation(); for (auto& p : GetMesh(n)->verts) y = std::min(y, (r * (p.p * o->transform.scale)).y + o->World().t.y); return y; };
    int hands = 0, parts = 0; auto count = [&] { hands = parts = 0; s.ForEach([&](GameObject& o) { hands += o.Get<VRHand>() != nullptr; parts += o.parent && o.parent->Get<VRRoom>(); }); };
    v.active = false; run(2); count(); Check(parts == 8, "without a headset there is a test room", parts, 8); Near(lowest("Tesseract"), 0.72f, 0.02, "with a table"); auto fresh = [&] { BuildMixedRealityScene(s); s.gameInput = true; ph.Reset(); s.hud.clear(); };
    v.active = true; fresh(); run(1); count(); Check(hands == 2, "a scene without a player gets hands", hands, 2); Check(v.wantRoom, "it asks for the scan"); Near(s.Find("Tesseract")->World().t.y, 1, 1e-4, "and nothing falls until it is there");
    v.room = VR::TestRoom(); v.roomVersion++; v.roomState = VR::RoomReady; run(2); count(); Check(parts == 8, "the scan is built", parts, 8); for (const char* n : { "Tesseract", "24-Cell", "Duocylinder", "Spheritorus", "5-Cell", "16-Cell", "Hypercone" }) Near(lowest(n), 0.72f, 0.02, (std::string(n) + " lies on the table").c_str());
    auto room = v.room; v.room.clear(); v.roomState = VR::RoomEmpty; fresh(); run(3); count(); Check(parts == 1, "a player who never scanned gets a floor", parts, 1); Near(lowest("Tesseract"), 0, 0.02, "at the height of the real one"); Check(!s.hud.empty() && !v.scanRoom, "is told so"); v.hands[1].secondary = true; run(0.1f); v.hands[1].secondary = false; Check(v.scanRoom, "and can scan now"); v.scanRoom = false;
    fresh(); v.room = room; for (auto& p : v.room) if (p.label == "TABLE") { p.size.z += 0.1f; p.pose.pos.y += 0.05f; } v.roomVersion++; v.roomState = VR::RoomReady; run(2); Near(lowest("Tesseract"), 0.82f, 0.02, "things rest on what is really there");
    auto* table = s.Find("Table"); Check(table && table->Get<MeshRenderer>() && table->Get<Collider>(), "furniture has its name"); v.passthrough = true; run(0.1f); table = s.Find("Table"); Check(table && table->Get<MeshRenderer>()->depth == Surface::HidesOnly, "with passthrough it is invisible but hides what is behind it");
    auto* c = s.Find("Headset"); v.hands[1].y = 1; run(0.33f); v.hands[1].y = 0; run(0.1f); Check(c->World().t.w > 0.3f && s.Find("Table")->World().t.w == c->World().t.w, "the right stick moves along W, and the room comes along", c->World().t.w, 0.5);
    auto* b = s.Create("bullet"); b->transform.position = { 0, 1.6f, 0, 0.5f }; b->transform.scale = Vec4(1, 1, 1, 1) * 0.1f; b->Add<Collider>()->shape = Collider::Hypersphere; b->Add<Rigidbody>()->startVelocity = { 30, 3, 5, 0 }; run(3); Vec4 q = b->World().t; Check(std::fabs(q.x) < 2.2f && q.y > 0 && q.z > -1.8f && q.z < 3.2f, "nothing leaves the room", q.y, 0.05);
    v = {}; Input::ClearVirtual();
}
static void TestVR() {
    TestRoomScan();
    { Scene s; auto* o = s.Create("c"); o->Add<Camera>(); o->transform.position = { 1, 2, 3, 4 }; o->transform.rotation = RotatePlane(XZ, -0.7f) * RotatePlane(ZW, 0.4f) * RotatePlane(YZ, -1.2f); auto r = VR::RigOf(s);
      Check(r.valid && Length(r.pos - Vec4(1, 2, 3, 4)) < 1e-6f, "the headset starts at the camera"); Near(r.basis.Col(1).y, 1, 1e-6, "and stands upright"); Mat4 id = Transpose(r.basis) * r.basis; float off = 0; for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) off = std::max(off, std::fabs(id[a][b] - (a == b))); Near(off, 0, 1e-5, "with axes at right angles");
      Check(Dot(r.basis.Col(0), o->WorldRotation().Col(0)) > 0.99f && Dot(r.basis.Col(3), o->WorldRotation().Col(3)) > 0.7f, "right stays right"); }
    auto& v = VR::Get(); v = {}; v.active = v.focused = true; v.head.tracked = true; for (int h = 0; h < 2; h++) { v.hands[h].grip.tracked = v.hands[h].aim.tracked = true; v.hands[h].grip.pos = v.hands[h].aim.pos = { h ? 0.3f : -0.3f, -0.3f, 0.5f, 0 }; }
    Scene s; Physics4D ph; auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 200,1,200,200 }; f->Add<Collider>(); auto* p = s.Create("Player"); p->transform.position = { 0,0.5f,0,0 }; auto* fp = p->Add<FirstPersonController>(); fp->wPerMove = {}; s.gameInput = true; Input::Simulate("");
    auto run = [&](float seconds) { for (int i = 0; i < std::lround(seconds * 60); i++) { VR::ApplyControls(); Input::NewFrame(nullptr); s.Update(1 / 60.0f); ph.Update(s, 1 / 60.0f); } };
    run(1); int hands = 0; s.ForEach([&](GameObject& o) { hands += o.Get<VRHand>() != nullptr; }); Check(hands == 2, "the player gets hands", hands, 2);
    Near(Length(VR::HeadInScene(s).pos - (p->World().t + Vec4(0, 0.9f, 0, 0))), 0, 1e-4, "the head is where the camera is");
    v.hands[0].y = 1; run(1); v.hands[0].y = 0; run(0.5f); Vec4 a = p->World().t; Check(a.z > 4 && std::fabs(a.x) < 0.01f, "the left stick walks", a.z, 5.6);
    v.head.rot = RotatePlane(XZ, -90 * kDeg); v.hands[0].y = 1; run(1); v.hands[0].y = 0; run(0.5f); Vec4 b = p->World().t; Check(b.x > 4 && std::fabs(b.z - a.z) < 0.05f, "towards where the head looks", b.x, 5.6); v.head.rot = {};
    v.hands[1].x = 1; run(0.5f); v.hands[1].x = 0; run(0.1f); Vec4 d = p->WorldRotation().Col(2); Near(std::atan2(d.x, d.z) / kDeg, 30, 0.1, "the right stick turns by one step");
    v.hands[1].y = 1; run(1); v.hands[1].y = 0; run(0.5f); Check(p->World().t.w > 4, "or moves along W", p->World().t.w, 5.6);
    auto* box = s.Create("box"); box->transform.scale = Vec4(1, 1, 1, 1) * 0.2f; box->Add<Collider>(); auto* rb = box->Add<Rigidbody>(); auto hand = [&] { return VR::HandInScene(s, 1).pos; }; box->transform.position = hand() + Vec4(0, 0.05f, 0, 0); v.hands[1].squeeze = 1; run(0.5f);
    Near(Length(box->World().t - hand()), 0.05, 0.02, "the grip button picks things up"); v.hands[1].grip.pos.y += 0.4f; run(0.3f); Near(Length(box->World().t - hand()), 0.05, 0.02, "they follow the hand"); Check(box->Get<Collider>()->isTrigger && std::fabs(p->World().t.y - 0.5f) < 0.02f, "without pushing the player");
    for (int i = 0; i < 6; i++) { v.hands[1].grip.pos.z += 0.05f; run(1 / 60.0f); } v.hands[1].squeeze = 0; run(1 / 60.0f); Check(Length(rb->velocity) > 2 && !box->Get<Collider>()->isTrigger && rb->gravityScale == 1, "letting go throws them", Length(rb->velocity), 3);
    // Bare hands: the same things with gestures.
    v.hands[1].grip.pos = { 0.3f, -0.3f, 0.5f, 0 }; s.Destroy(*box); run(0.2f); Vec4 palm[2] = { { -0.3f, -0.3f, 0.5f, 0 }, { 0.3f, -0.3f, 0.5f, 0 } }; float pinch[2] = {}, fist[2] = {}; int finger[2] = {};
    auto see = [&](float seconds) { bool menu = false; for (int i = 0; i < std::lround(seconds * 60); i++) { for (int h = 0; h < 2; h++) { float j[26][3]; SimulatedHand(h, finger[h], pinch[h], fist[h], j); auto& o = v.hands[h]; o.bare = true; for (int k = 0; k < 26; k++) { o.joints[k].tracked = true; o.joints[k].pos = palm[h] + Vec4(j[k][0], j[k][1], j[k][2], 0); o.radius[k] = 0.01f; } menu |= VR::ReadGestures(h); } run(1 / 60.0f); } return menu; };
    see(0.5f); Check(v.hands[0].finger < 0 && v.hands[1].finger < 0 && v.hands[0].squeeze < 0.1f && v.hands[1].aim.tracked, "an open hand does nothing"); Vec4 e = p->World().t, ahead = p->WorldRotation().Col(2); int shownBones = 0; s.ForEach([&](GameObject& o) { shownBones += o.name == "Bone" && o.ActiveInHierarchy(); o.name == "Palm" ? shownBones += o.ActiveInHierarchy() * 1000 : 0; }); Near(shownBones, 40, 0, "bare hands are drawn finger by finger");
    pinch[0] = 1; see(0.1f); palm[0].z += 0.1f; see(1); Check(Dot(p->World().t - e, ahead) > 4, "pinching and moving the left hand walks", Dot(p->World().t - e, ahead), 5.6); pinch[0] = 0; see(0.5f); e = p->World().t; see(0.3f); Near(Length(p->World().t - e), 0, 0.01, "letting go stops");
    finger[1] = 1; pinch[1] = 1; see(0.1f); palm[1].y += 0.1f; see(1); Check(p->World().t.w - e.w > 4, "the right middle finger moves along W", p->World().t.w - e.w, 5.6); pinch[1] = 0; see(0.5f);
    finger[1] = 2; e = p->World().t; pinch[1] = 1; see(0.2f); Check(p->World().t.y > e.y + 0.3f, "the right ring finger jumps"); pinch[1] = 0; see(1.5f); finger[0] = 2; pinch[0] = 1; Check(see(0.1f), "the left ring finger opens the menu"); pinch[0] = 0; see(0.1f);
    fist[1] = 1; see(0.1f); Check(v.hands[1].squeeze > 0.9f && v.hands[1].finger < 0, "a fist is no pinch", v.hands[1].squeeze, 1); fist[1] = 0; see(0.1f);
    finger[1] = 0; box = s.Create("box"); box->transform.scale = Vec4(1, 1, 1, 1) * 0.06f; box->Add<Collider>(); box->Add<Rigidbody>()->gravityScale = 0; auto tip = [&] { return VR::InScene(VR::RigOf(s), { true, VR::PinchPoint(v.hands[1]), {} }).pos; }; box->transform.position = tip(); see(0.05f); const bool offered = v.hands[1].inReach; pinch[1] = 1; see(0.2f);
    Vec4 was = box->World().t; palm[1].y += 0.3f; see(0.3f); Check(offered && v.hands[1].holding && !Input::Down(Key::MouseLeft), "a pinch takes what is between the fingers, and does not fire"); Near(box->World().t.y - was.y, 0.3, 0.03, "and carries it"); pinch[1] = 0; see(0.05f); box->Get<Rigidbody>()->gravityScale = 1; see(0.35f); Check(!v.hands[1].holding && box->World().t.y < was.y + 0.25f, "until it opens");
    s.Destroy(*box); see(0.2f); pinch[1] = 1; see(0.05f); Check(Input::Down(Key::MouseLeft), "with nothing there it is the trigger"); pinch[1] = 0; see(0.1f);
    for (auto& h : v.hands) { h.bare = false; h.finger = -1; h.grip.tracked = true; h.squeeze = h.trigger = 0; } run(0.1f); shownBones = 0; s.ForEach([&](GameObject& o) { shownBones += o.name == "Bone" && o.ActiveInHierarchy(); }); Near(shownBones, 0, 0, "with a controller the simple hands come back");
    v.focused = false; v.hands[0].y = 1; run(0.5f); Vec4 c = p->World().t; run(0.5f); Near(Length(p->World().t - c), 0, 0.01, "nothing moves while the headset shows its own menu"); v = {}; Input::ClearVirtual();
}

static void TestShaders() {
    ShaderInfo i = Shaders::Parse("property float a = 2.5 range(0, 10); // note\nproperty color c = (1, 0.5, 0);\n  property bool on = true;\nproperty vector v = (1,2,3,-4);\nproperty texture t;\nvoid surface(inout SurfaceInfo s) { }\n");
    Check(i.ok && !i.fullscreen && i.properties.size() == 5, "shader properties are found", (double)i.properties.size(), 5);
    if (i.properties.size() == 5) { auto& p = i.properties; Check(p[0].number == 2.5f && p[0].max == 10 && p[1].vec.y == 0.5f && p[2].flag && p[3].vec.w == -4 && p[4].type == ScriptProperty::Texture, "their types, defaults and ranges"); }
    Near((double)std::count(i.code.begin(), i.code.end(), '\n'), 6, 0, "line numbers are kept"); Check(i.code.find("property") == std::string::npos, "property lines are taken out");
    i = Shaders::Parse("float x;\nproperty flot a = 1;\nvoid surface(inout SurfaceInfo s) {}"); Check(!i.ok && i.line == 2, "a wrong property names its line", i.line, 2);
    i = Shaders::Parse("// property float gone = 1;\n/* void surface( */ float3 fullscreen(ScreenInfo s) { return s.color; }"); Check(i.ok && i.fullscreen && i.properties.empty(), "comments are ignored"); Check(!Shaders::Parse("float a;").ok, "a file without an entry function is refused");
    Check(Shaders::Parse(Shaders::kSurfaceTemplate).ok && Shaders::Parse(Shaders::kFullscreenTemplate).fullscreen, "templates are valid");
    std::string root = (std::filesystem::temp_directory_path() / ("4dspace_shader_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string(); std::filesystem::create_directories(root + "/shaders"); std::filesystem::create_directories(root + "/scripts"); std::filesystem::create_directories(root + "/materials"); Assets::SetRoot(root);
    WriteTextFile(root + "/shaders/S.hlsl", "property float a = 1 range(0, 5);\nproperty texture t;\nvoid surface(inout SurfaceInfo s) {}");
    std::vector<ScriptProperty> v(2); v[0].name = "a"; v[0].number = 9; v[1].name = "gone"; Shaders::Sync(v, "S"); Check(v.size() == 2 && v[0].number == 5 && v[1].name == "t", "values follow the shader and stay in range", v[0].number, 5);
    { Surface s; s.shader = "S"; s.blend = Surface::Additive; s.stencil = Surface::StencilInside; s.stencilValue = 7; s.renderOrder = -3; s.shaderProperties = v; s.shaderProperties[1].text = "x.png"; Materials::Create("M", s); auto* m = Materials::Find("M"); Check(m && Materials::Text(*m) == Materials::Text(s) && m->stencilValue == 7 && m->renderOrder == -3, "material settings survive saving");
      auto f = ReferencesOf([&](Visitor& r) { m->Reflect(r); }); Check(f.shaders == std::vector<std::string>{ "S" } && f.textures == std::vector<std::string>{ "x.png" }, "shaders and their images are listed"); }
    { Scene s; auto* o = s.Create("o"); o->Add<MeshRenderer>()->material = "M"; auto* e = o->Add<LuaScript>(); e->script = "s.lua"; WriteTextFile(root + "/scripts/s.lua", "function start() assert(self:get('MeshRenderer','a') == 5); self:set('MeshRenderer','a',2); assert(self:get('MeshRenderer','a') == 2 and self.material == ''); self:set('MeshRenderer','Blend','Cutout'); assert(not pcall(function() self:set('MeshRenderer','Shader','none') end)) end");
      s.Update(0.1f); Check(!e->failed, "scripts change shader properties"); auto* p = Materials::Find("M"); Check(p->shaderProperties[0].number == 5, "but not those of the shared material", p->shaderProperties[0].number, 5); }
    std::error_code ec; std::filesystem::remove_all(root, ec);
}

static void TestGraphs(int part) {
    std::string code, error; std::vector<int> lines; int bad = 0, line = 0;
    if (part == 1) {
        for (bool full : { false, true }) {
            ShaderGraph g = ShaderGraph::New(full), h; Check(g.Hlsl(code, lines, error, bad) && Renderer::CheckShader("g", Shaders::Parse(code), error, line), ("the example graph works " + error).c_str());
            Check((int)lines.size() == std::count(code.begin(), code.end(), '\n'), "every line knows its node"); Check(h.Load(g.Save(), error) && h.Save() == g.Save(), "graphs survive saving");
        }
        ShaderGraph g; int a = g.Add("Add", 0, 0).id, b = g.Add("Sine", 0, 0).id, c = g.Add("Power", 0, 0).id; Check(g.Connect({ a, 0, b, 0 }) && g.Connect({ b, 0, c, 0 }) && !g.Connect({ c, 0, a, 0 }) && !g.Connect({ a, 0, a, 1 }), "loops are refused");
        Check(g.Connect({ a, 0, c, 0 }) && g.links.size() == 2, "an input has one connection"); g.Remove(a); Check(g.links.empty(), "removing a node removes its connections");
        Check(!g.Hlsl(code, lines, error, bad), "a graph needs an output"); Check(!g.Load("{\"nodes\":[{\"id\":1,\"type\":\"Nope\"}]}", error) && !g.Load("{", error) && !g.Load("[]", error), "damaged graphs are refused");
        g = {}; int out = g.Add("Material Output", 0, 0).id, n = g.Add("HLSL", 0, 0).id; g.Find(n)->text = "A +\n nonsense"; g.Connect({ n, 0, out, 0 }); g.Hlsl(code, lines, error, bad); Check(!Renderer::CheckShader("g", Shaders::Parse(code), error, line) && line > 0 && lines[line - 1] == n, "an error leads to its node", line);
        g = {}; out = g.Add("Material Output", 0, 0).id; a = g.Add("Number", 0, 0).id; b = g.Add("Color", 0, 0).id; for (int i : { a, b }) { g.Find(i)->exposed = true; g.Find(i)->name = "float"; } g.Connect({ a, 0, out, 3 }); g.Connect({ b, 0, out, 0 });
        Check(!g.Hlsl(code, lines, error, bad) && bad != 0, "two different values cannot share a name"); g.Find(b)->name = "my value"; Check(g.Hlsl(code, lines, error, bad) && Renderer::CheckShader("g", Shaders::Parse(code), error, line), "names that HLSL cannot use are adapted");
        return;
    }
    // Every node, on its own and with vectors of each size connected to it, has to compile.
    int count = 0, index = 0;
    for (auto& t : GraphTypes()) {
        if (t.kind == GraphType::Output || index++ % 2 != part % 2) continue;
        for (bool full : { false, true }) for (size_t o = 0; o < 1; o++) {
            if (!(t.where & (full ? GraphType::Fullscreen : GraphType::Material))) continue;
            ShaderGraph g; g.fullscreen = full; int out = g.Add(full ? "Screen Output" : "Material Output", 0, 0).id, vec = g.Add("Combine", 0, 0).id, add = 0;
            for (int mode = -1; mode < 3; mode++) { if (t.in.empty() && mode >= 0) continue; int n = g.Add(t.name, 0, 0).id; g.Find(n)->exposed = mode < 0; for (size_t i = 0; mode >= 0 && i < t.in.size(); i++) g.Connect({ vec, mode, n, (int)i });
                for (size_t k = 0; k < t.out.size(); k++) { int sum = g.Add("Add", 0, 0).id; g.Connect({ n, (int)k, sum, 0 }); if (add) g.Connect({ add, 0, sum, 1 }); add = sum; } }
            g.Connect({ add, 0, out, 0 }); bool ok = g.Hlsl(code, lines, error, bad) && Renderer::CheckShader("g", Shaders::Parse(code), error, line); if (!ok) { Check(false, (std::string(t.name) + ": " + error).c_str()); } count++;
        }
    }
    Check(count > 30, "nodes compile", count);
}

static void TestGlsl() {      // whether the result is valid GLSL shows in the web build
    Json j; std::string error; bool ok = Renderer::Portable({}, j, error); Check(ok, ("the built-in shaders translate to GLSL " + error).c_str());
    { Json v; ok = Renderer::Portable({}, v, error, true); Check(ok, "and to the form for Vulkan"); if (ok) { const std::string& vs = v.Find("vs")->Find("mesh")->str; Check(vs.find("#version 450") == 0 && vs.find("binding = 0) uniform B0") != std::string::npos && vs.find("gl_VertexID") == std::string::npos && v.Find("ps")->Find("solid")->str.find(", binding = ") != std::string::npos, "which names every binding"); } }
    if (getenv("KEEP_GLSL")) { WriteTextFile(std::string(getenv("KEEP_GLSL")), j.Dump()); }
    // The slice of the CPU path covers the same area as a brute-force count of the shape's cross-section.
    std::vector<Vertex4> t; auto area = [&] { double a = 0; for (size_t i = 0; i + 2 < t.size(); i += 3) { Vec4 u = t[i + 1].p - t[i].p, v = t[i + 2].p - t[i].p; a += 0.5 * std::sqrt(std::max(0.0f, Dot(u, u) * Dot(v, v) - Dot(u, v) * Dot(u, v))); } return a; };
    RenderData::Slice(*GetMesh("Tesseract"), { 0, 0, 0, 1 }, 0.1f, t); Near(area(), 6, 1e-3, "a tesseract's slice is a cube"); RenderData::Slice(*GetMesh("Tesseract"), { 0, 0, 0, 1 }, 0.7f, t); Check(t.empty(), "and nothing beyond its end");
    RenderData::Slice(*GetMesh("Hypersphere"), { 0, 0, 0, 1 }, 0.3f, t); Near(area(), 4 * 3.14159265 * (0.25 - 0.09), 0.06, "a hypersphere's slice is a smaller ball");
    auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 20; i++) RenderData::Slice(*GetMesh("Terrain"), { 0, 0, 0, 1 }, 0.1f, t); printf("      cutting the terrain: %.2f ms for %zu tetrahedra, %zu triangles\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 50, GetMesh("Terrain")->tets.size() / 4, t.size() / 3);
}

static void TestParticles() {
    Environment env; GameObject o; o.id = 7; auto* p = o.Add<ParticleSystem>(); *p = ParticleSystem(); p->owner = &o;
    p->rate = 100; p->lifetime = 1; p->lifetimeVariation = 0; p->spread = 0; p->speed = 2; p->speedVariation = 0; p->sizeVariation = 0; p->size = 1;
    p->Restart(env, true); for (int i = 0; i < 180; i++) p->Simulate(env, 1 / 60.0f);
    Near((double)p->particles.size(), 100, 3, "rate times lifetime particles are alive"); float far_ = 0; for (auto& q : p->particles) { far_ = std::max(far_, Length(q.pos)); if (std::fabs(q.pos.y - 2 * q.age) > 0.05f) { Check(false, "a particle is where its speed took it", q.pos.y, 2 * q.age); break; } } Near(far_, 2, 0.1, "they reach speed times lifetime");
    { auto a = p->particles[0].pos; p->Restart(env, true); for (int i = 0; i < 180; i++) p->Simulate(env, 1 / 60.0f); Check(Length(p->particles[0].pos - a) < 1e-6f, "a restart repeats exactly"); }
    p->looping = false; p->duration = 0.5f; p->burst = 30; p->maxParticles = 50; p->Restart(env, true); Check(p->particles.size() == 30, "a burst comes at once", (double)p->particles.size(), 30); for (int i = 0; i < 20; i++) p->Simulate(env, 1 / 60.0f); Check(p->particles.size() == 50, "the maximum holds", (double)p->particles.size(), 50);
    for (int i = 0; i < 120; i++) p->Simulate(env, 1 / 60.0f); Check(p->Finished(), "it ends after its duration");
    p->rate = 0; p->maxParticles = 100000; p->direction = { 0, 0, 0, 0 }; p->spread = 180; p->spreadW = 1; p->speed = 1; p->Restart(env, false); p->Emit(20000); Vec4 mean, square; for (auto& q : p->particles) { mean += q.velocity * (1 / 20000.0f); for (int k = 0; k < 4; k++) square[k] += q.velocity[k] * q.velocity[k] / 20000; }
    Check(Length(Vec4(mean.x, 0, mean.z, mean.w)) < 0.03f && std::fabs(square.w - square.x) < 0.02f, "a spread of 180 degrees goes evenly through W", square.w, square.x);
    p->spreadW = 0; p->Restart(env, false); p->Emit(500); bool flat = true; for (auto& q : p->particles) flat &= std::fabs(q.velocity.w) < 1e-6f; Check(flat, "without spread in W they stay in their slice");
    p->shape = p->Ball; p->shapeSize = { 4, 4, 0, 0 }; p->Restart(env, false); p->Emit(20000); float in = 0; bool bounds = true; for (auto& q : p->particles) { float r = Length(q.pos); bounds &= r <= 2.001f && std::fabs(q.pos.z) < 1e-6f; in += r < 1 ? 1 / 20000.0f : 0; } Check(bounds, "a flat ball stays flat"); Near(in, 0.25, 0.02, "and is filled evenly");
    { std::vector<ParticleKey> k; Check(ParticleKeys::Parse("0:1; 0.5:0; 1:2", k, false) && k.size() == 3 && std::fabs(ParticleKeys::At(k, .25f).x - .5f) < 1e-5f && ParticleKeys::At(k, .75f).x == 1, "curves are read and mixed");
      auto t = ParticleKeys::Text(p->colorOverLife, true); auto c = p->colorOverLife; Check(ParticleKeys::Parse(t, c, true) && ParticleKeys::Text(c, true) == t, "gradients survive saving"); Check(!ParticleKeys::Parse("0:1,2; x", k, true) && !ParticleKeys::Parse("", k, false) && k.size() == 3, "wrong text is ignored"); }
    for (int i = 0; i < ParticlePresets::count; i++) { ParticlePresets::Apply(*p, i); Scene s, t; auto* a = s.Create("p"); auto* q = a->Add<ParticleSystem>(); ParticlePresets::Apply(*q, i); std::string text = s.Save().Dump(), e; Json j; Json::Parse(text, j, e); t.Load(j); Check(t.Save().Dump() == text, (std::string("preset survives saving: ") + ParticlePresets::names[i]).c_str()); }
    { std::string root = (std::filesystem::temp_directory_path() / ("4dspace_particle_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string(); std::filesystem::create_directories(root + "/scripts"); Assets::SetRoot(root);
      WriteTextFile(root + "/scripts/p.lua", "function start() self:emit(12); self:set('ParticleSystem','Color Over Life','0:1,0,0,1'); self:set('ParticleSystem','Speed',9); assert(self:get('ParticleSystem','Size Over Life') == '0:1; 1:0') end\nfunction update() if scene.time() > 0.3 then self:start_particles() end end");
      Scene s; auto* a = s.Create("a"); auto* q = a->Add<ParticleSystem>(); q->playOnStart = false; auto* l = a->Add<LuaScript>(); l->script = "p.lua"; s.Update(1 / 60.0f); Check(!l->failed && q->particles.size() == 12 && q->speed == 9 && q->colorOverLife.size() == 1, "scripts control particles", (double)q->particles.size(), 12); for (int i = 0; i < 20; i++) s.Update(1 / 60.0f); Check(q->emitting, "scripts start them");
      auto* b = s.Create("b"); auto* e = b->Add<ParticleSystem>(); ParticlePresets::Apply(*e, 5); e->destroyWhenFinished = true; for (int i = 0; i < 200; i++) s.Update(1 / 60.0f); Check(!s.Find("b"), "a finished effect can remove its object"); std::error_code ec; std::filesystem::remove_all(root, ec); }
}

static void TestScripts() {
    std::string root = (std::filesystem::temp_directory_path() / ("4dspace_script_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string();
    std::filesystem::create_directories(root + "/scripts"); std::filesystem::create_directories(root + "/prefabs"); Assets::SetRoot(root);
    auto errors = [] { int n = 0; for (auto& e : LogEntries()) if (e.level == LogLevel::Error) n += e.count; return n; };
    auto attach = [&](GameObject* o, const char* name, const std::string& code) { WriteTextFile(root + "/scripts/" + name, code); auto* l = o->Add<LuaScript>(); l->script = name; l->SyncProperties(); return l; };
    // Each check is a Lua assert; a script that fails logs an error and stops.
    auto passes = [&](const char* what, const std::string& code, int frames = 3) {
        static int n = 0; Scene s; auto* o = s.Create("me"); o->Add<MeshRenderer>()->mesh = "24-Cell"; o->Add<Rigidbody>(); s.Create("other")->transform.position = { 3, 0, 4, 0 };
        int before = errors(); auto* l = attach(o, ("t" + std::to_string(n++) + ".lua").c_str(), code);
        for (int i = 0; i < frames; i++) s.Update(0.5f);
        Check(errors() == before && !l->failed, what);
    };
    passes("vectors", "function start() local v = vec4(1,2,3,4) + vec4(1) * 2; assert(v == vec4(3,2,3,4)); assert(vec4(0,3,0,4).length == 5); assert((2 * v / 2) == v); assert(-v == v * -1); v.w = 9; assert(v.w == 9) end");
    passes("move, scale, colour", "function start() self.position = vec4(1,2,3,4); self:move(vec4(0,0,0,1)); assert(self.position == vec4(1,2,3,5)); self.scale = 2; assert(self.scale.w == 2); self.color = vec4(1,0,0,1); assert(self.color.x == 1) end");
    passes("rotation in a 4D plane", "function start() self:rotate('XW', 90); assert(math.abs(self.right:dot(vec4(1,0,0,0))) < 1e-4); assert(math.abs(self.rotation.XW - 90) < 0.1) end");
    passes("find, distance, handles", "function start() local o = scene.find('other'); assert(o and o.name == 'other'); assert(self:distance_to(o) == 5); assert(o == scene.find('other') and o ~= self); assert(scene.find('nobody') == nil); o:destroy(); assert(not o:exists()) end");
    passes("component fields", "function start() self:set('Rigidbody', 'Mass', 4); assert(self:get('Rigidbody', 'Mass') == 4); self:push(vec4(0,8,0,0)); assert(self.velocity.y == 2); self:add('Light'); self:set('Light', 'Intensity', 3); assert(self:has('Light')); self:set('MeshRenderer','Mesh','Tiger'); assert(self.mesh == 'Tiger') end");
    passes("spawn and list", "function start() for i = 1, 3 do scene.spawn{ name='s', mesh='5-Cell', position=vec4(i), physics=true } end; assert(#scene.find_all('s') == 3); assert(scene.find('s'):get('Collider','Shape') == 'Convex (from mesh)') end");
    passes("timers", "local n = 0; function start() after(0.6, function() n = n + 1 end) end; local f = 0; function update(dt) f = f + 1; if f == 1 then assert(n == 0) end; if f == 3 then assert(n == 1) end end", 4);
    passes("game values", "function start() game.score = 3; game.score = game.score + 1; assert(game.score == 4); game.keys = 2; assert(game.keys == 2); assert(game.none == nil) end");
    passes("files and system are out of reach", "function start() assert(not io and not os and not require and not load and not dofile and not debug and not package) end");
    passes("bad calls raise clear errors", "function start() local ok, e = pcall(function() self:rotate('AB', 1) end); assert(not ok and e:find('unknown plane')); ok, e = pcall(function() return self.nothing end); assert(not ok and e:find('no field')); ok, e = pcall(function() self:get('Light','Intensity') end); assert(not ok and e:find('no Light')) end");

    passes("physics questions", "function start() local t = scene.spawn{ name='wall', position=vec4(0,0,5,0), solid=true }; local h = physics.raycast(self.position, vec4(0,0,2,0)); assert(h and h.object == t and math.abs(h.distance - 4.5) < 1e-3 and h.normal.z < -0.99 and math.abs(h.point.z - 4.5) < 1e-3); "
        "assert(physics.raycast(self.position, vec4(0,0,1,0), 3) == nil); assert(physics.raycast(self.position, vec4(0,0,1,0), { ignore = t }) == nil); assert(physics.raycast(self.position, vec4(0,0,1,0), 9, { ignore = { self, t } }) == nil); assert(#physics.raycast_all(vec4(0,0,9,0), vec4(0,0,-1,0)) == 1); "
        "assert(math.abs(physics.raycast(self.position, vec4(0,0,1,0), 9, { radius = 0.5 }).distance - 4) < 1e-3); assert(#physics.overlap_sphere(vec4(0,0,5,1), 0.6) == 1 and #physics.overlap_sphere(vec4(0,0,5,1), 0.4) == 0); assert(#physics.overlap_box(vec4(0,0,4,0), 1.2, { rotation = { XW = 45 } }) == 1); "
        "local b = scene.spawn{ position=vec4(0,0,6,0), solid=true }; assert(b:is_touching(t) and #b:touching() == 1); b.position = vec4(0,0,6.1,0); assert(not b:is_touching(t)); local ok, e = pcall(physics.raycast, vec4(), vec4()); assert(not ok and e:find('cannot be zero')); ok, e = pcall(physics.raycast, vec4(), vec4(1), 5, { radios = 1 }); assert(not ok and e:find('unknown option')) end");
    passes("events", "local a = event('x'); local n, sum = 0, 0; a:connect(function(v) n = n + 1; sum = sum + v end); function start() assert(a == event('x') and a ~= event('y') and event() ~= event()); assert(a:fire(5) == 1 and a(6) == 1 and n == 2 and sum == 11); "
        "local c = a:once(function() n = n + 100 end); a(0); a(0); assert(n == 104); local d = a:connect(function() n = 0 end); assert(d:disconnect() and not d:disconnect()); a(0); assert(n == 105 and a.listeners == 1 and a.name == 'x'); assert(self:event('x') ~= a and self:event('x') == scene.find('me'):event('x')); "
        "assert(event('nobody'):fire() == 0); local k; k = a:connect(function() k:disconnect() end); a(0); assert(a.listeners == 1) end");
    { Scene s; auto* a = s.Create("a"); auto* b = s.Create("b"); auto* c = s.Create("c"); int before = errors();
      attach(a, "door.lua", "function update() event('open'):fire(self, 7); self:event('own'):fire() end");
      attach(b, "ear.lua", "event('open'):connect(function(who, n) assert(who.name == 'a' and self.name ~= 'a'); game[self.name] = (game[self.name] or 0) + n end); function start() scene.find('a'):event('own'):connect(function() game.own = (game.own or 0) + 1 end) end");
      auto* l = c->Add<LuaScript>(); l->script = "ear.lua"; s.Update(0.1f); Check(errors() == before && s.globals["b"] == 7 && s.globals["c"] == 7 && s.globals["own"] == 2, "events reach every script", s.globals["b"], 7);
      s.Destroy(*b); s.Update(0.1f); s.Update(0.1f); Check(errors() == before && s.globals["b"] == 7 && s.globals["c"] == 21, "a destroyed object stops listening", s.globals["b"], 7);
      l->Restart(); s.Update(0.1f); s.Update(0.1f); Check(s.globals["c"] == 35, "reloading a script does not listen twice", s.globals["c"], 35); }
    { Scene s; int before = errors(); auto* bad = attach(s.Create("bad"), "badear.lua", "event('e'):connect(function() error('oops') end)"); attach(s.Create("ok"), "ear2.lua", "event('e'):connect(function() game.ok = 1 end)");
      auto* f = attach(s.Create("f"), "fire.lua", "function start() event('e')(); game.after = 1 end"); s.Update(0.1f); Check(bad->failed && !f->failed && s.globals["ok"] == 1 && s.globals["after"] == 1 && errors() == before + 1, "a failing listener does not stop the others", errors() - before, 1);
      auto* loop = attach(s.Create("l"), "self.lua", "event('l'):connect(function() event('l')() end); function start() event('l')() end"); s.Update(0.1f); Check(loop->failed, "an event that fires itself is stopped"); }

    { Scene s; auto* a = s.Create("a"); auto* b = s.Create("b"); int before = errors();
      attach(a, "a.lua", "value = 1; function start() value = 5 end; function update() assert(value == 5) end");
      attach(b, "b.lua", "value = 2; got = 0; function start() end; function hit(n) got = got + n end; function update() assert(value == 2) end");
      attach(a, "c.lua", "function update() scene.find('b'):send('hit', 7) end");
      auto* d = attach(b, "d.lua", "function update() end"); (void)d;
      for (int i = 0; i < 3; i++) s.Update(0.1f); Check(errors() == before, "scripts have separate globals and can call each other"); }
    { Scene s; auto* o = s.Create("p"); auto* l = attach(o, "p.lua", "properties = { speed = 2, on = true, label = 'x', dir = vec4(1,2,3,4) }\nfunction start() assert(properties.speed == 6 and properties.label == 'x') end\nfunction update() self.position = vec4(properties.speed) end");
      Near((double)l->properties.size(), 4, 0, "properties are declared to the inspector");
      for (auto& p : l->properties) if (p.name == "speed") p.number = 6;
      Json j = s.Save(); std::string err; Json back; Json::Parse(j.Dump(), back, err); Scene t; t.Load(back); int before = errors(); t.Update(0.1f);
      Near(t.Find("p")->transform.position.x, 6, 0, "edited properties survive saving"); Check(errors() == before, "script sees the edited value");
      for (auto& p : t.Find("p")->Get<LuaScript>()->properties) if (p.name == "speed") p.number = 9;
      t.Find("p")->Get<LuaScript>()->ApplyProperties(); t.Update(0.1f); Near(t.Find("p")->transform.position.x, 9, 0, "properties can change while running");
      Check(t.References().scripts == std::vector<std::string>{ "p.lua" }, "script references are listed"); }
    { Scene s; auto* o = s.Create("bad"); auto* l = attach(o, "bad.lua", "function update()\n  local x = nil\n  x.y = 1\nend"); int before = errors(); for (int i = 0; i < 5; i++) s.Update(0.1f);
      Check(l->failed && errors() == before + 1, "a failing script stops after one error"); Check(LogEntries().back().text.find("bad.lua:3:") != std::string::npos, "the error names file and line"); }
    { Scene s; auto* l = attach(s.Create("loop"), "loop.lua", "function update() while true do end end"); auto t0 = std::chrono::steady_clock::now(); s.Update(0.1f);
      double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); Check(l->failed && sec < 5, "an endless loop is stopped", sec); }
    { Scene s; auto* f = s.Create("floor"); f->transform.position = { 0,-0.5f,0,0 }; f->transform.scale = { 10,1,10,10 }; f->Add<Collider>(); auto* o = s.Create("ball"); o->transform.position = { 0, 1.5f, 0, 0 };
      o->Add<Collider>()->shape = Collider::Hypersphere; o->Add<Rigidbody>(); int before = errors();
      attach(o, "hit.lua", "function on_collision(other) assert(other.name == 'floor'); game.hits = (game.hits or 0) + 1; self.velocity = vec4(0, 4, 0, 0) end function on_collision_end(other) game.left = (game.left or 0) + 1 end");
      Physics4D p; for (int i = 0; i < 100; i++) { s.Update(1 / 60.0f); p.Update(s, 1 / 60.0f); }
      Check(errors() == before && s.globals["hits"] >= 1 && s.globals["left"] >= 1, "collision events reach scripts", s.globals["hits"], s.globals["left"]); }
    { ScriptInfo i = Scripts::Check("function start()\n  local = 3\nend", "x.lua"); Check(!i.ok && i.line == 2, "syntax errors report the line", i.line, 2); Check(Scripts::Check(Scripts::kTemplate, "t.lua").ok, "the new-script template is valid"); }
    { WriteSampleScripts(root + "/scripts"); Scene s; BuildSampleScene(s); int before = errors(); Physics4D p; for (int i = 0; i < 1200; i++) { s.Update(1 / 60.0f); p.Update(s, 1 / 60.0f); }
      Check(errors() == before, "sample scripts run without errors"); int n = 0; s.ForEach([&](GameObject& o) { n += o.name == "Fountain Shape"; }); Near(n, 8, 0, "fountain keeps its limit"); }
    {   // the third sample scene: assets are complete, stepping on the button opens the door, stepping off closes it, walls hide the player
        const std::string own = root + "/showcase"; for (const char* d : { "textures", "materials", "shaders", "scripts" }) std::filesystem::create_directories(own + "/" + d); WriteShowcaseAssets(own); Assets::SetRoot(own); Scene s; BuildShowcaseScene(s); int before = errors(); auto r = s.References();
        bool whole = !r.materials.empty() && !r.shaders.empty(); for (auto& m : r.materials) { auto* x = Materials::Find(m); whole &= x && (x->texture.empty() || Textures::Exists(x->texture)) && (x->shader.empty() || (Shaders::Find(x->shader) && Shaders::Find(x->shader)->ok)); } for (auto& x : r.shaders) whole &= Shaders::Find(x) && Shaders::Find(x)->ok; Check(whole, "the Showcase finds its materials, images and shaders");
        Physics4D p; auto run = [&](int n) { for (int i = 0; i < n; i++) { s.Update(1 / 60.0f); p.Update(s, 1 / 60.0f); } }; auto *door = s.Find("Door"), *player = s.Find("Player"), *watcher = s.Find("Watcher"); const float closed = door->World().t.y; run(60); Near(door->World().t.y, closed, 1e-3, "the door is closed at first"); Check(watcher->Get<MeshRenderer>()->emission > 1, "the watcher sees the player");
        player->transform.position = { 4, 0.8f, -4, 0 }; player->Get<Rigidbody>()->velocity = {}; run(120); Near(door->World().t.y, closed + 3.2f, 0.01, "the button's event opens the door"); player->transform.position = { 0, 0.8f, 9, 0 }; player->Get<Rigidbody>()->velocity = {}; run(120); Near(door->World().t.y, closed, 0.01, "and closes it again"); Check(watcher->Get<MeshRenderer>()->emission < 1, "walls hide the player from the watcher"); Check(errors() == before, "the Showcase runs without errors"); }
    std::error_code ec; std::filesystem::remove_all(root, ec);
}

// 3D models turned into 4D ones. The chair consists of boxes, so that every point's side is known exactly.
static void TestModels(int part) {
    namespace fs = std::filesystem; const std::string before = Assets::Root(), root = (fs::temp_directory_path() / ("4dspace_model_test_" + std::to_string(part) + "_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string(); fs::create_directories(fs::u8path(root + "/assets")); Assets::SetRoot(root + "/assets");
    struct Box { Vec4 c, s; }; const std::vector<Box> boxes = { { { 0, 0.45f, 0, 0 }, { 0.5f, 0.06f, 0.5f, 0 } }, { { -0.2f, 0.21f, -0.2f, 0 }, { 0.08f, 0.42f, 0.08f, 0 } }, { { 0.2f, 0.21f, -0.2f, 0 }, { 0.08f, 0.42f, 0.08f, 0 } }, { { -0.2f, 0.21f, 0.2f, 0 }, { 0.08f, 0.42f, 0.08f, 0 } }, { { 0.2f, 0.21f, 0.2f, 0 }, { 0.08f, 0.42f, 0.08f, 0 } }, { { 0, 0.74f, -0.2f, 0 }, { 0.5f, 0.5f, 0.08f, 0 } } };
    auto obj = [&](const std::vector<Box>& list, bool mixed) { std::string t = "mtllib look.mtl\n"; int n = 0; for (auto& b : list) { t += &b == &list.back() ? "usemtl back\n" : "usemtl wood\n"; for (int k = 0; k < 8; k++) { char l[96]; snprintf(l, sizeof l, "v %.4f %.4f %.4f\n", b.c.x + b.s.x * ((k & 1) - 0.5f), b.c.y + b.s.y * ((k >> 1 & 1) - 0.5f), -b.c.z + b.s.z * ((k >> 2) - 0.5f)); t += l; }
        const int f[6][4] = { { 1, 3, 4, 2 }, { 5, 6, 8, 7 }, { 1, 2, 6, 5 }, { 3, 7, 8, 4 }, { 1, 5, 7, 3 }, { 2, 4, 8, 6 } }; for (int q = 0; q < 6; q++) { t += "f"; for (int k = 0; k < 4; k++) t += " " + std::to_string(n + f[q][mixed && q % 2 ? 3 - k : k]); t += "\n"; } n += 8; } return t; };
    auto write = [&](const std::string& name, const std::string& text) { WriteTextFile(root + "/" + name, text); return root + "/" + name; }; write("look.mtl", "newmtl wood\nKd 0.5 0.25 0.1\nnewmtl back\nKd 1 0 0\nd 0.5\n");
    const std::string chair = write("chair.obj", obj(boxes, true)), cube = write("cube.obj", obj({ { { 3, 4, 5, 0 }, { 2, 2, 2, 0 } } }, false)); auto import = [&](const std::string& file, ModelOptions o, std::string name = "") { std::string notes, error; if (!ImportModel(file, o, name, notes, error)) { printf("      %s\n", error.c_str()); return std::string(); } return name; };
    double solid = 0; for (auto& b : boxes) solid += b.s.x * b.s.y * b.s.z; const float size = 0.99f; solid /= size * size * size; auto unit = [&](Vec4 q) { q.w = 0; return q * size + Vec4(0, 0.495f, 0, 0); };     // the model is 0.99 high, and moved to its middle
    auto depth = [&](Vec4 q, const ModelOptions& o) { const float T = o.thickness / 2, w = q.w / T; float s = 0; if (o.shape == Model::Straight) s = 1; else if (o.shape == Model::Tapered) s = 1 - std::fabs(w); else { const float k[] = { 0, 0.70710678f, 1 }; const float a = std::fabs(w); s = a < k[1] ? 1 + (k[1] - 1) * a / k[1] : k[1] * (1 - a) / (1 - k[1]); }      // the four stretches used for collisions
        if (o.shape != Model::Straight && s < 0.01f) return 0.0f; const float a = -o.twist * kDeg * w / 2, c = std::cos(a), n = std::sin(a); Vec4 p = unit(Vec4(q.x * c + q.z * n, q.y, q.z * c - q.x * n, 0) * (1 / s)); float best = 1e9f; for (auto& b : boxes) { float d = -1e9f; for (int i = 0; i < 3; i++) d = std::max(d, std::fabs(p[i] - b.c[i]) - b.s[i] / 2); best = std::min(best, d); } return std::max(best * s, (std::fabs(w) - 1) * T); };
    std::mt19937 rng(5 + part); std::uniform_real_distribution<float> u(-1, 1); auto turn = [&] { Mat4 m; for (int p = 0; p < 6; p++) m = m * RotatePlane((Plane)p, u(rng) * 3.14f); return m; };
    if (part == 0) {
        for (int shape = 0; shape < 3; shape++) for (float twist : { 0.0f, 90.0f }) {
            ModelOptions o; o.shape = shape; o.twist = twist; const std::string name = import(chair, o), label = std::string("chair ") + (shape == 0 ? "rounded" : shape == 1 ? "tapered" : "straight") + (twist ? ", twisted: " : ": "); const Mesh4D* m = GetMesh(name); Check(m != nullptr, (label + "imported").c_str()); if (!m) continue;
            double vol = 0; bool outward = true; std::map<std::array<int, 12>, int> faces;
            for (size_t t = 0; t < m->tets.size(); t += 4) { Vec4 p[4], ns; for (int k = 0; k < 4; k++) { p[k] = m->verts[m->tets[t + k]].p; ns += m->verts[m->tets[t + k]].n; } Vec4 n = Cross(p[1] - p[0], p[2] - p[0], p[3] - p[0]); if (Length(n) < 1e-10f) continue; if (Dot(n, ns) < 0) n = -n; outward &= Dot(Normalize(n), Normalize(ns)) > (twist ? 0.3f : 0.6f); vol += Dot(n, p[0]) / 24.0;
                for (int s = 0; s < 4; s++) { std::array<std::array<int, 4>, 3> q; int k = 0; for (int i = 0; i < 4; i++) if (i != s) { for (int a = 0; a < 4; a++) q[k][a] = (int)std::lround(p[i][a] * 5000); k++; } std::sort(q.begin(), q.end()); if (q[0] == q[1] || q[1] == q[2]) continue; std::array<int, 12> key; for (int i = 0; i < 12; i++) key[i] = q[i / 4][i % 4]; faces[key]++; } }
            const double T = o.thickness / 2, want = solid * T * (shape == Model::Rounded ? 3 * kPi / 8 : shape == Model::Tapered ? 0.5 : 2.0); Near(vol, want, want * 0.12, label + "hypervolume"); Check(outward, (label + "normals agree with geometry").c_str()); int open = 0; for (auto& f : faces) open += f.second & 1; if (shape != Model::Straight) Check(open == 0, (label + "boundary is closed").c_str(), open);
            Scene s; auto* g = Models::Place(s, name, nullptr, true); g->transform.rotation = turn(); g->transform.scale = { 2, 2, 2, 2 }; const Mat4 inv = Transpose(g->WorldRotation()); int wrong = 0, inside = 0; std::string where;
            for (int i = 0; i < 6000; i++) { Vec4 q(u(rng), u(rng), u(rng), u(rng) * (float)T * 2.4f); const float d = depth(q * 0.5f, o) * 2; if (std::fabs(d) < (twist ? 0.09f : 0.045f)) continue; const Vec4 at = g->WorldRotation() * q; const bool hit = !OverlapSphere(s, at, 0.005f).empty(); inside += d < 0; if (hit != (d < 0)) { wrong++; if (where.empty()) { char b[96]; snprintf(b, sizeof b, " (%.2f %.2f %.2f %.2f, %s)", q.x, q.y, q.z, q.w, hit ? "not empty" : "not solid"); where = b; } } } (void)inv;
            Check(wrong == 0 || (twist && wrong < 30), (label + "solid where it is drawn" + where).c_str(), wrong, 0); if (!twist) Check(inside > 3, (label + "checked inside").c_str(), inside);
        }
    } else if (part == 1) {
        ModelOptions o; o.shape = Model::Straight; o.thickness = 1; const std::string name = import(cube, o); auto* c = GetConvexShape(name); Check(c && c->planes.size() == 8 && c->verts.size() == 16 && c->edges.size() == 32, "a cube becomes exactly a tesseract", c ? (double)c->planes.size() : 0, 8);
        if (c) for (int i = 0; i < 4; i++) Near(c->moment[i], 1 / 12.0, 1e-3, "its mass is spread like a tesseract's"); Check(import(cube, o) == "cube 2" && import(cube, o, "Tesseract") == "Tesseract 2", "names that are taken get a number"); Check(!GetMesh("nothing") && !GetMesh("../cube") && !GetMesh("cube#9") && GetMesh("cube#1"), "unknown names give nothing");
        const std::string ch = import(chair, {}); auto* m = Models::Find(ch); Check(m && m->materials.size() == 2 && m->materials[1].blend == Surface::Transparent && std::fabs(m->materials[1].color.w - 0.5f) < 1e-4f, "materials are read"); Check(m && m->hulls.size() == 6, "the chair has six convex parts", m ? (double)m->hulls.size() : 0, 6);
        { ModelOptions firm; firm.shape = Model::Straight; Scene s; auto* g = Models::Place(s, import(chair, firm), nullptr, true); g->Add<Rigidbody>(); g->transform.position = { 0, 0.6f, 0, 0 }; auto* f = s.Create("floor"); f->transform.position = { 0, -0.5f, 0, 0 }; f->transform.scale = { 20, 1, 20, 20 }; f->Add<Collider>(); auto r = s.References(); Check(r.meshes.size() == 2 && g->children.size() == 1, "each material has its own object", (double)r.meshes.size(), 2); Physics4D p; for (int i = 0; i < 360; i++) p.Step(s, 1 / 120.0f); Near(g->World().t.y, 0.5, 0.02, "it stands on its legs"); Check(g->WorldRotation().Col(1).y > 0.99f && Length(g->Get<Rigidbody>()->velocity) < 0.05f, "and stays there", g->WorldRotation().Col(1).y, 1);
          RayHit hit; Check(Raycast(s, { 0, 0.25f, -3, 0 }, Axis(2), 10, hit) == false || hit.object != g, "a ray goes between the legs"); Check(Raycast(s, { 0, 0.75f, -3, 0 }, Axis(2), 10, hit) && hit.object == g && std::fabs(hit.distance - (3 - 0.24f / size)) < 0.02f, "and hits the back", hit.distance, 3 - 0.24f / size); }
        { std::string t; const int n = 40, k = 16; for (int i = 0; i < n; i++) for (int j = 0; j < k; j++) { const float a = 2 * kPi * i / n, b = 2 * kPi * j / k, r = 0.38f + 0.12f * std::cos(b); char l[96]; snprintf(l, sizeof l, "v %.5f %.5f %.5f\n", r * std::cos(a), 0.12f * std::sin(b), r * std::sin(a)); t += l; } for (int i = 0; i < n; i++) for (int j = 0; j < k; j++) { char l[96]; snprintf(l, sizeof l, "f %d %d %d %d\n", i * k + j + 1, i * k + (j + 1) % k + 1, (i + 1) % n * k + (j + 1) % k + 1, (i + 1) % n * k + j + 1); t += l; }
          const std::string ring = import(write("ring.obj", t), {}); Scene s; Models::Place(s, ring, nullptr, true); int wrong = 0, holes = 0; for (int i = 0; i < 4000; i++) { const Vec4 q(u(rng) * 0.5f, u(rng) * 0.2f, u(rng) * 0.5f, 0); const float d = std::sqrt(std::pow(std::sqrt(q.x * q.x + q.z * q.z) - 0.38f, 2.0f) + q.y * q.y) - 0.12f; if (std::fabs(d) < 0.05f) continue; holes += d > 0; wrong += (!OverlapSphere(s, q, 0.005f).empty()) != (d < 0); } Check(holes > 200 && wrong < 8, "a ring keeps its hole", wrong, 0); }
        // A sphere with many triangles and a picture, as glTF with everything inside.
        std::string bin; const int n = 60; auto put = [&](const void* d, size_t l) { bin.append((const char*)d, l); }; for (int j = 0; j <= n; j++) for (int i = 0; i <= n; i++) { const float a = 2 * kPi * i / n, b = kPi * j / n, v[3] = { std::sin(b) * std::cos(a), std::cos(b), -std::sin(b) * std::sin(a) }; put(v, 12); } const size_t uvAt = bin.size(); for (int j = 0; j <= n; j++) for (int i = 0; i <= n; i++) { const float v[2] = { float(i) / n, float(j) / n }; put(v, 8); } const size_t idAt = bin.size(); int ids = 0; for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) { const uint16_t a = uint16_t(j * (n + 1) + i), b = a + 1, c = uint16_t(a + n + 1), d = c + 1, q[6] = { a, c, d, a, d, b }; put(q, 12); ids += 6; }
        auto base64 = [](const std::string& d) { const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string r; for (size_t i = 0; i < d.size(); i += 3) { uint32_t v = (uint8_t)d[i] << 16 | (i + 1 < d.size() ? (uint8_t)d[i + 1] << 8 : 0) | (i + 2 < d.size() ? (uint8_t)d[i + 2] : 0); for (int k = 0; k < 4; k++) r += i + k < d.size() + 1 ? t[v >> (18 - 6 * k) & 63] : '='; } return r; };
        Image im; im.width = im.height = 2; im.rgba.assign(16, 200); SavePngFile(root + "/p.png", im); std::string png; ReadTextFile(root + "/p.png", png); const std::string count = std::to_string((n + 1) * (n + 1)); std::string g = "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"scale\":[-3,3,3],\"translation\":[5,0,1]}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"TEXCOORD_0\":1},\"indices\":2,\"material\":0}]}],\"materials\":[{\"name\":\"M\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],\"textures\":[{\"source\":0}],\"images\":[{\"uri\":\"data:image/png;base64," + base64(png) + "\"}],\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":" + count + ",\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5126,\"count\":" + count + ",\"type\":\"VEC2\"},{\"bufferView\":2,\"componentType\":5123,\"count\":" + std::to_string(ids) + ",\"type\":\"SCALAR\"}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":" + std::to_string(uvAt) + "},{\"buffer\":0,\"byteOffset\":" + std::to_string(uvAt) + ",\"byteLength\":" + std::to_string(idAt - uvAt) + "},{\"buffer\":0,\"byteOffset\":" + std::to_string(idAt) + ",\"byteLength\":" + std::to_string(bin.size() - idAt) + "}],\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + ",\"uri\":\"data:application/octet-stream;base64," + base64(bin) + "\"}]}";
        ModelOptions few; few.maxTriangles = 1200; auto* ball = Models::Find(import(write("ball.gltf", g), few)); Check(ball && ball->triangles.size() / 3 <= 1200 && ball->triangles.size() / 3 > 1000, "many triangles become few", ball ? ball->triangles.size() / 3.0 : 0, 1200);
        if (ball) { double off = 0, in = 0, slip = 0; for (auto& q : ball->points) off = std::max(off, (double)std::fabs(Length(q) - 0.5f)); for (size_t i = 0; i < ball->triangles.size(); i++) { auto& q = ball->points[ball->triangles[i]]; slip = std::max(slip, (double)std::fabs(std::acos(std::clamp(q.y * 2, -1.0f, 1.0f)) / kPi - ball->uvs[i].y)); } for (size_t i = 0; i < ball->triangles.size(); i += 3) { auto &a = ball->points[ball->triangles[i]], &b = ball->points[ball->triangles[i + 1]], &c2 = ball->points[ball->triangles[i + 2]]; const Vec4 e = b - a, f = c2 - a; in += Dot(a, Vec4(e.y * f.z - e.z * f.y, e.z * f.x - e.x * f.z, e.x * f.y - e.y * f.x, 0)) / 6; }
          Check(off < 1e-3, "they stay on the surface", off, 0); Near(in, kPi / 6, 0.02, "it stays a ball, right side out although mirrored"); Check(slip < 1e-3, "the picture stays in its place", slip, 0); Check(Textures::Exists(ball->materials[0].texture), "its picture is part of the project"); }
        for (auto& bad : { std::string("{\"asset\":{}}"), g.substr(0, g.size() / 2), std::string("glTF\2\0\0\0\xff\xff\xff\xff\xff\xff\xff\x7fJSON", 20) }) Check(import(write("bad.glb", bad), {}).empty(), "a damaged file is refused"); { std::string b2 = g; const std::string old = "\"count\":" + count; for (size_t at; (at = b2.find(old)) != std::string::npos;) b2.replace(at, old.size(), "\"count\":9999999"); Check(import(write("bad.gltf", b2), {}).empty(), "so is one that promises more than it has"); }
        { WriteTextFile(root + "/assets/models/broken.model4d", "{\"format\":\"4DSpace model\",\"points\":[0,0,0],\"triangles\":[0,1,2]}"); Models::Forget(); Check(!GetMesh("broken"), "a damaged model is refused"); }
    } else {                                   // throwing models at things, and at each other
        std::vector<std::string> names; ModelOptions o; names.push_back(import(chair, o)); o.shape = Model::Tapered; names.push_back(import(chair, o)); o.shape = Model::Straight; o.twist = 60; names.push_back(import(chair, o)); names.push_back(import(cube, {})); int through = 0, sunk = 0, count = 0; double worst = 0;
        for (auto& n : names) for (float speed : { 5.0f, 40.0f, 150.0f }) for (int axis = 0; axis < 4; axis++) { Scene s; Physics4D p; auto* w = s.Create("wall"); w->transform.scale = { 8, 8, 8, 8 }; w->transform.scale[axis] = 0.05f; w->Add<Collider>(); auto* b = Models::Place(s, n, nullptr, true); b->transform.position = Axis(axis) * -2; b->transform.rotation = turn(); auto* r = b->Add<Rigidbody>(); r->velocity = Axis(axis) * speed; r->gravityScale = 0; for (int k = 0; k < (int)(4 / speed * 120) + 6; k++) p.Step(s, 1 / 120.0f); count++; if (b->World().t[axis] > 0) { through++; printf("      %s at %.0f m/s along %d: %.2f\n", n.c_str(), speed, axis, b->World().t[axis]); } }
        { Scene s; Physics4D p; auto* f = s.Create("floor"); f->transform.position = { 0, -0.5f, 0, 0 }; f->transform.scale = { 30, 1, 30, 30 }; f->Add<Collider>(); std::vector<GameObject*> all; for (int i = 0; i < 16; i++) { auto* b = Models::Place(s, names[i % 4], nullptr, true); b->transform.position = { (i % 4 - 1.5f) * 0.9f, 0.8f + i / 4 * 1.0f, 0.1f * i, 0 }; b->transform.rotation = turn(); b->Add<Rigidbody>(); all.push_back(b); }
          double total = 0; const int steps = 480; for (int k = 0; k < steps; k++) { auto t0 = std::chrono::steady_clock::now(); p.Step(s, 1 / 120.0f); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); total += ms; worst = std::max(worst, ms); } printf("      16 models in a pile: %.2f ms per step, at most %.2f\n", total / steps, worst); double fast = 0; for (auto* b : all) { sunk += b->World().t.y < 0; fast = std::max(fast, (double)Length(b->Get<Rigidbody>()->velocity)); } Check(sunk == 0, "a pile of models lies on the floor", sunk, 0); Check(fast < 1.5, "and calms down", fast, 0); }
        Check(through == 0, "models do not fly through walls", through, 0); printf("      %d shots\n", count);
    }
    Assets::SetRoot(before); std::error_code ec; fs::remove_all(fs::u8path(root), ec);
}

// ---------------------------------------------------------------- animations
static void TestAnimations() {
    namespace fs = std::filesystem; const std::string before = Assets::Root(), root = (fs::temp_directory_path() / ("4dspace_animation_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string(); fs::create_directories(fs::u8path(root + "/assets")); Assets::SetRoot(root + "/assets");
    // A square column, 0.4 wide and 2 high. The lower half hangs on one bone, the upper half on another at height 1, the ring between them on both.
    std::string bin; std::string views, accessors; int count = 0;
    auto put = [&](const void* d, size_t n, int kind, const char* type, size_t items, bool unit = false) { while (bin.size() % 4) bin += '\0'; const char* comma = count ? "," : ""; views += comma + ("{\"buffer\":0,\"byteOffset\":" + std::to_string(bin.size()) + ",\"byteLength\":" + std::to_string(n) + "}"); accessors += comma + ("{\"bufferView\":" + std::to_string(count) + ",\"componentType\":" + std::to_string(kind) + ",\"count\":" + std::to_string(items) + ",\"type\":\"" + type + "\"" + (unit ? ",\"normalized\":true" : "") + "}"); bin.append((const char*)d, n); return count++; };
    std::vector<float> pos; std::vector<uint8_t> joints, weights; std::vector<uint16_t> tri; const float ys[] = { 0, 0.5f, 1, 1.5f, 2 };
    for (float y : ys) for (int k = 0; k < 4; k++) { pos.insert(pos.end(), { k == 0 || k == 3 ? -0.2f : 0.2f, y, k < 2 ? -0.2f : 0.2f }); joints.insert(joints.end(), { 0, 1, 0, 0 }); const int up = y < 0.9f ? 0 : y > 1.1f ? 255 : 128; weights.insert(weights.end(), { uint8_t(255 - up), uint8_t(up), 0, 0 }); }
    for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) { const int a = r * 4 + k, b = r * 4 + (k + 1) % 4; for (int i : { a, b + 4, b, a, a + 4, b + 4 }) tri.push_back((uint16_t)i); } for (int i : { 0, 1, 2, 0, 2, 3, 16, 18, 17, 16, 19, 18 }) tri.push_back((uint16_t)i);
    const int P = put(pos.data(), pos.size() * 4, 5126, "VEC3", 20), J = put(joints.data(), 80, 5121, "VEC4", 20), W = put(weights.data(), 80, 5121, "VEC4", 20, true), I = put(tri.data(), tri.size() * 2, 5123, "SCALAR", tri.size());
    float bind[32] = {}; for (int b = 0; b < 2; b++) for (int i = 0; i < 4; i++) bind[b * 16 + i * 5] = 1; bind[16 + 13] = -1; const int B = put(bind, 128, 5126, "MAT4", 2);
    const float two[] = { 0.5f, 1.5f }, h = std::sqrt(0.5f), bend[] = { 0, 0, 0, 1, 0, 0, h, h }, lift[] = { 0, 1, 0, 0, 3, 0 }; const int T = put(two, 8, 5126, "SCALAR", 2), R = put(bend, 32, 5126, "VEC4", 2), L = put(lift, 24, 5126, "VEC3", 2);
    const float cubic[] = { 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0 }; const int C = put(cubic, 72, 5126, "VEC3", 6);
    auto n = [](int i) { return std::to_string(i); };
    auto file = [&](const std::string& name, const std::string& nodes, const std::string& skins, const std::string& attributes, const std::string& animations) {
        WriteTextFile(root + "/" + name + ".bin", bin); WriteTextFile(root + "/" + name + ".gltf", "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[" + nodes + "],\"scenes\":[{\"nodes\":[0]}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":" + n(P) + attributes + "},\"indices\":" + n(I) + "}]}]," + skins + "\"animations\":[" + animations + "],\"buffers\":[{\"uri\":\"" + name + ".bin\",\"byteLength\":" + std::to_string(bin.size()) + "}],\"bufferViews\":[" + views + "],\"accessors\":[" + accessors + "]}"); return root + "/" + name + ".gltf"; };
    auto channel = [&](int s, int node, const char* what) { return "{\"sampler\":" + n(s) + ",\"target\":{\"node\":" + n(node) + ",\"path\":\"" + what + "\"}}"; }; auto sampler = [&](int out, const char* way) { return "{\"input\":" + n(T) + ",\"output\":" + n(out) + ",\"interpolation\":\"" + way + "\"}"; };
    const std::string bones = "{\"children\":[1,2]},{\"mesh\":0,\"skin\":0},{\"name\":\"low\",\"children\":[3]},{\"name\":\"high\",\"translation\":[0,1,0]}", skin = "\"skins\":[{\"joints\":[2,3],\"inverseBindMatrices\":" + n(B) + "}],", attributes = ",\"JOINTS_0\":" + n(J) + ",\"WEIGHTS_0\":" + n(W);
    const std::string arm = file("arm", bones, skin, attributes, "{\"name\":\"Rig|Bend\",\"channels\":[" + channel(0, 3, "rotation") + "],\"samplers\":[" + sampler(R, "LINEAR") + "]},{\"name\":\"Jump\",\"channels\":[" + channel(0, 3, "translation") + "],\"samplers\":[" + sampler(L, "STEP") + "]},{\"channels\":[" + channel(0, 2, "translation") + "],\"samplers\":[" + sampler(C, "CUBICSPLINE") + "]}");
    const std::string sail = file("sail", "{\"children\":[1],\"scale\":[2,2,2]},{\"mesh\":0,\"translation\":[0,1,0]}", "", "", "{\"name\":\"Turn\",\"channels\":[" + channel(0, 1, "rotation") + "],\"samplers\":[" + sampler(R, "LINEAR") + "]}");
    auto import = [&](const std::string& path, int shape) { ModelOptions o; o.shape = shape; std::string name, notes, error; if (!ImportModel(path, o, name, notes, error)) printf("      %s\n", error.c_str()); else if (shape == 0) printf("      %s\n", notes.c_str()); return name; };
    // Where the file says that a point is after a clip has run for a while, in the space of the file.
    auto bent = [&](Vec4 p, float angle, Vec4 jump, Vec4 base) { const float c = std::cos(angle), s = std::sin(angle), up = p.y < 0.9f ? 0 : p.y > 1.1f ? 1 : 128 / 255.0f; Vec4 q = p - Vec4(0, 1, 0, 0) ; q = Vec4(q.x * c - q.y * s, q.x * s + q.y * c, q.z, 0) + jump; return p * (1 - up) + q * up + base; };
    for (int shape = 0; shape < 3; shape++) {
        const std::string label = shape == 0 ? "rounded" : shape == 1 ? "tapered" : "straight", name = import(arm, shape); const Mesh4D* rest = GetMesh(name); const Model* m = Models::Find(name); const ModelRig* rig = Models::Rig(name); Check(rest && m && rig && m->skeleton.clips.size() == 3, (label + ": three animations came along").c_str()); if (!rest || !rig || m->skeleton.clips.size() != 3) continue;
        Check(m->skeleton.clips[0].name == "Bend" && m->skeleton.clips[1].name == "Jump" && m->skeleton.clips[2].name == "Animation 1", "clip names"); Near(m->skeleton.clips[0].length, 1, 1e-4, "clips begin at zero");
        Scene s; auto* o = Models::Place(s, name, nullptr, true); auto* a = o->Get<Animator>(); auto* r = o->Get<MeshRenderer>(); Check(a && a->modelClip == "Bend", "a placed model gets an Animator"); if (!a) continue;
        auto compare = [&](const std::string& clip, float time, const std::function<Vec4(Vec4)>& want) {
            a->Show(clip, true, time); PoseModels(s); if (!r->posed) { Check(false, (label + ": " + clip + " gives a shape").c_str()); return; } float worst = 0; int checked = 0; bool finite = true;
            for (size_t i = 0; i < rest->verts.size(); i++) { auto& v = r->posed->verts[i]; finite &= std::isfinite(Dot(v.p, v.p)) && std::fabs(Length(v.n) - 1) < 1e-2f; if (rig->verts[i].corner >= rig->surface || std::fabs(rig->stations[rig->verts[i].station].s - 1) > 1e-6f) continue; const Vec4 p = rest->verts[i].p; const Vec4 q = want({ p.x * 2, p.y * 2 + 1, -p.z * 2, 0 }), e((q.x) / 2, (q.y - 1) / 2, -q.z / 2, p.w); worst = std::max(worst, Length(v.p - e)); checked++; }
            Check(checked > 20 && worst < 2e-3f, (label + ": " + clip + " puts every point where the file says").c_str(), worst, 0); Check(finite, "normals stay normals"); };
        compare("Bend", 0, [](Vec4 p) { return p; }); compare("Bend", 0.5f, [&](Vec4 p) { return bent(p, 45 * kDeg, { 0, 1, 0, 0 }, {}); }); compare("Bend", 1, [&](Vec4 p) { return bent(p, 90 * kDeg, { 0, 1, 0, 0 }, {}); });
        compare("Jump", 0.9f, [&](Vec4 p) { return bent(p, 0, { 0, 1, 0, 0 }, {}); }); compare("Jump", 1, [&](Vec4 p) { return bent(p, 0, { 0, 3, 0, 0 }, {}); });
        compare("Animation 1", 0.5f, [&](Vec4 p) { return bent(p, 0, { 0, 1, 0, 0 }, { 0.5f + 3 / 8.0f, 0, 0, 0 }); });
        // Bent surfaces have to stay closed, with normals pointing outwards.
        a->Show("Bend", true, 0.6f); PoseModels(s); { auto& q = *r->posed; int wrong = 0, all = 0; double volume = 0, flat = 0; for (size_t t = 0; t < q.tets.size(); t += 4) { Vec4 p[4], sum; for (int k = 0; k < 4; k++) { p[k] = q.verts[q.tets[t + k]].p; sum += q.verts[q.tets[t + k]].n; } Vec4 c = Cross(p[1] - p[0], p[2] - p[0], p[3] - p[0]); if (Length(c) < 1e-9f) continue; if (Dot(c, sum) < 0) c = -c; volume += Dot(c, p[0]) / 24; all++; const Vec4 u = Normalize(c); wrong += Dot(u, Normalize(sum)) < 0.5f; }
            for (size_t t = 0; t < rest->tets.size(); t += 4) { Vec4 p[4], sum; for (int k = 0; k < 4; k++) { p[k] = rest->verts[rest->tets[t + k]].p; sum += rest->verts[rest->tets[t + k]].n; } Vec4 c = Cross(p[1] - p[0], p[2] - p[0], p[3] - p[0]); if (Dot(c, sum) < 0) c = -c; flat += Dot(c, p[0]) / 24; }
            Check(wrong * 50 < all, (label + ": normals of the bent shape point outwards").c_str(), wrong, 0); Near(volume / flat, 1, 0.12, label + ": bending keeps the hypervolume"); float far = 0; for (auto& e : q.edges) far = std::max(far, Length(e)); Check(far < q.radius * 1.01f && far > q.radius * 0.7f, "the outline moves along", far, q.radius); }
        // Along W the movement can arrive later.
        a->delayW = 0.4f; a->Show("Bend", true, 0.5f); PoseModels(s); { std::map<float, float> reach; for (size_t i = 0; i < rest->verts.size(); i++) { const auto& st = rig->stations[rig->verts[i].station]; if (shape == Model::Straight && rig->verts[i].corner < rig->surface) reach[st.w] = std::min(reach.count(st.w) ? reach[st.w] : 9.0f, r->posed->verts[i].p.x); } if (shape == Model::Straight) Check(reach.size() == 2 && reach.rbegin()->second > reach.begin()->second + 0.1f, "with a W delay the far end moves later", reach.rbegin()->second, reach.begin()->second); } a->delayW = 0;
        a->Show("", true, 0); PoseModels(s); Check(!r->posed && r->Shape() == rest, "without a clip the model rests");
    }
    { const std::string name = import(sail, 0); const Mesh4D* rest = GetMesh(name); const ModelRig* rig = Models::Rig(name); Check(rest && rig, "parts without a skin move too"); if (rest && rig) { Scene s; auto* o = Models::Place(s, name, nullptr, false); auto* a = o->Get<Animator>(); a->Show("Turn", true, 1); PoseModels(s); float worst = 0; for (size_t i = 0; i < rest->verts.size(); i++) if (rig->stations[rig->verts[i].station].s > 0.999f) { const Vec4 p = rest->verts[i].p * 4; const Vec4 e(-(p.y + 2) / 4, (p.x - 2) / 4, p.z / 4, rest->verts[i].p.w); worst = std::max(worst, Length(e - o->Get<MeshRenderer>()->posed->verts[i].p)); } Check(worst < 2e-3f, "a rigid part turns around its own middle", worst, 0); }
      Models::Forget(); Check(Models::Find(name) && Models::Find(name)->Moves() && Models::Find(name)->skeleton.clips[0].tracks.size() == 1, "animations survive saving"); std::string text; ReadTextFile(Models::PathOf(name), text); auto bad = text; const size_t at = bad.find("\"weightJoints\""); bad.replace(bad.find_first_of("0123456789", at), 1, "7"); WriteTextFile(root + "/assets/models/wrong.model4d", bad); Check(!GetMesh("wrong"), "weights of missing bones are refused"); }

    // Keyframes.
    AnimationClip c; c.length = 2; AnimationClip::Track t; t.component = "Transform"; t.field = "Position"; t.count = 4; auto key = [](float at, Vec4 v, int ease) { AnimationClip::Key k; k.t = at; memcpy(k.v, &v, 16); k.ease = ease; return k; };
    t.keys = { key(0, { 0, 0, 0, 0 }, AnimationClip::Smooth), key(1, { 1, 2, 0, 4 }, AnimationClip::Linear), key(1.5f, { 3, 2, 0, 0 }, AnimationClip::Step), key(2, { 5, 5, 5, 5 }, AnimationClip::Smooth) }; float v[6], high = 0, previous = -1; bool rising = true;
    for (int i = 0; i <= 100; i++) { AnimationClip::Sample(t, i / 100.0f, v); high = std::max(high, v[1]); rising &= v[0] >= previous - 1e-6f; previous = v[0]; } Check(high <= 2.0001f && rising, "smooth curves never go past a key", high, 2); AnimationClip::Sample(t, 1.25f, v); Near(v[0], 2, 1e-5, "straight between linear keys"); Near(v[3], 2, 1e-5, "also along W"); AnimationClip::Sample(t, 1.99f, v); Near(v[0], 3, 0, "steps hold"); AnimationClip::Sample(t, 9, v); Near(v[0], 5, 0, "the last key stays"); AnimationClip::Sample(t, -1, v); Near(v[0], 0, 0, "the first key counts before it");
    c.tracks.push_back(t); AnimationClip::Track turn; turn.component = "Transform"; turn.field = "Rotation"; turn.count = 6; { AnimationClip::Key a, b; b.t = 2; b.v[XW] = 720; a.ease = AnimationClip::Linear; turn.keys = { a, b }; } c.tracks.push_back(turn);
    AnimationClip::Track color; color.object = "Lamp/Bulb"; color.component = "MeshRenderer"; color.field = "Color"; color.count = 4; color.keys = { key(0, { 0, 0, 0, 1 }, AnimationClip::Linear), key(2, { 1, 0, 0, 1 }, AnimationClip::Linear) }; c.tracks.push_back(color);
    Check(Animations::Create("Tour", c) && !Animations::Create("Tour", c) && !Animations::Create("../Tour", c), "clips are files with safe names"); auto* found = Animations::Find("Tour"); Check(found && found->tracks.size() == 3 && found->Save() == c.Save(), "clips survive saving"); for (const char* text : { "{}", "[", "{\"format\":\"4DSpace animation\",\"length\":-1}", "{\"format\":\"4DSpace animation\",\"tracks\":[{\"keys\":[{\"time\":0,\"value\":[1,2,3,4,5,6,7]}]}]}" }) { AnimationClip x; std::string e; Check(!x.Load(text, e) && !e.empty(), "damaged clips are refused"); }
    {
        Scene s; auto* o = s.Create("Ship"); auto* bulb = s.Create("Bulb", s.Create("Lamp", o)); auto* look = bulb->Add<MeshRenderer>(); Surface red; red.color = { 1, 1, 1, 1 }; Materials::Create("Shared", red); look->material = "Shared"; auto* a = o->Add<Animator>(); a->objectClip = "Tour"; a->loop = Animator::Once;
        auto run = [&](float seconds) { for (int i = 0, k = (int)std::lround(seconds * 100); i < k; i++) s.Update(0.01f); }; run(1.25f); Near(o->transform.position.x, 2, 0.05, "an object follows its clip"); Near(o->transform.position.w, 2, 0.1, "into the fourth dimension"); AnimatedField f; Check(GetField(*bulb, "MeshRenderer", "Color", f) && std::fabs(f.v[0] - 0.625f) < 0.01f, "a child changes its color", f.v[0], 0.625); Near(Materials::Find("Shared")->color.x, 1, 0, "the shared material stays"); Check(look->material.empty(), "the child got its own look");
        const float w = o->transform.rotation[3][0]; Near(w, std::sin(450 * kDeg), 0.05, "turns can go around more than once"); run(1); Check(!a->Playing(), "a clip that plays once ends"); Near(o->transform.position.y, 5, 1e-4, "and stays at its end");
        std::string e; Animator::Options opt; opt.loop = Animator::Loop; opt.restart = true; opt.fade = 0; a->Play("Tour", opt, e); run(3); Near(o->transform.position.x, 1, 0.05, "loops begin again"); opt.loop = Animator::PingPong; a->Play("Tour", opt, e); run(2.75f); Near(o->transform.position.x, 2, 0.08, "ping-pong comes back"); opt.speed = -1; opt.loop = Animator::Once; a->Play("Tour", opt, e); run(0.75f); Near(o->transform.position.x, 2, 0.08, "backwards"); Check(!a->Play("Nothing", opt, e) && e.find("Nothing") != std::string::npos, "unknown clips are named");
        AnimationClip still; still.length = 1; auto away = t; away.keys = { key(0, { 100, 0, 0, 0 }, 0) }; still.tracks = { away }; Animations::Create("Away", still); o->transform.position = {}; a->Stop(); a->object = {}; opt = {}; opt.fade = 1; a->Play("Away", opt, e); run(0.5f); Near(o->transform.position.x, 50, 1.5, "clips fade in"); a->Play("Tour", opt, e); const float x = o->transform.position.x; s.Update(0.01f); Near(o->transform.position.x, x + 1, 2, "changing the clip while fading does not jump"); run(1.2f); Check(o->transform.position.x < 5, "and the new clip takes over", o->transform.position.x, 5);
        a->object = {}; a->relative = true; o->transform.position = { 10, 0, 0, 1 }; opt.fade = 0; a->Play("Tour", opt, e); run(1); Near(o->transform.position.x, 11, 0.05, "relative clips start where the object is"); Near(o->transform.position.w, 5, 0.1, "relative along W");
        auto fields = FieldsOf(*bulb); auto has = [&](const char* k, const char* q) { for (auto& f2 : fields) if (f2.component == k && f2.name == q) return true; return false; }; Check(has("Transform", "Rotation") && has("MeshRenderer", "Color") && has("MeshRenderer", "Enabled") && !has("MeshRenderer", "Mesh"), "the list of fields");
        const float three[] = { 0.5f, 0, 0 }; Check(!SetField(*bulb, "MeshRenderer", "Color", three, 3) && !SetField(*bulb, "MeshRenderer", "Nope", three, 1), "wrong fields are refused");
        AssetReferences refs = s.References(); Check(refs.animations.size() == 1 && refs.animations[0] == "Tour", "a scene knows the clips it needs");
    }
    {   // Scripts, with both kinds of clips.
        fs::create_directories(fs::u8path(root + "/assets/scripts")); WriteTextFile(root + "/assets/scripts/Act.lua", "function start()\n  self:play(\"Bend\", { loop = false, speed = 2 })\n  self:play(\"Tour\", { loop = \"pingpong\", fade = 0 })\n  game.count = #self:animations()\nend\nfunction on_animation_end(clip)\n  game[\"ended_\" .. clip] = scene.time()\n  if clip == \"Bend\" then self:play(\"Jump\", 0.2) end\nend\nfunction update(dt)\n  if scene.time() > 1 then self:stop_animation(\"Tour\") end\n  game.playing = self:is_playing(\"Jump\") and 1 or 0\nend\n");
        Scene s; auto* o = Models::Place(s, "arm", nullptr, false); o->Get<Animator>()->playOnStart = false; o->Add<LuaScript>()->script = "Act.lua"; for (int i = 0; i < 150; i++) s.Update(0.01f); auto g = [&](const char* k) { auto i = s.globals.find(k); return i == s.globals.end() ? -1.0f : i->second; };
        Near(g("ended_Bend"), 0.5, 0.03, "scripts hear when a clip ends"); Near(g("playing"), 1, 0, "and start the next one"); Near(g("count"), 5, 0, "scripts can list clips"); Near(o->transform.position.x, 1, 0.05, "scripts stop clips"); Check(o->Get<MeshRenderer>()->posed != nullptr, "the model moves with the script");
    }
    { Scene s; for (int i = 0; i < 10; i++) Models::Place(s, "arm", nullptr, false)->transform.position.x = (float)i; auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 100; i++) s.Update(0.01f); printf("      ten moving models: %.2f ms per frame\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 100); }
    Assets::SetRoot(before); std::error_code ec; fs::remove_all(fs::u8path(root), ec);
}

// ---------------------------------------------------------------- sounds
// Objects that are seen at full size within a range of W: their picture, their collisions, saving and scripts.
static void TestWhole() {
    Camera4 cam; auto seen = [&](Scene& s, float w) { cam.pos = { 0, 0, -5, w }; auto items = RenderData::Collect(s, &cam); return items[0].world.t.w - w; };   // 0: cut through the middle
    { Scene s; auto* o = s.Create("o"); o->transform.position = { 0, 0, 0, 3 }; o->Add<MeshRenderer>()->mesh = "Hypersphere";
      Near(seen(s, 0), 3, 1e-5, "without the setting an object stays at its W"); o->whole = true; o->wholeFrom = -4; o->wholeTo = 2;
      Near(seen(s, -1), 0, 1e-5, "seen whole at the start of its range"); Near(seen(s, 1.7f), 0, 1e-5, "and inside it"); Near(seen(s, 5), 0, 1e-5, "and at its end"); Near(seen(s, 5.25f), -0.25, 1e-5, "outside it shrinks from the edge"); Near(seen(s, -1.5f), 0.5, 1e-5, "on both sides");
      auto* k = s.Create("k", o); k->transform.position = { 1, 0, 0, 0.2f }; Near(k->WholeShift(1.7f), -1.3, 1e-5, "objects below move along with it");
      Scene t; std::string e; Json j; Json::Parse(s.Save().Dump(), j, e); t.Load(j); auto* q = t.Find("o"); Check(q->whole && q->wholeFrom == -4 && q->wholeTo == 2 && !t.Find("k")->whole, "the setting is saved"); }
    for (const char* mesh : { "Tesseract", "Hypersphere", "120-Cell", "Spheritorus" }) for (float w : { 0.0f, 3.0f, 6.0f }) for (int on = 0; on < 2; on++) {
        Scene s; auto* o = s.Create("wall"); o->Add<MeshRenderer>()->mesh = mesh; o->Add<Collider>()->shape = Collider::For(mesh); o->transform.scale = { 2, 2, 2, 2 }; o->whole = on; o->wholeFrom = -4; o->wholeTo = 4;
        RayHit at0, hit; const bool first = Raycast(s, { 0.7f, 0, -5, 0 }, { 0, 0, 1, 0 }, 20, at0), got = Raycast(s, { 0.7f, 0, -5, w }, { 0, 0, 1, 0 }, 20, hit); const bool want4 = first && (w == 0 || (on && w <= 4));
        Check(got == want4 && (!got || std::fabs(got ? hit.distance - at0.distance : 0) < 1e-3f), (std::string("a ray meets what is seen: ") + mesh + (on ? ", whole" : "")).c_str(), got, want4);
        Check(!OverlapSphere(s, { at0.point.x, at0.point.y, at0.point.z, w }, 0.05f).empty() == want4, "and so does an overlap test", w, w);
    }
    for (int on = 0; on < 2; on++) {       // a player walks against a crate that is 3 away along W, and another falls onto it
        Scene s; Physics4D p; auto* f = s.Create("floor"); f->transform.position = { 0, -0.5f, 0, 0 }; f->transform.scale = { 40, 1, 40, 40 }; f->Add<Collider>();
        auto* c = s.Create("crate"); c->transform.position = { 0, 0.5f, 0, 0 }; c->Add<MeshRenderer>()->mesh = "Tesseract"; c->Add<Collider>(); c->Add<Rigidbody>()->mass = 1000; c->whole = on; c->wholeFrom = -5; c->wholeTo = 5;
        auto* b = s.Create("ball"); b->transform.position = { 0, 0.5f, -3, 3 }; b->Add<Collider>()->shape = Collider::Hypersphere; b->Add<Rigidbody>()->freezeRotation = true; auto* d = s.Create("drop"); d->transform.position = { 0, 3, 0, -2 }; d->Add<Collider>()->shape = Collider::Hypersphere; d->Add<Rigidbody>()->freezeRotation = true;
        for (int i = 0; i < 240; i++) { b->Get<Rigidbody>()->velocity.z = 2; p.Update(s, 1 / 60.0f); }
        const float r = b->Get<Collider>()->radius;
        if (on) { Near(b->transform.position.z, -0.5f - r, 0.05, "the player is stopped by a whole crate"); Near(d->transform.position.y, 1 + d->Get<Collider>()->radius, 0.05, "something lands on it"); }
        else { Check(b->transform.position.z > 2, "without it the player walks past", b->transform.position.z, 5); Near(d->transform.position.y, d->Get<Collider>()->radius, 0.05, "and things fall past it"); }
        Near(Length(c->World().t - Vec4(0, 0.5f, 0, 0)), 0, 0.03, "the crate rests where it was"); Near(b->transform.position.w, 3, 0.02, "and nobody is pushed along W");
    }
    {   // a whole crate stands on a floor of normal size, a pile of them stays up, and it falls past a floor that it does not reach
        Scene s; Physics4D p; auto* f = s.Create("floor"); f->transform.position = { 0, -0.5f, 0, 0 }; f->transform.scale = { 40, 1, 40, 4 }; f->Add<Collider>(); GameObject* c[4];
        for (int i = 0; i < 4; i++) { c[i] = s.Create("c"); c[i]->transform.position = { 0, i < 3 ? 0.5f + i * 1.01f : 0.6f, i < 3 ? 0.0f : 6.0f, i < 3 ? 0.4f * i : 12.0f }; c[i]->Add<MeshRenderer>()->mesh = "Tesseract"; c[i]->Add<Collider>(); c[i]->Add<Rigidbody>(); c[i]->whole = true; c[i]->wholeFrom = -3; c[i]->wholeTo = 3; }
        for (int i = 0; i < 300; i++) p.Update(s, 1 / 60.0f);
        Near(c[2]->transform.position.y, 2.5, 0.06, "a pile of whole crates stays up"); Check(c[3]->transform.position.y < -5, "one outside its reach falls", c[3]->transform.position.y, -5);
    }
}
static void TestResults() {
    namespace fs = std::filesystem; const fs::path dir = fs::temp_directory_path() / ("4dspace_results_" + std::to_string(GetCurrentProcessId())); std::error_code ec; fs::remove_all(dir, ec); const std::string base = dir.generic_u8string(); fs::create_directories(dir / "scripts", ec);
    WriteTextFile(base + "/scripts/R.lua", "function start()\n local a = results.new(\"Test.csv\")\n local b = results.new(\"Test.csv\")\n game.differ = a ~= b and 1 or 0\n results.add(a, \"x,y\") results.add(a, \"1,2\") game.ok = results.add(\"\u00e9t\u00e9.txt\", \"hello\") and 1 or 0\n"
        " local bad = 0\n for _, n in ipairs({ \"../a.csv\", \"b/c.csv\", \"C:\\\\d.csv\", \"e.exe\", \".csv\", \"f\", \"g.csv:h.txt\" }) do if not pcall(results.add, n, \"x\") then bad = bad + 1 end end\n game.bad = bad\nend\n");
    const std::string before = Assets::Root(); Assets::SetRoot(base); Results::SetFolder(base + "/Results");
    { Scene s; s.Create("o")->Add<LuaScript>()->script = "R.lua"; s.Update(1 / 60.0f);
      Check(s.globals["differ"] == 1, "two new result files have different names", s.globals["differ"], 1); Check(s.globals["ok"] == 1, "a result file can have accents", s.globals["ok"], 1); Check(s.globals["bad"] == 7, "result files cannot leave their folder", s.globals["bad"], 7); }
    int files = 0; std::string text; for (auto& e : fs::directory_iterator(dir / "Results", ec)) { files++; if (e.path().extension() == ".csv") ReadTextFile(e.path().u8string(), text); }
    Check(files == 2 && text == "x,y\n1,2\n", "the lines are in the file", files, 2);
    WriteTextFile(base + "/wall", "a file where the folder should be"); std::string e; Results::SetFolder(base + "/wall", base + "/other"); const bool moved = Results::Add("a.txt", "x", e); Check(moved && fs::exists(dir / "other" / "a.txt", ec), "results go to the second folder when the first cannot be used", moved, 1);
    Results::SetFolder(base + "/wall"); const bool wrote = Results::Add("a.txt", "x", e); Check(!wrote && !e.empty(), "a failure is reported", wrote, 0);
    Results::SetFolder(""); Assets::SetRoot(before); fs::remove_all(dir, ec);
}
static void TestSounds() {
    namespace fs = std::filesystem; const std::string before = Assets::Root(), root = (fs::temp_directory_path() / ("4dspace_sound_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).generic_u8string(); fs::create_directories(fs::u8path(root + "/sounds/Set")); fs::create_directories(fs::u8path(root + "/scripts"));
    auto tone = [](float hz, float seconds, int rate, int ch, float level = 0.5f) { SoundClip c; c.rate = rate; c.channels = ch; for (int i = 0; i < (int)(seconds * rate); i++) for (int q = 0; q < ch; q++) c.data.push_back((int16_t)std::lround(level * 32767 * std::sin(2 * kPi * hz * (q ? 1.5f : 1) * i / rate))); return c; };
    auto noise = [](const SoundClip& a, const SoundClip& b) { double s = 0, e = 0; for (size_t i = 0; i < std::min(a.data.size(), b.data.size()); i++) { s += (double)a.data[i] * a.data[i]; const double d = a.data[i] - b.data[i]; e += d * d; } return 10 * std::log10(s / std::max(e, 1.0)); };
    std::string e; SoundClip back;
    for (int ch = 1; ch <= 2; ch++) {
        const SoundClip a = tone(440, 1.2345f, 44100, ch); Check(Sounds::ReadWav(Sounds::WriteWav(a, false), back, e) && back.data == a.data && back.rate == 44100 && back.channels == ch, "WAV files survive saving");
        const std::string packed = Sounds::WriteWav(a, true); Check(Sounds::ReadWav(packed, back, e) && back.data.size() == a.data.size() && back.channels == ch, "compressed files keep their length"); const double db = noise(a, back); Check(db > 35, "compressed files sound the same", db, 35); Check(packed.size() < a.data.size() * 2 / 3.7, "they are a quarter of the size");
    }
    auto wav = [](int kind, int ch, int bits, const std::string& data, bool extensible) { std::string r; auto u = [&](uint32_t v, int n) { for (int i = 0; i < n; i++) r += (char)(v >> (8 * i)); }; r = "RIFF"; u(0, 4); r += "WAVEfmt "; u(extensible ? 40 : 16, 4); u(extensible ? 0xFFFE : kind, 2); u(ch, 2); u(8000, 4); u(8000 * ch * bits / 8, 4); u(ch * bits / 8, 2); u(bits, 2); if (extensible) { u(22, 2); u(bits, 2); u(0, 4); u(kind, 2); r += std::string(14, 'x'); } r += "LIST"; u(3, 4); r += "abc"; r += '\0'; r += "data"; u((uint32_t)data.size(), 4); return r + data; };
    for (int k = 0; k < 6; k++) {
        const int bits[] = { 8, 16, 24, 32, 32, 64 }, n = bits[k] / 8; const bool real = k > 3; std::string d; const double values[] = { 0, 0.5, -0.5, 0.25 };
        for (double v : values) { char b[8] = {}; if (real) { float f = (float)v; if (n == 4) memcpy(b, &f, 4); else memcpy(b, &v, 8); } else { int64_t i = (int64_t)(v * (double)(1ll << (bits[k] - 1))) + (n == 1 ? 128 : 0); memcpy(b, &i, 8); } d.append(b, n); }
        Check(Sounds::ReadWav(wav(real ? 3 : 1, 1, bits[k], d, k % 2 == 1), back, e) && back.data.size() == 4 && std::abs(back.data[1] - 16384) < 2 && std::abs(back.data[2] + 16384) < 2 && std::abs(back.data[3] - 8192) < 2, "all usual kinds of WAV can be read");
    }
    { std::string six; for (int f = 0; f < 10; f++) for (int q = 0; q < 6; q++) { const int16_t v = q == 0 ? 15000 : q == 3 ? 30000 : 0; six.append((const char*)&v, 2); } Check(Sounds::ReadWav(wav(1, 6, 16, six, true), back, e) && back.channels == 2 && back.data.size() == 20 && std::abs(back.data[0] - 10000) < 2 && back.data[1] == 0, "surround sound becomes stereo"); }
    { std::mt19937 rnd(7); const std::string good[2] = { Sounds::WriteWav(tone(300, 0.1f, 22050, 2), true), Sounds::WriteWav(tone(300, 0.1f, 22050, 1), false) }; int read = 0; for (int i = 0; i < 20000; i++) { std::string b = good[i & 1]; if (i % 3 == 0) b.resize(rnd() % b.size()); for (int j = 0; j < 4; j++) if (!b.empty()) b[rnd() % std::min<size_t>(b.size(), 80)] = (char)rnd(); if (Sounds::ReadWav(b, back, e)) { read++; Check(back.channels >= 1 && back.channels <= 2 && back.data.size() % back.channels == 0 && back.data.size() < 1000000, "damaged files give usable sound or none"); } } Check(read > 100, "the damaged files were worth trying"); }

    // Hearing in four dimensions.
    Audio::Listener l; SoundParams p; auto hear = [&](Vec4 at) { p.position = at; return Audio::Hear(l, p); }; p.position = { 50, 0, 0, 0 }; auto h = Audio::Hear(l, p); Check(h.left == 1 && h.right == 1 && h.muffled == 0, "sounds outside the world are the same everywhere"); p.spatial = true; p.nearDistance = 2; p.farDistance = 42;
    h = hear({ 0, 0, 1, 0 }); Near(h.left, 1, 1e-4, "near sounds are at full volume"); Near(h.right, 1, 1e-4, "ahead is in the middle"); h = hear({ 10, 0, 0, 0 }); Check(h.right > h.left * 5, "right is right"); const auto right = h; h = hear({ -10, 0, 0, 0 }); Near(h.left, right.right, 1e-4, "left mirrors right");
    h = hear({ 0, 0, 0, 10 }); const auto ahead = hear({ 0, 0, 10, 0 }); Near(h.left, ahead.left, 1e-4, "distance along W counts like any other"); Near(h.left, h.right, 1e-4, "W has no side"); Check(h.muffled > 0.8f && ahead.muffled == 0, "but it muffles"); Near(ahead.left, 0.2 * 0.8, 1e-4, "volume over distance"); Near(hear({ 0, 42, 0, 0 }).left, 0, 1e-6, "silent at the far distance"); Near(hear({ 3, 4, 12, 84 }).left, 0, 1e-6, "and beyond");
    float last = 2; bool falls = true; for (int i = 0; i < 500; i++) { const float g = hear(Vec4(0, 0, 0.6f, 0.8f) * (i * 0.1f)).left; falls &= g <= last + 1e-6f; last = g; } Check(falls, "volume never rises with distance"); l.basis = RotatePlane(XW, 90 * kDeg); h = hear({ 0, 0, 0, 10 }); Check(h.muffled < 0.01f && std::max(h.left, h.right) > 5 * std::min(h.left, h.right), "turning into W puts W at one side"); l = {};

    // The mixer.
    std::vector<float> out; auto mix = [&](float seconds, int step = 480) { out.assign((size_t)(seconds * Sounds::kRate) * 2, 0); for (size_t i = 0; i < out.size() / 2; i += step) Audio::Mix(out.data() + i * 2, (int)std::min<size_t>(step, out.size() / 2 - i)); }; auto peak = [&](size_t from = 0) { float m = 0; for (size_t i = from * 2; i < out.size(); i++) m = std::max(m, std::fabs(out[i])); return m; };
    auto jump = [&] { float m = 0; for (size_t i = 2; i < out.size(); i++) m = std::max(m, std::fabs(out[i] - out[i - 2])); return m; }; auto pitch = [&] { int n = 0; for (size_t i = 2; i < out.size(); i += 2) n += out[i - 2] < 0 && out[i] >= 0; return n / (out.size() / 2.0 / Sounds::kRate); }; auto share = [](SoundClip c) { return std::make_shared<const SoundClip>(std::move(c)); };
    Audio::StopAll(); mix(0.1f); mix(0.1f); Check(peak() == 0, "silence without sounds"); SoundParams plain; const auto a440 = share(tone(440, 1, 44100, 1)); uint64_t id = Audio::Play(a440, plain); mix(0.5f); Near(peak(), 0.5, 0.005, "sounds keep their level"); Near(pitch(), 440, 3, "and their pitch at another sample rate"); Near(Audio::Position(id), 0.5, 1e-3, "time runs"); mix(0.6f); Check(!Audio::Playing(id) && peak(24500) == 0, "a sound ends");
    { double err = 0; Audio::Play(a440, plain); mix(0.4f, 333); for (size_t i = 200; i < out.size() / 2; i++) { const double d = out[i * 2] - 0.5 * std::sin(2 * 3.14159265358979 * 440 * i / 48000.0); err = std::max(err, std::fabs(d)); } Check(err < 0.002, "changing the sample rate adds no noise", err, 0.002); Audio::StopAll(); mix(0.1f); }
    plain.pitch = 2; plain.loop = true; id = Audio::Play(share(tone(441, 1, 44100, 1)), plain); mix(3); Near(pitch(), 882, 2, "double speed is an octave up"); Check(jump() < 0.5f * 2 * kPi * 882 / 48000 * 1.03f, "loops have no seam", jump(), 0); Audio::Stop(id, 0.05f); Check(!Audio::Playing(id), "stopped at once for the game"); mix(0.2f); Check(jump() < 0.07f && peak(4000) == 0, "but faded out for the ear", jump(), 0.07);
    plain = {}; plain.loop = true; Scene owner; id = Audio::Play(a440, plain, &owner); const uint64_t free = Audio::Play(a440, plain); mix(0.1f); Audio::SetPaused(true); mix(0.1f); const float held = Audio::Position(id), going = Audio::Position(free); mix(0.3f); Check(Audio::Position(id) == held && Audio::Position(free) > going + 0.25f, "pausing holds the game's sounds only"); Audio::SetPaused(false); mix(0.1f); Check(Audio::Position(id) > held, "and lets them go on"); Audio::StopAll(); mix(0.1f);
    for (int i = 0; i < 40; i++) Audio::Play(a440, plain); mix(0.5f); Check(peak() <= 0.9501f, "many sounds do not distort", peak(), 0.95); Audio::StopAll(); mix(0.1f); mix(1); { plain.volume = 0.001f; for (int i = 0; i < 200; i++) Audio::Play(a440, plain); plain.volume = 1; id = Audio::Play(a440, plain); mix(1); Check(peak() > 0.45f, "the loudest are always heard"); for (int i = 0; i < 400; i++) Audio::Play(a440, plain); Check(Audio::Voices(nullptr).size() <= 256, "there is a limit"); Audio::StopAll(); mix(0.1f); }
    { SoundParams s; s.spatial = true; s.loop = true; s.muffling = 1; const auto high = share(tone(6000, 1, 48000, 1)), low = share(tone(150, 1, 48000, 1)); auto level = [&](const std::shared_ptr<const SoundClip>& c, float w) { s.position = { 0, 0, 0, w }; Audio::SetListener({}); const uint64_t v = Audio::Play(c, s); mix(0.3f); const float r = peak(9600); Audio::Stop(v); mix(0.05f); return r / 0.5f / Audio::Hear({}, s).left; }; Check(level(high, 6) < 0.06f && level(low, 6) > 0.9f, "along W only the low tones stay"); Check(level(high, 0) > 0.95f, "in the slice all of them", level(high, 0), 0.95);
      s.position = { 5, 0, 0, 0 }; const uint64_t v = Audio::Play(low, s); mix(0.2f); s.position = { -5, 0, 0, 0 }; Audio::Set(v, s); mix(0.2f); Check(jump() < 0.03f, "moving sounds do not click", jump(), 0.03); Audio::StopAll(); mix(0.1f); }
    { plain = {}; plain.loop = true; std::vector<uint64_t> v; for (int i = 0; i < 48; i++) v.push_back(Audio::Play(share(tone(100.0f + i, 1, 44100, 2, 0.01f)), plain)); auto t0 = std::chrono::steady_clock::now(); mix(2); const double cost = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 2; printf("      48 stereo sounds use %.1f%% of one processor core\n", cost * 100); Check(cost < 0.5, "mixing is fast enough", cost, 0.5); Audio::StopAll(); mix(0.1f); }

    // In a scene.
    Assets::SetRoot(root); WriteTextFile(root + "/sounds/Bell.wav", Sounds::WriteWav(tone(500, 0.5f, 44100, 1), false)); WriteTextFile(root + "/sounds/Set/Hum.wav", Sounds::WriteWav(tone(200, 0.5f, 22050, 2), true)); WriteTextFile(root + "/sounds/Bad.wav", "RIFFnonsense");
    const auto names = Sounds::List(); Check(names.size() == 3 && Sounds::Find("Bell") && Sounds::Find("Set/Hum") && !Sounds::Find("Bad") && !Sounds::Find("Nope") && !Sounds::Find("../sounds/Bell"), "sounds are found by name");
    {
        Scene s; auto* cam = s.Create("Camera"); cam->Add<Camera>(); auto* o = s.Create("Radio"); auto* a = o->Add<AudioSource>(); a->sound = "Set/Hum"; a->loop = true; o->transform.position = { 4, 0, 0, 0 }; auto run = [&](float t) { std::vector<float> all; for (int i = 0, n = (int)std::lround(t * 60); i < n; i++) { s.Update(1 / 60.0f); mix(1 / 60.0f, 800); all.insert(all.end(), out.begin(), out.end()); } out = all; };
        run(1); auto side = [&](int q) { float m = 0; for (size_t i = out.size() / 2 + (out.size() / 2 & 1) + q; i < out.size(); i += 2) m = std::max(m, std::fabs(out[i])); return m; }; Check(a->voice && Audio::Playing(a->voice) && side(1) > side(0) * 1.5f, "an AudioSource plays where it is"); cam->transform.rotation = RotatePlane(XZ, 180 * kDeg); run(0.5f); Check(side(0) > side(1) * 1.5f, "the camera is the listener"); o->transform.position = { 0, 0, 0, 100 }; run(0.5f); Check(side(0) < 1e-3f, "far along W it cannot be heard"); o->transform.position = {}; a->volume = 0.5f; run(0.5f); Near(side(0), 0.25 * 0.9526, 0.005, "its fields can change while it plays");
        const AssetReferences refs = s.References(); Check(refs.sounds.size() == 1 && refs.sounds[0] == "Set/Hum", "a scene knows its sounds"); o->active = false; run(0.2f); Check(!Audio::Playing(a->voice), "loops end with their object"); auto* once = s.Create("Gem"); auto* b = once->Add<AudioSource>(); b->sound = "Bell"; run(0.1f); const uint64_t ring = b->voice; Check(Audio::Playing(ring), "a sound at the start"); s.Destroy(*once); run(0.1f); Check(Audio::Playing(ring), "short sounds outlive their object"); run(0.5f); Check(!Audio::Playing(ring), "and end by themselves");
        auto* ball = s.Create("Ball"); auto* c = ball->Add<AudioSource>(); c->sound = "Bell"; c->playOnStart = false; c->playOnCollision = true; run(0.1f); Check(!c->voice, "silent until it hits something"); c->OnCollision(s, *cam); const uint64_t hit = c->voice; Check(Audio::Playing(hit), "a collision plays it"); c->OnCollision(s, *cam); Check(c->voice == hit, "not twice at the same moment"); o->active = true; a->Play(s); run(0.1f); cam->transform.rotation = {}; const Json saved = s.Save(); Scene t; t.Load(saved); { const std::string x = t.Save().Dump(), y = saved.Dump(); size_t i = 0; while (i < x.size() && i < y.size() && x[i] == y[i]) i++; if (x != y) printf("      %s\n      %s\n", x.substr(i > 60 ? i - 60 : 0, 100).c_str(), y.substr(i > 60 ? i - 60 : 0, 100).c_str()); } Check(t.Save().Dump() == saved.Dump() && t.Find("Radio")->Get<AudioSource>()->loop, "AudioSource survives saving"); const uint64_t old = a->voice; s.SwitchTo(saved); Check(!Audio::Playing(old), "loops end with their scene"); Audio::StopAll();
    }
    {
        WriteTextFile(root + "/scripts/Dj.lua", "local music\nfunction start()\n  music = sound.play(\"Set/Hum\", { loop = true, volume = 0.5 })\n  self:play_sound(\"Bell\", { volume = 0.1 })\n  sound.play(\"Bell\", { at = vec4(3, 0, 0, 0), pitch = 2, near = 1, far = 9, muffling = 0.5, fade = 0.01 })\n  sound.play(\"Bell\", { at = self })\n  game.count = #sound.list()\n  game.wrong = pcall(sound.play, \"Nope\") and 1 or 0\n  game.option = pcall(sound.play, \"Bell\", { loud = 1 }) and 1 or 0\n  after(0.2, function() music.volume = 0.25; music.pitch = 1.5; game.volume = music.volume; game.time = music.time; game.plays = music:is_playing() and 1 or 0; sound.volume(0.5) end)\n  after(0.4, function() music:stop(); game.plays_after = music:is_playing() and 1 or 0; self:play_sound(); self:set(\"AudioSource\", \"Volume\", 0.3) end)\n  after(0.6, function() game.source = 1; self:stop_sound(); game.master = sound.volume() end)\nend\n");
        Scene s; s.Create("Camera")->Add<Camera>(); auto* o = s.Create("Dj"); auto* a = o->Add<AudioSource>(); a->sound = "Bell"; a->playOnStart = false; auto* script = o->Add<LuaScript>(); script->script = "Dj.lua"; size_t early = 0, late = 9; bool own = false; for (int i = 0; i < 48; i++) { s.Update(1 / 60.0f); if (i == 1) early = Audio::Voices(&s).size(); if (i == 30) own = Audio::Playing(a->voice) && a->volume == 0.3f; mix(1 / 60.0f, 800); } late = Audio::Voices(&s).size();
        auto g = [&](const char* k) { auto i = s.globals.find(k); return i == s.globals.end() ? -1.0f : i->second; }; Check(!script->failed, "the script has no error"); Check(early == 4, "scripts play sounds", (double)early, 4); Near(g("count"), 3, 0, "scripts list sounds"); Near(g("wrong"), 0, 0, "unknown sounds are errors"); Near(g("option"), 0, 0, "unknown options are errors"); Near(g("volume"), 0.25, 0, "a playing sound can be changed"); Near(g("time"), 0.2, 0.05, "scripts see the time"); Near(g("plays"), 1, 0, "is_playing"); Near(g("plays_after"), 0, 0, "stop"); Check(own, "scripts start an AudioSource"); Near(g("master"), 0.5, 0, "the volume of everything"); Check(late == 0, "stop_sound", (double)late, 0); Audio::StopAll(); Near(Audio::Volume(), 1, 0, "a new game has the usual volume");
    }
    Assets::SetRoot(before); std::error_code ec; fs::remove_all(fs::u8path(root), ec);
}
static void TestSoundDevice() {     // opens the real output and lets it run in silence
    Audio::SetVolume(0); SoundClip c; c.data.assign(48000, 8000); SoundParams p; p.loop = true; const uint64_t id = Audio::Play(std::make_shared<const SoundClip>(c), p); Audio::Open(); float at = 0, moved = 0; for (int i = 0; i < 40 && moved < 0.5f; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); Audio::Tick(0); const float now = Audio::Position(id); moved += now >= at ? now - at : now + 1 - at; at = now; }
    printf("      output: %s, %.2f seconds played\n", Audio::OutputState(), moved); Check(!strcmp(Audio::OutputState(), "playing") && moved >= 0.5f, "the sound device plays", moved, 0.5); Audio::Close(); Check(!strcmp(Audio::OutputState(), "off"), "and can be closed"); Audio::StopAll();
}

// ---------------------------------------------------------------- multiplayer
namespace {
struct Machine {
    Scene scene; Physics4D physics; std::function<Json(const std::string&)> file;
    void Load(const std::string& n) { scene.SwitchTo(file(n)); scene.file = n; physics.Reset(); }
    void Frame(float dt = 1 / 60.0f) { scene.Update(dt); physics.Update(scene, dt); if (!scene.nextScene.empty()) { const std::string n = std::move(scene.nextScene); scene.nextScene.clear(); Load(n); } }
    float Value(const char* k) { auto i = scene.globals.find(k); return i == scene.globals.end() ? -1 : i->second; }
};
}
static void TestNet(int part) {      // parts that can run at the same time
    namespace fs = std::filesystem;
    printf("Multiplayer\n"); { std::string h; int p = 7777; Check(NetLinks::AcceptKey("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", "the greeting answers as in the standard");
        Check(NetLinks::SplitAddress(" ws://192.168.1.5/ ", h, p) && h == "192.168.1.5" && p == 7777 && NetLinks::SplitAddress("pc:80", h, p) && h == "pc" && p == 80 && NetLinks::SplitAddress("[::1]:9", h, p) && h == "::1" && p == 9 && !NetLinks::SplitAddress("a b", h, p) && !NetLinks::SplitAddress("x:0", h, p) && !NetLinks::SplitAddress("x:99999", h, p) && !NetLinks::SplitAddress("", h, p) && !NetLinks::SplitAddress("a\r\nb", h, p), "addresses are understood"); }
    const std::string before = Assets::Root(), root = (fs::temp_directory_path() / ("4dspace_net_" + std::to_string(part) + "_" + std::to_string(GetCurrentProcessId()))).u8string(); std::error_code ec; fs::create_directories(fs::u8path(root + "/scripts"), ec); Assets::SetRoot(root);
    WriteTextFile(root + "/scripts/Talk.lua", R"(net.on("hello", function(from, v, t, o, n) game.from = from; game.x = v.x; game.t2 = t[2]; game.deep = t.a.b; game.crate = o and o.name == "Crate" and 1 or 0; game.isnil = n == nil and 1 or 0; game.count = (game.count or 0) + 1 end)
net.on("go", function(from, who) game.me = net.me(); if net.me() == who then net.send("hello", vec4(3, 0, 0, 0), { 1, 7, a = { b = 5 } }, scene.find("Crate"), nil) end end)
net.on("private", function() game.private = 1 end)
net.on_change("door", function(v) game.door = v and v or -2; game.changes = (game.changes or 0) + 1 end)
event("player_joined"):connect(function(id) game.joined = id end)
event("player_left"):connect(function(id) game.left = id end)
function update() game.mine = scene.find("Lift").mine and 1 or 0; game.host = net.is_host() and 1 or 0; game.players = #net.players() end)");
    auto file = [](const std::string& n) {
        Scene s; s.name = n; auto* floor = s.Create("Floor"); floor->transform.position = { 0, -0.5f, 0, 0 }; floor->transform.scale = { 60, 1, 60, 60 }; floor->Add<MeshRenderer>(); floor->Add<Collider>();
        auto* p = s.Create("Player"); p->transform.position = { 0, 0.5f, 0, 0 }; p->Add<FirstPersonController>()->wPerMove = {}; CompletePlayer(s, *p);
        auto* c = s.Create("Crate"); c->transform.position = { 0, 0.5f, 4, 0 }; c->Add<MeshRenderer>(); c->Add<Collider>(); c->Add<Rigidbody>(); c->Add<NetworkObject>();
        auto* l = s.Create("Lift"); l->transform.position = { 10, 1, 0, 0 }; l->Add<Rigidbody>()->kinematic = true; l->Add<Collider>(); auto* o = l->Add<Oscillator4D>(); o->offset = { 0, 3, 0, 0 }; o->period = 4; l->Add<NetworkObject>();
        auto* g = s.Create("Gem"); g->transform.position = { -8, 1, 0, 0 }; g->Add<NetworkObject>(); s.Create("Talk")->Add<LuaScript>()->script = "Talk.lua"; return s.Save();
    };
    auto wire = std::make_shared<NetLinks::Wire>(); std::vector<std::unique_ptr<Machine>> all; int late = 0; auto add = [&] { all.push_back(std::make_unique<Machine>()); all.back()->file = file; return all.back().get(); };
    auto run = [&](float seconds) { for (int i = 0; i < (int)(seconds * 60); i++) { wire->now += 1 / 60.0; for (auto& m : all) m->Frame(); (void)late; } };
    auto join = [&] { auto* m = add(); std::unique_ptr<NetLink> a, b; NetLinks::Pair(wire, a, b); all[0]->scene.net->Add(std::move(a)); m->scene.net = NetSession::Join(std::move(b), "Guest"); return m; };
    auto pos = [](Machine& m, const char* n) { auto* o = m.scene.Find(std::string(n)); return o ? o->World().t : Vec4(1e6f, 0, 0, 0); };
    if (part < 2) { const float delay = part ? 0.12f : 0;
        printf("  with a delay of %.0f ms\n", delay * 1000); all.clear(); wire->delay = delay; auto& a = *add(); a.Load("One"); a.scene.net = NetSession::Host("Ana"); run(0.5f); a.scene.net->Set(a.scene, "door", Json(4)); auto& b = *join(); run(1.5f);
        auto &na = *a.scene.net, &nb = *b.scene.net; Check(nb.state == NetSession::Running && nb.me == 2 && b.scene.name == "One" && na.players.size() == 2 && nb.players.size() == 2 && nb.players[0].name == "Ana", "a second player joins and loads the host's scene"); Check(a.Value("joined") == 2 && a.Value("host") == 1 && b.Value("host") == 0 && b.Value("players") == 2, "scripts know who is there");
        Check(b.Value("mine") == 0 && a.Value("mine") == 1, "the host moves what is in the scene"); Check(b.scene.net->Values().count("door") && b.scene.net->Values().at("door").num == 4, "who joins later gets the shared values");
        const Vec4 pa = pos(a, "Player"), pb = pos(b, "Player"); Check(Length(pa - pb) > 1.2f && pb.y > 0.3f, "two players start side by side", Length(pa - pb), 1.2); Check(Length(pos(a, "Player 2") - pb) < 0.02f && Length(pos(b, "Player 1") - pa) < 0.02f, "each sees the other where it is");
        double worst = 0; Vec4 v(0, 0, -3, 0); for (int i = 0; i < 60; i++) { b.scene.Find(std::string("Player"))->Get<Rigidbody>()->velocity = v; run(1 / 60.0f); if (i > 30) worst = std::max(worst, (double)Length(pos(a, "Player 2") - pos(b, "Player"))); } Check(worst < 3 * (0.12 + delay + 0.08), "it follows closely", worst, 3 * (0.2 + delay)); run(1); Check(Length(pos(a, "Player 2") - pos(b, "Player")) < 0.02f, "and arrives at the same place");
        { float jump = 0; Vec4 last = pos(b, "Lift"); double off = 0; for (int i = 0; i < 180; i++) { run(1 / 60.0f); const Vec4 q = pos(b, "Lift"); jump = std::max(jump, Length(q - last)); last = q; off = std::max(off, (double)Length(q - pos(a, "Lift"))); } Check(jump < 0.08f && jump > 0.02f, "moving platforms move smoothly", jump, 0.08); Check(off < 2.4 * (0.2 + delay) + 0.05, "and in step with the host", off, 2.4 * (0.2 + delay)); }
        // The second player pushes a crate that the host owned.
        auto* player = b.scene.Find(std::string("Player")); player->SetWorldPosition({ 0, 0.5f, 2, 0 }); player->Get<Rigidbody>()->velocity = {}; run(0.3f); for (int i = 0; i < 60; i++) { player->Get<Rigidbody>()->velocity.z = 4; run(1 / 60.0f); } run(1.2f);
        Check(pos(b, "Crate").z > 5 && nb.Mine(*b.scene.Find(std::string("Crate"))) && !na.Mine(*a.scene.Find(std::string("Crate"))), "a guest can push a crate", pos(b, "Crate").z, 5); Check(Length(pos(a, "Crate") - pos(b, "Crate")) < 0.02f, "it ends at the same place for both", Length(pos(a, "Crate") - pos(b, "Crate")), 0.02);
        // Three players; what happened before is the same for the third.
        auto& c = *join(); run(1.5f); Check(c.scene.net->me == 3 && na.players.size() == 3 && nb.players.size() == 3 && Length(pos(c, "Crate") - pos(a, "Crate")) < 0.02f && Length(pos(c, "Player 2") - pos(b, "Player")) < 0.02f && Length(pos(b, "Player 3") - pos(c, "Player")) < 0.02f, "a third player sees the same");
        Json who = Json::MakeArray(); who.arr.push_back(3); a.scene.net->Send(a.scene, "go", who); run(1); bool heard = true; for (auto& m : all) heard &= m->Value("from") == 3 && m->Value("x") == 3 && m->Value("t2") == 7 && m->Value("deep") == 5 && m->Value("crate") == 1 && m->Value("isnil") == 1 && m->Value("count") == 1; Check(heard, "messages with all kinds of values reach everyone once");
        nb.Send(b.scene, "private", Json::MakeArray(), 3); run(0.6f); Check(c.Value("private") == 1 && a.Value("private") < 0 && b.Value("private") < 0, "a message for one player reaches only that one");
        for (auto& m : all) m->scene.globals.erase("changes"); nb.Set(b.scene, "door", Json(9)); run(0.8f); bool same = true; for (auto& m : all) same &= m->Value("door") == 9 && m->Value("changes") == 1; Check(same, "a shared value changes once for everyone");
        // Things made and destroyed while playing.
        auto* ball = c.scene.Create("Ball"); ball->transform.position = { 5, 6, 5, 0 }; ball->Add<MeshRenderer>()->mesh = "Hypersphere"; ball->Add<Collider>()->shape = Collider::Hypersphere; ball->Add<Rigidbody>(); Net::Share(c.scene, *ball); run(2.5f);
        Check(Length(pos(a, "Ball") - pos(c, "Ball")) < 0.02f && Length(pos(b, "Ball") - pos(c, "Ball")) < 0.02f && pos(a, "Ball").y < 1, "a thing made by one player falls the same for all"); b.scene.Destroy(*b.scene.Find(std::string("Gem"))); run(0.8f); Check(!a.scene.Find(std::string("Gem")) && !c.scene.Find(std::string("Gem")), "what one player destroys is gone for all");
        auto& d = *join(); run(1.5f); Check(Length(pos(d, "Ball") - pos(c, "Ball")) < 0.02f && !d.scene.Find(std::string("Gem")), "also for someone who comes later"); d.scene.net->Leave(); run(0.8f); Check(na.players.size() == 3 && a.Value("left") == 4 && !b.scene.Find(std::string("Player 4")) && d.scene.net->state == NetSession::Ended, "leaving removes the player"); all.pop_back();
        c.scene.net->Leave(); run(0.8f); Check(a.scene.Find(std::string("Ball")) && na.Mine(*a.scene.Find(std::string("Ball"))), "the host takes over what a player leaves behind"); all.pop_back();
        b.scene.LoadScene("Two"); run(1.5f); Check(a.scene.name == "Two" && b.scene.name == "Two" && Length(pos(a, "Player 2") - pos(b, "Player")) < 0.02f && a.scene.Find(std::string("Gem")) && b.scene.Find(std::string("Gem")) && !b.scene.Find(std::string("Ball")), "when somebody goes to another scene, all go there");
        na.Leave(); run(0.8f); Check(nb.state == NetSession::Ended && !nb.error.empty() && !b.scene.Find(std::string("Player 1")), "the guests learn that the host left"); const float y = pos(b, "Lift").y; run(1); Check(std::fabs(pos(b, "Lift").y - y) > 0.1f, "and go on alone");
    }
    if (part == 2) {   // rubbish from the network: nothing crashes, and the game goes on
        all.clear(); wire->delay = 0; auto& a = *add(); a.Load("One"); a.scene.net = NetSession::Host("Ana"); run(0.2f); auto& b = *join(); run(1); std::mt19937 rnd(5); int dropped = 0;
        for (int round = 0; round < 60; round++) {
            std::unique_ptr<NetLink> x, y; NetLinks::Pair(wire, x, y); a.scene.net->Add(std::move(x)); if (round % 3) { std::string hello("\1", 1); auto n = [&](int v) { hello.append((char*)&v, 4); }; n(7); hello += "4DSpace"; n(NetSession::kVersion); n(1); hello += "X"; y->Send(hello); if (round % 3 == 2) { std::string ready("\7", 1); const int g = 1; ready.append((const char*)&g, 4); y->Send(ready); } }
            for (int k = 0; k < 30; k++) { std::string m(1 + rnd() % 90, '\0'); for (char& ch : m) ch = (char)rnd(); m[0] = (char)(1 + rnd() % 17); if (m.size() > 6 && rnd() % 2) { const int g = 1; memcpy(&m[rnd() % 2 + 1], &g, 4); } y->Send(m); } run(0.1f); std::string m; while (y->Receive(m)) {} dropped += y->Poll() == NetLink::Closed; y->Close(); run(0.05f);
        }
        run(0.5f); Check(dropped > 40 && a.scene.net->players.size() == 2 && b.scene.net->state == NetSession::Running, "random data is refused and hurts nobody", dropped, 40);
    }
    if (part == 2) {   // over the real network functions of this computer
        all.clear(); std::string e; auto& a = *add(); a.Load("One"); a.scene.net = NetSession::Host("Ana"); int port = 0; for (int p = 47110; p < 47130 && !port; p++) if (a.scene.net->OpenDoor(p, true, e)) port = p; Check(port > 0, "a port can be opened"); auto& b = *add(); Check(Net::Join(b.scene, "127.0.0.1:" + std::to_string(port), "Ben", e), "joining begins");
        auto real = [&](float seconds) { const auto t0 = std::chrono::steady_clock::now(); while (std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count() < seconds) { run(1 / 60.0f); Sleep(15); } }; real(1.5f); Check(b.scene.net->state == NetSession::Running && b.scene.name == "One" && Length(pos(a, "Player 2") - pos(b, "Player")) < 0.02f, "two machines play over a real connection");
        Json big = Json::MakeArray(); big.arr.push_back(std::string(50000, 'x')); bool got = false; a.scene.net->Send(a.scene, "big", big); a.scene.net->Set(a.scene, "big", big); real(0.5f); got = b.scene.net->Values().count("big") && b.scene.net->Values().at("big").Dump() == big.Dump(); Check(got, "long messages arrive whole");
        { auto web = NetLinks::Connect("127.0.0.1", port + 1000); for (int i = 0; i < 400 && web->Poll() == NetLink::Connecting; i++) Sleep(10); Check(web->Poll() == NetLink::Closed && !web->error.empty(), "nobody there is reported"); } a.scene.net.reset(); real(0.3f); Check(b.scene.net->state == NetSession::Ended, "a lost connection is noticed");
    }
    all.clear(); Assets::SetRoot(before); fs::remove_all(fs::u8path(root), ec);
}

static void TestDoors() {      // the two stencil worlds of the sample scene
    printf("Stencil doors\n"); namespace fs = std::filesystem; const std::string before = Assets::Root(), root = (fs::temp_directory_path() / ("4dspace_doors_" + std::to_string(GetCurrentProcessId()))).u8string(); std::error_code ec; fs::create_directories(fs::u8path(root + "/scripts"), ec); Assets::SetRoot(root); WriteSampleScripts(root + "/scripts");
    Scene s; Physics4D physics; BuildSampleScene(s); auto run = [&](int n) { for (int i = 0; i < n; i++) { s.Update(1 / 60.0f); physics.Update(s, 1 / 60.0f); } }; run(3); auto* p = s.Find(std::string("Player")); auto* night = s.Find(std::string("Door To The Night")); auto* ember = s.Find(std::string("Door To The Embers"));
    auto part = [](GameObject* d, const char* n) { for (auto& c : d->children) if (c->name == n) return c->active; return false; }; auto shows = [&](GameObject* d) { return std::string(part(d, "Doorway") ? "D" : "-") + (part(d, "World") ? "W" : "-") + (part(d, "Everywhere") ? "E" : "-") + (part(d, "Walls") ? "S" : "-"); };
    auto put = [&](Vec4 at) { p->SetWorldPosition(at); p->Get<Rigidbody>()->velocity = {}; run(2); }; auto walk = [&](Vec4 v, int n) { for (int i = 0; i < n; i++) { p->Get<Rigidbody>()->velocity.x = v.x; p->Get<Rigidbody>()->velocity.z = v.z; run(1); } };
    Check(night && ember && !night->Get<LuaScript>()->failed && !ember->Get<LuaScript>()->failed, "the doors run"); put({ 4, 0.6f, -11.3f, 0 }); Check(shows(night) == "DW--", "in front, the world shows in the doorway"); walk({ 5, 0, 0, 0 }, 90); Check(shows(night) == "-WES" && shows(ember) == "----", "walking through leads into the world, and the other door closes"); Check(p->World().t.x > 7.5f, "nothing blocks the doorway", p->World().t.x, 7.5);
    walk({ 5, 0, 1, 0 }, 200); Check(p->World().t.x < 15 && p->World().t.z < -7.3f && shows(night) == "-WES", "the walls of the world hold", p->World().t.x, 15); put({ 8, 0.6f, -11.3f, 0 }); Check(shows(night) == "-WES", "still inside"); walk({ -5, 0, 0, 0 }, 60); Check(shows(night) == "DW--" && p->World().t.x < 6.5f, "walking back leads out");
    put({ 9, 0.6f, -5.5f, 0 }); Check(shows(ember) == "DW--" && shows(night) == "----", "behind a door nothing shows"); put({ 14, 0.6f, -5.6f, 0 }); walk({ 0, 0, -4, 0 }, 60); Check(shows(ember) == "----" && shows(night) == "----" && p->World().t.z < -8, "walking past a door does not lead in"); put({ 11, 0.6f, -5, 0 }); walk({ 0, 0, -5, 0 }, 60); Check(shows(ember) == "-WES", "the second door leads into its own world");
    // W matters: the opening shrinks on the way to its end, and beyond there is nothing.
    auto wide = [&] { for (auto& c : night->children) if (c->name == "Doorway") return c->active ? c->transform.scale.x : 0.0f; return -1.0f; }; auto frame = [&] { return part(night, "Frame"); };
    put({ 6, 0.6f, -5, 0 }); put({ 4, 0.6f, -11.3f, 0 }); const float full = wide(); put({ 4, 0.6f, -11.3f, 1.5f }); const float half = wide(); put({ 4, 0.6f, -11.3f, 2.8f }); const float little = wide(); Near(full, 2.6f, 0.02, "at its own W the door is fully open"); Check(half < full * 0.95f && little < half * 0.6f && little > 0, "it shrinks along W", half, little); put({ 4, 0.6f, -11.3f, 3.2f }); Check(shows(night) == "----" && !frame(), "beyond its reach there is no door"); put({ 4, 0.6f, -11.3f, -3.2f }); Check(shows(night) == "----" && !frame(), "on the other side neither");
    put({ 4, 0.6f, -11.3f, -4.2f }); walk({ 5, 0, 0, 0 }, 90); Check(shows(night) == "----" && p->World().t.x > 8, "there one walks past, not in", p->World().t.x, 8); put({ 4, 0.6f, -11.3f, 1 }); walk({ 5, 0, 0, 0 }, 90); Check(shows(night) == "-WES", "a little beside its W one still gets in"); put({ 10, 0.6f, -11.3f, 2 }); Check(shows(night) == "-WES", "the world goes on along W"); put({ 10, 0.6f, -11.3f, 3.3f }); Check(shows(night) == "----", "and ends there too");
    Assets::SetRoot(before); fs::remove_all(fs::u8path(root), ec);
}

// A small writer, so that the reader is tested with files in both forms.
static std::string FbxText(const FbxNode& n, int depth) {
    std::string s(depth, '\t'); s += n.name + ": "; char b[40]; bool first = true;
    for (auto& v : n.values) { if (!first) s += ", "; first = false; if (!v.list.empty()) { s += "*" + std::to_string(v.list.size()) + " {\n a: "; for (size_t i = 0; i < v.list.size(); i++) { snprintf(b, sizeof b, "%.10g", v.list[i]); s += (i ? i % 20 ? "," : ",\n" : "") + std::string(b); } s += "\n} "; } else if (!v.text.empty()) { std::string t = v.text; if (const size_t z = t.find('\0'); z != std::string::npos) t = t.substr(z + 2) + "::" + t.substr(0, z); s += "\"" + t + "\""; } else if (v.whole) s += std::to_string(v.whole); else { snprintf(b, sizeof b, "%.10g", v.num); s += b; } }
    if (!n.kids.empty()) { s += " {\n"; for (auto& k : n.kids) s += FbxText(k, depth + 1); s += std::string(depth, '\t') + "}"; } return s + "\n";
}
static void FbxBinary(const FbxNode& n, bool wide, std::string& out) {
    auto put = [](std::string& s, auto v) { s.append((const char*)&v, sizeof v); }; std::string p; for (auto& v : n.values) {
        if (!v.list.empty()) { std::string raw, z = "\x78\x01"; const bool whole = n.name == "PolygonVertexIndex" || n.name == "Indexes"; for (double x : v.list) if (whole) put(raw, (int32_t)x); else put(raw, x); for (size_t at = 0; at < raw.size(); at += 60000) { const uint16_t k = (uint16_t)std::min<size_t>(60000, raw.size() - at); z += at + k >= raw.size() ? '\1' : '\0'; put(z, k); put(z, (uint16_t)~k); z.append(raw, at, k); } z += "abcd"; const bool pack = v.list.size() > 20; p += whole ? 'i' : 'd'; put(p, (uint32_t)v.list.size()); put(p, (uint32_t)pack); put(p, (uint32_t)(pack ? z.size() : raw.size())); p += pack ? z : raw; }
        else if (!v.text.empty()) { p += 'S'; put(p, (uint32_t)v.text.size()); p += v.text; } else if (v.whole) { p += 'L'; put(p, v.whole); } else { p += 'D'; put(p, v.num); } }
    const size_t at = out.size(), size = wide ? 24 : 12; auto head = [&](uint64_t end) { std::string h; for (uint64_t x : { end, (uint64_t)n.values.size(), (uint64_t)p.size() }) if (wide) put(h, x); else put(h, (uint32_t)x); return h; }; out += std::string(size, '\0') + (char)n.name.size() + n.name + p; if (!n.kids.empty()) { for (auto& k : n.kids) FbxBinary(k, wide, out); out += std::string(size + 1, '\0'); } out.replace(at, size, head(out.size()));
}
static std::string FbxFileOf(const FbxNode& root, int version) { if (!version) { std::string s = "; FBX 7.4.0 project file\n"; for (auto& k : root.kids) s += FbxText(k, 0); return s; } std::string s("Kaydara FBX Binary  \0\x1a\0", 23); const uint32_t v = version; s.append((const char*)&v, 4); for (auto& k : root.kids) FbxBinary(k, version >= 7500, s); return s + std::string(25, '\0'); }

// ---------------------------------------------------------------- humanoids
static void TestHumanoids() {
    printf("Humanoids\n"); namespace fs = std::filesystem; using namespace Human; const std::string before = Assets::Root(), root = (fs::temp_directory_path() / ("4dspace_humanoid_" + std::to_string(GetCurrentProcessId()))).u8string(); std::error_code ec; fs::create_directories(fs::u8path(root + "/assets/scripts"), ec); Assets::SetRoot(root + "/assets");
    // ---- names
    auto chain = [](std::vector<std::pair<const char*, int>> list) { Skeleton s; for (auto& b : list) { Skeleton::Bone x; x.name = b.first; x.parent = b.second; const bool left = s.bones.size() % 2 == 0; x.rest.move = { left ? 0.1f : -0.1f, 0.1f, 0.01f * s.bones.size(), 0 }; s.bones.push_back(x); } return s; };
    auto named = [&](const char* what, const Skeleton& s, std::initializer_list<std::pair<int, const char*>> want) { const auto h = Detect(s); std::string wrong; for (auto& w : want) { const std::string got = h[w.first] < 0 ? "nothing" : s.bones[h[w.first]].name; if (got != w.second) wrong += std::string(NameOf(w.first)) + " is " + got + "; "; } Check(wrong.empty(), (std::string(what) + (wrong.empty() ? " is understood" : ": " + wrong)).c_str()); };
    named("Mixamo", chain({ { "Armature", -1 }, { "mixamorig:Hips", 0 }, { "mixamorig:Spine", 1 }, { "mixamorig:Spine1", 2 }, { "mixamorig:Spine2", 3 }, { "mixamorig:Neck", 4 }, { "mixamorig:Head", 5 }, { "mixamorig:HeadTop_End", 6 }, { "mixamorig:LeftShoulder", 4 }, { "mixamorig:LeftArm", 8 }, { "mixamorig:LeftForeArm", 9 }, { "mixamorig:LeftHand", 10 }, { "mixamorig:LeftHandIndex1", 11 }, { "mixamorig:RightShoulder", 4 }, { "mixamorig:RightArm", 13 }, { "mixamorig:RightForeArm", 14 }, { "mixamorig:RightHand", 15 }, { "mixamorig:LeftUpLeg", 1 }, { "mixamorig:LeftLeg", 17 }, { "mixamorig:LeftFoot", 18 }, { "mixamorig:LeftToeBase", 19 }, { "mixamorig:RightUpLeg", 1 }, { "mixamorig:RightLeg", 21 }, { "mixamorig:RightFoot", 22 }, { "mixamorig:RightToeBase", 23 } }),
        { { Hips, "mixamorig:Hips" }, { Spine, "mixamorig:Spine" }, { Chest, "mixamorig:Spine2" }, { Neck, "mixamorig:Neck" }, { Head, "mixamorig:Head" }, { LeftShoulder, "mixamorig:LeftShoulder" }, { LeftUpperArm, "mixamorig:LeftArm" }, { LeftForearm, "mixamorig:LeftForeArm" }, { LeftHand, "mixamorig:LeftHand" }, { RightHand, "mixamorig:RightHand" }, { LeftThigh, "mixamorig:LeftUpLeg" }, { LeftShin, "mixamorig:LeftLeg" }, { RightFoot, "mixamorig:RightFoot" }, { RightToes, "mixamorig:RightToeBase" } });
    named("Unreal", chain({ { "root", -1 }, { "pelvis", 0 }, { "spine_01", 1 }, { "spine_02", 2 }, { "spine_03", 3 }, { "neck_01", 4 }, { "head", 5 }, { "clavicle_l", 4 }, { "upperarm_l", 7 }, { "upperarm_twist_01_l", 8 }, { "lowerarm_l", 8 }, { "hand_l", 10 }, { "clavicle_r", 4 }, { "upperarm_r", 12 }, { "lowerarm_r", 13 }, { "hand_r", 14 }, { "thigh_l", 1 }, { "thigh_twist_01_l", 16 }, { "calf_l", 16 }, { "foot_l", 18 }, { "ball_l", 19 }, { "thigh_r", 1 }, { "calf_r", 21 }, { "foot_r", 22 }, { "ball_r", 23 }, { "ik_hand_l", 0 } }),
        { { Hips, "pelvis" }, { Spine, "spine_01" }, { Chest, "spine_03" }, { Neck, "neck_01" }, { LeftShoulder, "clavicle_l" }, { LeftUpperArm, "upperarm_l" }, { LeftForearm, "lowerarm_l" }, { LeftHand, "hand_l" }, { RightThigh, "thigh_r" }, { RightShin, "calf_r" }, { LeftToes, "ball_l" } });
    named("VRM", chain({ { "Root", -1 }, { "J_Bip_C_Hips", 0 }, { "J_Bip_C_Spine", 1 }, { "J_Bip_C_Chest", 2 }, { "J_Bip_C_UpperChest", 3 }, { "J_Bip_C_Neck", 4 }, { "J_Bip_C_Head", 5 }, { "J_Bip_L_Shoulder", 4 }, { "J_Bip_L_UpperArm", 7 }, { "J_Bip_L_LowerArm", 8 }, { "J_Bip_L_Hand", 9 }, { "J_Bip_R_Shoulder", 4 }, { "J_Bip_R_UpperArm", 11 }, { "J_Bip_R_LowerArm", 12 }, { "J_Bip_R_Hand", 13 }, { "J_Bip_L_UpperLeg", 1 }, { "J_Bip_L_LowerLeg", 15 }, { "J_Bip_L_Foot", 16 }, { "J_Bip_R_UpperLeg", 1 }, { "J_Bip_R_LowerLeg", 18 }, { "J_Bip_R_Foot", 19 }, { "J_Bip_R_ToeBase", 20 } }),
        { { Hips, "J_Bip_C_Hips" }, { Chest, "J_Bip_C_UpperChest" }, { LeftUpperArm, "J_Bip_L_UpperArm" }, { RightForearm, "J_Bip_R_LowerArm" }, { LeftThigh, "J_Bip_L_UpperLeg" }, { RightShin, "J_Bip_R_LowerLeg" }, { RightToes, "J_Bip_R_ToeBase" } });
    named("Rigify", chain({ { "DEF-spine", -1 }, { "DEF-spine.001", 0 }, { "DEF-spine.002", 1 }, { "DEF-spine.003", 2 }, { "DEF-spine.004", 3 }, { "DEF-spine.005", 4 }, { "DEF-spine.006", 5 }, { "DEF-shoulder.L", 3 }, { "DEF-upper_arm.L", 7 }, { "DEF-forearm.L", 8 }, { "DEF-hand.L", 9 }, { "DEF-shoulder.R", 3 }, { "DEF-upper_arm.R", 11 }, { "DEF-forearm.R", 12 }, { "DEF-hand.R", 13 }, { "DEF-thigh.L", 0 }, { "DEF-shin.L", 15 }, { "DEF-foot.L", 16 }, { "DEF-toe.L", 17 }, { "DEF-thigh.R", 0 }, { "DEF-shin.R", 19 }, { "DEF-foot.R", 20 } }),
        { { Hips, "DEF-spine" }, { Chest, "DEF-spine.003" }, { Head, "DEF-spine.006" }, { LeftUpperArm, "DEF-upper_arm.L" }, { LeftForearm, "DEF-forearm.L" }, { RightThigh, "DEF-thigh.R" }, { LeftToes, "DEF-toe.L" } });
    named("Biped", chain({ { "Bip01", -1 }, { "Bip01 Pelvis", 0 }, { "Bip01 Spine", 1 }, { "Bip01 Spine1", 2 }, { "Bip01 Neck", 3 }, { "Bip01 Head", 4 }, { "Bip01 L Clavicle", 4 }, { "Bip01 L UpperArm", 6 }, { "Bip01 L Forearm", 7 }, { "Bip01 L Hand", 8 }, { "Bip01 R Clavicle", 4 }, { "Bip01 R UpperArm", 10 }, { "Bip01 R Forearm", 11 }, { "Bip01 R Hand", 12 }, { "Bip01 L Thigh", 1 }, { "Bip01 L Calf", 14 }, { "Bip01 L Foot", 15 }, { "Bip01 L Toe0", 16 }, { "Bip01 R Thigh", 1 }, { "Bip01 R Calf", 18 }, { "Bip01 R Foot", 19 } }),
        { { Hips, "Bip01 Pelvis" }, { Head, "Bip01 Head" }, { LeftUpperArm, "Bip01 L UpperArm" }, { RightForearm, "Bip01 R Forearm" }, { LeftShin, "Bip01 L Calf" }, { LeftToes, "Bip01 L Toe0" } });
    { const auto dog = Detect(chain({ { "root", -1 }, { "spine", 0 }, { "head", 1 }, { "tail", 0 }, { "leg_front_l", 1 }, { "leg_front_r", 1 } })); Check(dog[Hips] < 0 && dog[Head] < 0, "a dog is no humanoid"); }

    // ---- finding joints and making bones
    std::string name, error; Check(MakeMannequin(name, error), "the mannequin is made"); const Model man = *Models::Find(name); const Rig rig(man.skeleton); const float H = man.high.y - man.low.y; const auto at0 = man.skeleton.Places(man.skeleton.Rest()); Joints guess; Check(GuessJoints(man, false, guess, error), "joints are found");
    { float worst = 0; int which = 0; for (int b = 0; b < Count; b++) if (const float d = Length(Vec4(guess[b].x - at0[b].t.x, guess[b].y - at0[b].t.y, guess[b].z - at0[b].t.z, 0)) / H; d > worst) { worst = d; which = b; } Check(worst < 0.075f, (std::string("they are where they belong; the worst is ") + NameOf(which)).c_str(), worst, 0); Joints back; GuessJoints(man, true, back, error); Check(back[LeftHand].x < 0 && guess[LeftHand].x > 0 && back[LeftToes].z > guess[LeftToes].z, "a figure that faces the other way has its left on the other side"); }
    { double sum = 0; int wrong = 0, crossed = 0; for (size_t i = 0; i < man.points.size(); i++) { const Vec4 p = man.points[i]; float all = 0; for (int k = 0; k < 4; k++) if (const float x = man.weights[i].part[k]; x > 0) { all += x; const int b = man.weights[i].joint[k]; if (p.x > 0.03f && MirrorOf(b) != b && ((b >= RightShoulder && b <= RightHand) || b >= RightThigh) && x > 0.05f) crossed++; if (std::fabs(p.x) > 0.25f && b >= LeftThigh) wrong++; } sum = std::max(sum, std::fabs(all - 1.0)); } Near(sum, 0, 1e-4, "the shares of the bones add up to 1"); Check(!wrong && !crossed, "no point follows a limb it does not belong to", wrong + crossed, 0); }
    { Model low = man; for (auto& p : low.points) if (std::fabs(p.x) > 0.12f && p.y > 0) { const float a = std::fabs(p.x) - 0.12f; p.x = p.x > 0 ? 0.12f : -0.12f; p.y -= a; } low.Measure(); Joints j; Check(!GuessJoints(low, false, j, error) && !error.empty(), "arms against the body are refused with a reason"); }

    // ---- movements on differently built skeletons
    // The same body as another program would make it: mirrored space, arms hanging at 45 degrees, bones that point in odd directions, another size.
    auto other = [&] {
        Skeleton s; s.place.m[2][2] = -0.4f; s.place.m[0][0] = s.place.m[1][1] = 0.4f; std::vector<Affine4> world; const auto put = [&](const char* n, int parent, Vec4 at, float turn) { Affine4 w; w.m = RotatePlane(XY, turn) * RotatePlane(YZ, turn * 0.7f) * RotatePlane(XZ, -turn * 1.3f); at.z = -at.z; w.t = at * 2.5f; const Affine4 l = parent < 0 ? w : Inverse(world[parent]) * w; Skeleton::Bone b; b.name = n; b.parent = parent; const Mat4& m = l.m; Vec4 q; q.w = std::sqrt(std::max(0.0f, 1 + m[0][0] + m[1][1] + m[2][2])) / 2; if (q.w > 0.05f) { q.x = (m[2][1] - m[1][2]) / (4 * q.w); q.y = (m[0][2] - m[2][0]) / (4 * q.w); q.z = (m[1][0] - m[0][1]) / (4 * q.w); } else q = { 1, 0, 0, 0 }; b.rest.turn = Normalize(q); b.rest.move = l.t; b.rest.move.w = 0; world.push_back(w); s.bones.push_back(b); return (int)world.size() - 1; };
        int id[Count]; const int base = put("Armature", -1, { 0, 0, 0, 0 }, 0.4f); for (int b = 0; b < Count; b++) { Vec4 p = at0[b].t; p.w = 0; const int first = b >= RightUpperArm && b <= RightHand ? RightUpperArm : LeftUpperArm; if (b > first && b <= first + 2) { Vec4 d = p - at0[first].t; d.w = 0; const float l = std::fabs(d.x) * std::sqrt(0.5f); p = at0[first].t + Vec4(d.x > 0 ? l : -l, -l, d.z, 0); p.w = 0; } id[b] = put(NameOf(b), ParentOf(b) < 0 ? base : id[ParentOf(b)], p, 0.3f + 0.25f * (b % 5)); s.human[b] = id[b]; } return s;
    }();
    Check(Problem(other).empty() && Detect(other)[LeftForearm] == other.human[LeftForearm], "the other skeleton is a humanoid"); const Rig theirs(other);
    { double worst = 0, travel = 0; for (size_t m = 0; m < Movements().size(); m++) for (float t : { 0.1f, 0.35f, 0.8f }) {
        const auto h = Move((int)m, t * LengthOf((int)m)); auto p = other.Rest(); theirs.Write(h, p); const auto back = theirs.Read(p); for (int b = 0; b < Count; b++) worst = std::max(worst, 1.0 - std::fabs(Dot(back.turn[b], h.turn[b]))); travel = std::max(travel, (double)Length(back.hips - h.hips));
        auto q = man.skeleton.Rest(); rig.Write(h, q); const auto a = man.skeleton.Places(q), b2 = other.Places(p); auto in = [](const Rig& r, const Vec4& d) { return Vec4(Dot(d, r.axes.Col(0)), Dot(d, r.axes.Col(1)), Dot(d, r.axes.Col(2)), 0) / r.leg; };
        for (int b : { LeftHand, RightHand, LeftFoot, RightFoot, Head }) { const Vec4 x = in(rig, a[b].t - a[Hips].t), y = in(theirs, b2[other.human[b]].t - b2[other.human[Hips]].t); worst = std::max(worst, (double)std::max(0.0f, Length(x - y) - 0.03f)); }
      } Near(worst, 0, 2e-3, "movements arrive alike on another skeleton"); Near(travel, 0, 1e-3, "and so does the way of the hips"); }
    { float low = 1e9f, high = -1e9f; bool knees = true; double swings = 0; for (int i = 0; i < 40; i++) { auto p = man.skeleton.Rest(); rig.Write(Move(1, LengthOf(1) * i / 40), p); const auto a = man.skeleton.Places(p); const float y = std::min(a[LeftFoot].t.y, a[RightFoot].t.y); low = std::min(low, y); high = std::max(high, y); const Vec4 mid = (a[LeftThigh].t + a[LeftFoot].t) * 0.5f; knees &= a[LeftShin].t.z < mid.z + 0.002f; swings += (a[LeftHand].t.z - a[RightHand].t.z) * (a[LeftFoot].t.z - a[RightFoot].t.z); } Check(high - low < 0.012f, "one foot stays on the ground while walking", high - low, 0); Check(knees, "knees bend forward"); Check(swings < -0.05, "arms swing against the legs"); }
    { const float w = Motion::Pace(*Models::Find(name), "Humanoid/Walk"), r = Motion::Pace(*Models::Find(name), "Humanoid/Run"); Check(w > 0.3f && w < 1.5f && r > w * 1.5f, "walking and running have a speed", w, r); }

    // ---- reaching and looking
    for (auto* s : { &man.skeleton, (const Skeleton*)&other }) { const Rig r(*s); auto rest = s->Rest(); r.Write(Move(0, 0), rest); auto where = [&](const Skeleton::Pose& p, int b) { Vec4 v = (s->place * s->Places(p)[s->human[b]]).t; v.w = 0; return v; }; const Vec4 shoulder = where(rest, RightUpperArm); const float arm = Length(where(rest, RightForearm) - shoulder) + Length(where(rest, RightHand) - where(rest, RightForearm)); const Vec4 front = Normalize(s->place.m * r.axes.Col(2));
        double miss = 0; for (Vec4 d : { front * 0.7f, front * 0.4f + Vec4(0, 0.6f, 0, 0), Vec4(0, 0.9f, 0, 0), front * 0.5f + Vec4(0.3f, -0.3f, 0, 0) }) { auto p = rest; r.Reach(p, RightHand, shoulder + d * arm, 1); miss = std::max(miss, (double)Length(where(p, RightHand) - shoulder - d * arm) / arm); Near(Length(where(p, RightForearm) - shoulder), Length(where(rest, RightForearm) - shoulder), 1e-4, "arms keep their length"); } Near(miss, 0, 0.01, "the hand arrives");
        auto p = rest; r.Reach(p, RightHand, shoulder + front * arm * 3, 1); const Vec4 d = where(p, RightHand) - shoulder; Check(Dot(Normalize(d), front) > 0.999f, "what is too far is pointed at", Dot(Normalize(d), front), 1);
        p = rest; const Vec4 head = where(p, Head), target = head + front * 2 + Vec4(1, 0.5f, 0, 0); r.Look(p, target, 1); const auto h = r.Read(p); auto turned = [&](const Vec4& q) { const Vec4 b = r.FromBody(q), v = r.axes.Col(2); auto c3 = [](const Vec4& a, const Vec4& b) { return Vec4(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0); }; Vec4 u = b; u.w = 0; const Vec4 t = c3(u, v) * 2; return Normalize(s->place.m * (v + t * b.w + c3(u, t))); };
        Check(Dot(turned(h.turn[Head]), Normalize(target - head)) > 0.998f, "the head looks there", Dot(turned(h.turn[Head]), Normalize(target - head)), 1); }

    // ---- files: a figure with Mixamo names and no movement, and one with movements only
    static const char* const mix[Count] = { "Hips", "Spine", "Spine2", "Neck", "Head", "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "RightShoulder", "RightArm", "RightForeArm", "RightHand", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase" };
    auto file = [&](const std::string& to, bool body, int movement) {
        std::string bin, views, accessors; int count = 0; auto put = [&](const std::vector<float>& v, const char* type, size_t n) { const char* c = count ? "," : ""; views += c + ("{\"buffer\":0,\"byteOffset\":" + std::to_string(bin.size()) + ",\"byteLength\":" + std::to_string(v.size() * 4) + "}"); accessors += c + ("{\"bufferView\":" + std::to_string(count) + ",\"componentType\":5126,\"count\":" + std::to_string(v.size() / n) + ",\"type\":\"" + type + "\"}"); bin.append((const char*)v.data(), v.size() * 4); return std::to_string(count++); };
        std::string nodes = "{\"name\":\"Armature\",\"scale\":[1.8,1.8,1.8],\"children\":[1" + std::string(body ? ",22" : "") + "]}", joints; for (int b = 0; b < Count; b++) { Vec4 p = at0[b].t - (ParentOf(b) < 0 ? Vec4() : at0[ParentOf(b)].t); std::string kids; for (int k = 0; k < Count; k++) if (ParentOf(k) == b) kids += (kids.empty() ? "" : ",") + std::to_string(k + 1); nodes += ",{\"name\":\"mixamorig:" + std::string(mix[b]) + "\",\"translation\":[" + std::to_string(p.x) + "," + std::to_string(p.y) + "," + std::to_string(-p.z) + "]" + (kids.empty() ? "" : ",\"children\":[" + kids + "]") + "}"; joints += (b ? "," : "") + std::to_string(b + 1); }
        std::string parts; if (body) { std::vector<float> pos, bind; for (uint32_t i : man.triangles) pos.insert(pos.end(), { man.points[i].x, man.points[i].y, -man.points[i].z }); for (int b = 0; b < Count; b++) { float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -at0[b].t.x, -at0[b].t.y, at0[b].t.z, 1 }; bind.insert(bind.end(), m, m + 16); } std::vector<float> share; std::string bytes; for (uint32_t i : man.triangles) for (int k = 0; k < 4; k++) { share.push_back(man.weights[i].part[k]); bytes += (char)std::max(man.weights[i].joint[k], 0); }
            const std::string P = put(pos, "VEC3", 3), B = put(bind, "MAT4", 16), W = put(share, "VEC4", 4); views += ",{\"buffer\":0,\"byteOffset\":" + std::to_string(bin.size()) + ",\"byteLength\":" + std::to_string(bytes.size()) + "}"; accessors += ",{\"bufferView\":" + std::to_string(count) + ",\"componentType\":5121,\"count\":" + std::to_string(bytes.size() / 4) + ",\"type\":\"VEC4\"}"; bin += bytes; const std::string J = std::to_string(count++); nodes += ",{\"name\":\"Body\",\"mesh\":0,\"skin\":0}"; parts = "\"meshes\":[{\"primitives\":[{\"mode\":4,\"attributes\":{\"POSITION\":" + P + ",\"JOINTS_0\":" + J + ",\"WEIGHTS_0\":" + W + "}}]}],\"skins\":[{\"joints\":[" + joints + "],\"inverseBindMatrices\":" + B + "}],"; }
        if (movement >= 0) { const int n = 40; std::vector<float> times; std::vector<std::vector<float>> turns(Count); std::vector<float> hips; const Rig r(man.skeleton); for (int i = 0; i <= n; i++) { const float t = LengthOf(movement) * i / n; times.push_back(t); auto p = man.skeleton.Rest(); r.Write(Move(movement, t), p); for (int b = 0; b < Count; b++) { const Vec4 q = p[b].turn; turns[b].insert(turns[b].end(), { -q.x, -q.y, q.z, q.w }); } const Vec4 h = p[Hips].move; hips.insert(hips.end(), { h.x, h.y, -h.z + t * 0.7f }); }
            const std::string T = put(times, "SCALAR", 1); std::string channels, samplers; for (int b = 0; b <= Count; b++) { const std::string V = b < Count ? put(turns[b], "VEC4", 4) : put(hips, "VEC3", 3); channels += (b ? "," : "") + ("{\"sampler\":" + std::to_string(b) + ",\"target\":{\"node\":" + std::to_string(b < Count ? b + 1 : 1) + ",\"path\":\"" + (b < Count ? "rotation" : "translation") + "\"}}"); samplers += (b ? "," : "") + ("{\"input\":" + T + ",\"output\":" + V + "}"); } parts += "\"animations\":[{\"name\":\"mixamo.com\",\"channels\":[" + channels + "],\"samplers\":[" + samplers + "]}],"; }
        WriteTextFile(root + "/" + to + ".bin", bin); WriteTextFile(root + "/" + to + ".gltf", "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0]}],\"nodes\":[" + nodes + "]," + parts + "\"buffers\":[{\"uri\":\"" + to + ".bin\",\"byteLength\":" + std::to_string(bin.size()) + "}],\"bufferViews\":[" + views + "],\"accessors\":[" + accessors + "]}"); return root + "/" + to + ".gltf"; };
    ModelOptions o; std::string robot, notes; error.clear(); Check(ImportModel(file("robot", true, -1), o, robot, notes, error), ("a figure without movements is imported" + (error.empty() ? "" : ": " + error)).c_str()); { auto* m = Models::Find(robot); Check(m && m->Moves() && Is(m->skeleton) && m->skeleton.clips.empty(), "its bones are kept, and known as a humanoid"); }
    std::string none; Check(!ImportModel(file("strut", false, 1), o, none, notes, error) && error.find("Add Movements") != std::string::npos, "a file with movements only says what to do with it"); error.clear(); Check(AddMovements(root + "/strut.gltf", robot, notes, error), ("movements are added from it" + (error.empty() ? "" : ": " + error)).c_str()); Check(AddMovements(root + "/strut.gltf", name, notes, error), "and to a figure with other bones");
    for (auto& n : { robot, name }) { auto* m = Models::Find(n); auto* c = m ? m->skeleton.Find("strut") : nullptr; Check(c != nullptr, "the movement is named after its file"); if (!c) continue; const Rig& r = RigOf(m->skeleton); double worst = 0; float drift = 0, stays = 0; for (float t : { 0.1f, 0.3f, 0.77f }) { auto p = m->skeleton.Rest(); m->skeleton.Sample(*c, t * c->length, p); const auto h = r.Read(p), want = Move(1, t * LengthOf(1)); for (int b = 0; b < Count; b++) worst = std::max(worst, 1.0 - std::fabs(Dot(h.turn[b], want.turn[b]))); drift = std::max(drift, h.hips.z); Skeleton::Pose q; Motion::Find(*m, "strut").Pose(m->skeleton, t * c->length, true, q); stays = std::max(stays, std::fabs(r.Read(q).hips.z)); } Near(worst, 0, 1e-3, "and is the same movement"); Check(drift > 0.5f && stays < 0.02f, "walking in place leaves out the way", drift, stays); }
    { auto* m = Models::Find(name); const Motion f = Motion::Find(*m, robot + "/strut"); Check(f && f.from, "a movement of another model can be used directly"); Skeleton::Pose p; f.Pose(m->skeleton, 0.3f, true, p); const auto h = RigOf(m->skeleton).Read(p), want = Move(1, 0.3f); double worst = 0; for (int b = 0; b < Count; b++) worst = std::max(worst, 1.0 - std::fabs(Dot(h.turn[b], want.turn[b]))); Near(worst, 0, 1e-3, "and looks the same"); Check(!Motion::Find(*m, "Humanoid/Fly") && !Motion::Find(*m, "Nobody/Walk"), "unknown movements are not found"); }
    { std::string text; ReadTextFile(Models::PathOf(name), text); Models::Forget(); auto* m = Models::Find(name); Check(m && m->skeleton.human == man.skeleton.human, "what is what survives saving"); }

    // ---- the same figure as an FBX file: z up, angles instead of quaternions, and bones that are turned beforehand
    auto fbx = [&](const std::string& to, bool body, int movement, int version) {
        using N = FbxNode; auto num = [](double x) { N::Value v; v.num = x; return v; }; auto id = [](int64_t x) { N::Value v; v.whole = x; v.num = (double)x; return v; }; auto str = [](std::string s) { N::Value v; v.text = s; return v; }; auto list = [](std::vector<double> l) { N::Value v; v.list = std::move(l); return v; }; auto node = [](std::string n, std::vector<N::Value> v = {}, std::vector<N> k = {}) { N x; x.name = n; x.values = std::move(v); x.kids = std::move(k); return x; };
        auto prop = [&](const char* n, std::vector<double> v) { std::vector<N::Value> a{ str(n), str("Vector"), str("-"), str("A") }; for (double x : v) a.push_back(num(x)); return node("P", a); }; auto label = [&](std::string n, const char* kind) { return str(n + std::string("\0\1", 2) + kind); };
        std::vector<N> objects, links; auto link = [&](int64_t a, int64_t b, const char* what = nullptr) { std::vector<N::Value> v{ str(what ? "OP" : "OO"), id(a), id(b) }; if (what) v.push_back(str(what)); links.push_back(node("C", v)); }; using A3 = std::array<double, 3>;
        // rows of a turn; R = Rz * Ry * Rx
        using R3 = std::array<A3, 3>; auto mul = [](const R3& a, const R3& b) { R3 r{}; for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) for (int q = 0; q < 3; q++) r[i][k] += a[i][q] * b[q][k]; return r; }; auto flip = [](const R3& a) { R3 r; for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) r[i][k] = a[k][i]; return r; }; const double deg = 3.14159265358979 / 180;
        auto matrix = [&](A3 e) { const double cx = cos(e[0] * deg), sx = sin(e[0] * deg), cy = cos(e[1] * deg), sy = sin(e[1] * deg), cz = cos(e[2] * deg), sz = sin(e[2] * deg); return mul(R3{ A3{ cz, -sz, 0 }, A3{ sz, cz, 0 }, A3{ 0, 0, 1 } }, mul(R3{ A3{ cy, 0, sy }, A3{ 0, 1, 0 }, A3{ -sy, 0, cy } }, R3{ A3{ 1, 0, 0 }, A3{ 0, cx, -sx }, A3{ 0, sx, cx } })); };
        auto angles = [&](const R3& r, A3 near) { A3 a{ atan2(r[2][1], r[2][2]) / deg, asin(std::clamp(-r[2][0], -1.0, 1.0)) / deg, atan2(r[1][0], r[0][0]) / deg }, b{ a[0] + 180, 180 - a[1], a[2] + 180 }; double da = 0, db = 0; for (int i = 0; i < 3; i++) { a[i] -= 360 * std::round((a[i] - near[i]) / 360); b[i] -= 360 * std::round((b[i] - near[i]) / 360); da += std::fabs(a[i] - near[i]); db += std::fabs(b[i] - near[i]); } return da <= db ? a : b; };
        auto quat = [](Vec4 q) { const double x = q.x, y = q.y, z = q.z, w = q.w; return R3{ A3{ 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w) }, A3{ 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w) }, A3{ 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) } }; };
        auto before = [&](int b) { return A3{ 20.0 + 13 * (b % 5), -35.0 + 9 * (b % 7), 50.0 - 21 * (b % 4) }; }; objects.push_back(node("Model", { id(999), label("Armature", "Model"), str("Null") }, { node("Properties70", {}, { prop("Lcl Rotation", { 90, 0, 0 }), prop("Lcl Scaling", { 1.8, 1.8, 1.8 }) }) }));
        for (int b = 0; b < Count; b++) { Vec4 p = at0[b].t - (ParentOf(b) < 0 ? Vec4() : at0[ParentOf(b)].t); const A3 e = before(b), own = angles(flip(matrix(e)), {}); objects.push_back(node("Model", { id(1000 + b), label(std::string("mixamorig:") + mix[b], "Model"), str("LimbNode") }, { node("Properties70", {}, { prop("PreRotation", { e[0], e[1], e[2] }), prop("Lcl Translation", { p.x, p.y, -p.z }), prop("Lcl Rotation", { own[0], own[1], own[2] }) }) })); link(1000 + b, ParentOf(b) < 0 ? 999 : 1000 + ParentOf(b)); }
        if (body) {
            std::vector<double> pos, idx; for (auto& p : man.points) pos.insert(pos.end(), { p.x, p.y, -p.z }); for (size_t i = 0; i < man.triangles.size(); i++) idx.push_back(i % 3 == 2 ? -(double)man.triangles[i] - 1 : man.triangles[i]); objects.push_back(node("Geometry", { id(3000), label("Body", "Geometry"), str("Mesh") }, { node("Vertices", { list(pos) }), node("PolygonVertexIndex", { list(idx) }) }));
            objects.push_back(node("Model", { id(2000), label("Body", "Model"), str("Mesh") }, { node("Properties70", {}, { prop("Lcl Rotation", { 90, 0, 0 }), prop("Lcl Scaling", { 1.8, 1.8, 1.8 }) }) })); link(3000, 2000); objects.push_back(node("Deformer", { id(3001), label("", "Deformer"), str("Skin") })); link(3001, 3000);
            for (int b = 0; b < Count; b++) { std::vector<double> which, much; for (size_t i = 0; i < man.points.size(); i++) for (int k = 0; k < 4; k++) if (man.weights[i].part[k] > 0 && man.weights[i].joint[k] == b) { which.push_back((double)i); much.push_back(man.weights[i].part[k]); } if (which.empty()) continue; const Vec4 t = at0[b].t; objects.push_back(node("Deformer", { id(4000 + b), label("", "SubDeformer"), str("Cluster") }, { node("Indexes", { list(which) }), node("Weights", { list(much) }), node("Transform", { list({ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -t.x, -t.y, t.z, 1 }) }), node("TransformLink", { list({ 1.8, 0, 0, 0, 0, 0, 1.8, 0, 0, -1.8, 0, 0, 1.8 * t.x, 1.8 * t.z, 1.8 * t.y, 1 }) }) })); link(4000 + b, 3001); link(1000 + b, 4000 + b); }
        }
        if (movement >= 0) {
            objects.push_back(node("AnimationStack", { id(5000), label("mixamo.com", "AnimStack"), str("") })); objects.push_back(node("AnimationLayer", { id(5001), label("Layer", "AnimLayer"), str("") })); link(5001, 5000); const int n = 60; const Rig r(man.skeleton); std::vector<double> times, turns[Count][3], hips[3]; A3 last[Count]; for (int b = 0; b < Count; b++) last[b] = {};
            for (int i = 0; i <= n; i++) { const float t = LengthOf(movement) * i / n; times.push_back(std::round(t * 46186158000.0)); auto p = man.skeleton.Rest(); r.Write(Move(movement, t), p); for (int b = 0; b < Count; b++) { const Vec4 q = p[b].turn; last[b] = angles(mul(flip(matrix(before(b))), quat({ -q.x, -q.y, q.z, q.w })), last[b]); for (int a = 0; a < 3; a++) turns[b][a].push_back(last[b][a]); } const Vec4 h = p[Hips].move; hips[0].push_back(h.x); hips[1].push_back(h.y); hips[2].push_back(-h.z + t * 0.7); }
            for (int c = 0; c <= Count; c++) { objects.push_back(node("AnimationCurveNode", { id(6000 + c), label("R", "AnimCurveNode"), str("") })); link(6000 + c, 5001); link(6000 + c, c < Count ? 1000 + c : 1000, c < Count ? "Lcl Rotation" : "Lcl Translation"); for (int a = 0; a < 3; a++) { objects.push_back(node("AnimationCurve", { id(7000 + c * 3 + a), label("", "AnimCurve"), str("") }, { node("KeyTime", { list(times) }), node("KeyValueFloat", { list(c < Count ? turns[c][a] : hips[a]) }), node("KeyAttrFlags", { list({ c % 2 ? 4.0 : 264.0 }) }), node("KeyAttrDataFloat", { list({ 0, 0, 0, 0 }) }), node("KeyAttrRefCount", { list({ double(n + 1) }) }) })); link(7000 + c * 3 + a, 6000 + c, a == 0 ? "d|X" : a == 1 ? "d|Y" : "d|Z"); } }
        }
        N all; all.kids = { node("FBXHeaderExtension", {}, { node("FBXVersion", { id(version ? version : 7400) }) }), node("GlobalSettings", {}, { node("Properties70", {}, { prop("UpAxis", { 2 }), prop("UpAxisSign", { 1 }), prop("FrontAxis", { 1 }), prop("FrontAxisSign", { -1 }), prop("CoordAxis", { 0 }), prop("CoordAxisSign", { 1 }) }) }), node("Objects", {}, objects), node("Connections", {}, links) };
        WriteTextFile(root + "/" + to + ".fbx", FbxFileOf(all, version)); return root + "/" + to + ".fbx";
    };
    auto same = [&](const Model& m, const char* clip, const char* what) { auto* c = m.skeleton.Find(clip); Check(c != nullptr, (std::string(what) + ": the movement has the name of its file").c_str()); if (!c) return; const Rig& r = RigOf(m.skeleton); double worst = 0; for (float t : { 0.1f, 0.3f, 0.77f }) { auto p = m.skeleton.Rest(); m.skeleton.Sample(*c, t * c->length, p); const auto h = r.Read(p), want = Move(1, t * LengthOf(1)); for (int b = 0; b < Count; b++) worst = std::max(worst, 1.0 - std::fabs(Dot(h.turn[b], want.turn[b]))); } Near(worst, 0, 1e-3, (std::string(what) + ": it is the same movement").c_str()); };
    for (int version : { 0, 7400, 7700 }) {
        const std::string n = "fbx" + std::to_string(version), what = version ? "FBX " + std::to_string(version) : "FBX as text"; std::string made; error.clear(); Check(ImportModel(fbx(n, true, 1, version), o, made, notes, error), (what + " is imported" + (error.empty() ? "" : ": " + error)).c_str()); auto* m = Models::Find(made); if (!m) continue; Check(m->Moves() && Is(m->skeleton), (what + ": it is a humanoid").c_str()); same(*m, n.c_str(), what.c_str());
        // It stands upright, as large as the glTF one, and its skin rests where it was made.
        auto* g = Models::Find(robot); Near(Length(m->high - g->high) + Length(m->low - g->low), 0, 2e-3, (what + ": it has the same shape as from glTF").c_str()); double off = 0; const auto j = m->skeleton.Matrices(m->skeleton.Rest()); for (size_t i = 0; i < m->points.size(); i++) if (m->weights[i].part[0] > 0) { const Affine4 a = Skeleton::Mix(j, m->weights[i]); off = std::max(off, (double)Length(a.m * m->points[i] + a.t - m->points[i])); } Near(off, 0, 1e-3, (what + ": its skin rests").c_str());
    }
    error.clear(); Check(!ImportModel(fbx("steps", false, 1, 7400), o, none, notes, error) && error.find("Add Movements") != std::string::npos, "an FBX file with movements only says what to do with it"); error.clear(); Check(AddMovements(root + "/steps.fbx", name, notes, error), ("movements are added from FBX" + (error.empty() ? "" : ": " + error)).c_str()); if (auto* m = Models::Find(name)) same(*m, "steps", "added from FBX");
    { std::string whole, text; ReadTextFile(root + "/fbx7400.fbx", whole); ReadTextFile(root + "/fbx0.fbx", text); std::mt19937 dice(5); int read = 0; for (int i = 0; i < 60; i++) { std::string d = i % 3 == 2 ? text : whole; if (i % 2) d.resize(dice() % d.size()); else for (int k = 0; k < 6; k++) d[(i % 4 ? 27 : d.size() / 2) + dice() % (d.size() / 3)] = (char)dice(); FbxNode t; int v; std::string why; if (ReadFbxFile(d, t, v, why)) read++; else if (why.empty()) read = 1000; } Check(read < 1000, "damaged files are refused with a reason"); FbxNode t; int v; std::string why, old = whole; old[23] = (char)0xD4; old[24] = 0x17; Check(!ReadFbxFile(old, t, v, why) && why.find("6.1") != std::string::npos, "so are very old ones"); }

    // ---- in a scene
    { Scene s; Physics4D physics; auto run = [&](int n) { for (int i = 0; i < n; i++) { s.Update(1 / 60.0f); physics.Update(s, 1 / 60.0f); } }; auto* ground = s.Create("Ground"); ground->transform.position = { 0, -0.5f, 0, 0 }; ground->transform.scale = { 60, 1, 60, 10 }; ground->Add<Collider>();
      auto* p = s.Create("Player"); p->transform.position = { 0, 0.5f, 0, 0 }; auto* f = AddFigure(s, *p, name, 1.6f); auto* lamp = s.Create("Lamp", f); lamp->transform.position = Models::Find(name)->skeleton.Places(man.skeleton.Rest())[RightHand].t; lamp->transform.position.w = 0; lamp->Add<BoneAttachment>()->bone = RightHand; run(20); auto* a = f->Get<Animator>(); auto now = [&] { return a->body.layers.empty() ? std::string() : a->body.layers.back().clip; }; Check(now() == "Humanoid/Idle", "a figure that stands, stands"); Check(Dot(f->World().m * (man.skeleton.place.m * rig.axes.Col(2)), Vec4(0, 0, 1, 0)) > 0, "a player's figure faces forward");
      auto move = [&](Vec4 v, int n) { for (int i = 0; i < n; i++) { p->transform.position += v * (1 / 60.0f); run(1); } }; move({ 0, 0, 1.4f, 0 }, 40); Check(now() == "Humanoid/Walk", "it walks when it is moved"); const float forward = a->body.layers.back().speed; move({ 0, 0, 5, 0 }, 40); Check(now() == "Humanoid/Run", "it runs when it is fast"); move({ 0, 0, -1.4f, 0 }, 40); Check(now() == "Humanoid/Walk" && a->body.layers.back().speed < 0 && forward > 0, "backwards the steps go backwards"); move({ 0, 0, 0, 1.4f }, 40); Check(now() == "Humanoid/Walk", "it also walks along W"); p->transform.position.y = 4; run(20); Check(now() == "Humanoid/Jump", "in the air it jumps"); p->transform.position.y = 0.5f; run(20);
      Vec4 hand; const bool there = BonePlace(*f, RightHand, hand); Check(there && Length(hand - lamp->World().t) < 1e-3f, "what is attached to a hand stays there", Length(hand - lamp->World().t), 0); p->transform.position = { 0, 0.5f, 0, 0 }; run(2);
      WriteTextFile(root + "/assets/scripts/Pose.lua", "function start()\n self:play(\"Humanoid/Wave\")\n self:reach(\"left hand\", vec4(-0.35, 1.15, 0.3, 0))\n self:look(vec4(0, 1.3, 5, 0))\nend\nfunction update() hand = self:bone(\"Left Hand\") ok, why = pcall(function() self:bone(\"tail\") end) other, sorry = pcall(function() scene.find(\"Ground\"):look(vec4(0, 0, 0, 0)) end) if not ok and why:find(\"tail\") and not other and sorry:find(\"humanoid\") then game.score = 7 end end\n"); f->Add<LuaScript>()->script = "Pose.lua"; run(60); auto* lua = f->Get<LuaScript>(); Check(!lua->failed && s.score == 7, "scripts can use figures, and are told what is wrong"); Vec4 left; BonePlace(*f, LeftHand, left); Near(Length(left - Vec4(-0.35f, 1.15f, 0.3f, 0)), 0, 0.02, "a script can make a hand reach"); Check(now() == "Humanoid/Wave", "and play a movement, which is not interrupted");
      const std::string saved = s.Save().Dump(); Json j; Scene t; const bool read = Json::Parse(saved, j, error); if (read) t.Load(j); Check(read && t.Find(std::string("Lamp")) && t.Find(std::string("Lamp"))->Get<BoneAttachment>()->bone == RightHand && FigureOf(*t.Find(std::string("Player")))->Get<Humanoid>(), "scenes keep figures"); }
    // ---- things on any bone
    { Scene s; auto run = [&](int n) { for (int i = 0; i < n; i++) s.Update(1 / 60.0f); }; auto* f = Models::Place(s, name, nullptr, false); f->transform.position = { 1, 0, 2, 0.5f }; f->transform.scale = Vec4(1, 1, 1, 1) * 1.5f; const Model* m = BonesOf(*f); Check(m && BonePlaces(*f).size() == m->skeleton.bones.size(), "a figure shows its bones");
      const int hand = m->skeleton.human[RightHand]; auto thing = [&](const char* n, int bone, bool jump) { auto* o = s.Create(n); o->transform.position = { 3, 1, 1, 0 }; o->Add<Rigidbody>(); o->Add<Collider>(); Check(AttachToBone(s, *o, *f, bone, jump), (std::string(n) + " is attached").c_str()); return o; };
      auto* sword = thing("Sword", hand, true); Near(Length(sword->World().t - BonePlaces(*f)[hand].t), 0, 1e-4, "it can jump to the bone"); Check(sword->Get<Rigidbody>()->kinematic && sword->Get<Collider>()->isTrigger && sword->Get<BoneAttachment>()->other.empty(), "it neither falls nor pushes"); auto* far_ = thing("Far", hand, false); Near(Length(far_->World().t - Vec4(3, 1, 1, 0)), 0, 1e-4, "or stay where it is");
      if (auto* h = f->Get<Humanoid>()) h->automatic = false; auto* a = f->Get<Animator>(); a->modelClip = "Humanoid/Wave"; run(20); const Vec4 one = sword->World().t; Near(Length(one - BonePlaces(*f)[hand].t), 0, 1e-3, "and follows"); run(15); Check(Length(sword->World().t - one) > 1e-3f, "as the hand moves");
      const Vec4 place = f->World().t + Vec4(0, 2, 0, 0); auto* late = s.Create("Late"); late->transform.position = place; Check(AttachToBone(s, *late, *f, hand, false), "also in the middle of a movement"); s.Update(0); Near(Length(late->World().t - place), 0, 0.02, "without a jump"); const float apart = Length(late->World().t - sword->World().t); run(25); Near(Length(late->World().t - sword->World().t), apart, 0.01, "and stays on the same hand");
      Model tail = *m; tail.skeleton.bones.push_back({ "Tail", m->skeleton.human[Hips] }); const Model& t = tail; BoneAttachment named; named.other = "Tail"; Check(named.Find(t.skeleton) == (int)m->skeleton.bones.size() && named.Find(m->skeleton) < 0, "bones that are no part of a body go by their name");
      Check(!AttachToBone(s, *f, *f, hand, false) && !AttachToBone(s, *sword, *f, 9999, false) && !AttachToBone(s, *f, *sword, 0, false), "impossible attachments are refused"); DetachFromBone(*sword); Check(!sword->Get<BoneAttachment>() && sword->parent == f, "and can be let go"); }
    Assets::SetRoot(before); fs::remove_all(fs::u8path(root), ec);
}

// The interface of a game: places, clicking with everything, values and events.
static void TestUI() {
    Actions::SetProject(Actions::Defaults()); Scene s; s.gameInput = true; UI::Measure(s, 1920, 1080); const float dt = 1 / 60.0f; const float loud = Audio::Volume();
    auto make = [&](const char* type, const char* name, GameObject* in, int anchor, float x, float y, float w, float h) { auto* o = s.Create(name, in); auto* e = dynamic_cast<UIElement*>(o->Add(type)); e->anchor = anchor; e->x = x; e->y = y; e->width = w; e->height = h; return e; };
    auto rect = [&](UIElement* e) { for (auto& p : UI::Layout(s, s.ui.width)) if (p.element == e) return p.rect; return UIRect{ -1, -1, -1, -1 }; }; auto at = [&](UIElement* e, float x, float y, float w, float h, const char* what) { const UIRect r = rect(e); Check(r.x == x && r.y == y && r.w == w && r.h == h, what, r.x, x); };
    auto* corner = make("UIText", "Corner", nullptr, UIElement::BottomRight, -20, -10, 100, 50); at(corner, 1800, 1020, 100, 50, "the bottom right corner"); auto* wide = make("UIPanel", "Wide", nullptr, UIElement::Top, 30, 0, 0, 60); at(wide, 30, 0, 1860, 60, "no width: all of it, with a margin");
    auto* window = make("UIPanel", "Window", nullptr, UIElement::Center, 0, 0, 600, 400); auto* inner = make("UIText", "Inner", window->owner, UIElement::TopLeft, 10, 20, 100, 30); at(inner, 670, 360, 100, 30, "inside of another one");
    window->opacity = 0; Check(rect(inner).w == 100 && rect(window).w < 0, "an invisible one still holds others"); window->opacity = 0.5f; window->owner->active = false; Check(rect(inner).w < 0, "what is switched off hides what is in it"); window->owner->active = true;
    s.globals["lives"] = 3; s.globals["speed"] = 1.25f; s.score = 12; Check(UI::Fill(s, "a {lives} b {speed} {speed:1} {score} {none} {} {x") == "a 3 b 1.25 1.2 12 0 {} {x" || UI::Fill(s, "{speed:1}") == "1.3", ("values in a text: " + UI::Fill(s, "a {lives} b {speed} {speed:1} {score} {none} {} {x")).c_str()); Check(UI::Fill(s, "a\\nb") == "a\nb", "a new line in a text");
    UIBar bar; bar.value = "lives"; bar.max = 6; Check(bar.Fraction(s) == 0.5f, "a bar shows a value"); bar.max = 2; Check(bar.Fraction(s) == 1, "and stays inside"); bar.value = ""; bar.amount = -1; Check(bar.Fraction(s) == 0, "also below");

    // At an object: a bar in the middle of the picture, gone behind the camera and far along W.
    auto* eye = s.Create("Camera"); eye->Add<Camera>(); auto* enemy = s.Create("Enemy"); enemy->transform.position = { 0, 0, 5, 0 }; auto* life = make("UIBar", "Life", enemy, UIElement::Center, 0, 0, 100, 20); life->atObject = true; at(life, 910, 530, 100, 20, "above an object"); enemy->transform.position.z = -5; Check(rect(life).w < 0, "not behind the camera"); enemy->transform.position = { 0, 0, 5, 3 }; Check(rect(life).w < 0, "not where the object is out of sight along W"); enemy->transform.position = { 1, 1, 5, 0 }; Check(rect(life).x > 910 && rect(life).y < 530, "right and above");

    // Clicking.
    auto step = [&](const char* keys, float dx = 0, float dy = 0, int n = 1) { Input::Simulate(keys); Input::SimulateMouse(dx, dy); for (int i = 0; i < n; i++) { Input::NewFrame(nullptr); s.Update(dt); } }; step("", 0, 0, 2); Check(!s.ui.open && s.Playing(), "without buttons the game goes on");
    auto* a = dynamic_cast<UIButton*>(make("UIButton", "A", window->owner, UIElement::Top, 0, 50, 200, 60)); a->event = "clicked"; auto* b = dynamic_cast<UIButton*>(make("UIButton", "B", window->owner, UIElement::Top, 0, 150, 200, 60)); b->event = "second"; auto* sl = dynamic_cast<UISlider*>(make("UISlider", "S", window->owner, UIElement::Top, 0, 250, 240, 40)); sl->value = "power"; sl->min = 10; sl->max = 20; sl->start = 15; sl->event = "power"; auto* tg = dynamic_cast<UIToggle*>(make("UIToggle", "T", window->owner, UIElement::Top, 0, 320, 240, 40)); tg->value = "inverted";
    int clicks = 0, seconds = 0; float power = 0; s.On("clicked", nullptr, [&](const Json&) { clicks++; }); s.On("second", nullptr, [&](const Json&) { seconds++; }); s.On("power", nullptr, [&](const Json& v) { power = v.arr.empty() ? -1 : v.arr[0].FloatOr(-1); });
    step("[MouseLeft]"); step(""); Check(clicks == 0 && s.ui.open && !s.Playing(), "a menu holds the player"); Check(s.globals["power"] == 15 && s.globals["inverted"] == 0, "values exist from the start"); s.ui.keys = false; s.ui.x = 960; s.ui.y = 540;
    step("", 0, -120); Near(s.ui.y, 420, 0.01f, "the pointer moves"); Check(s.ui.over == a->owner->id, "it is over the button"); step("[MouseLeft]"); Check(clicks == 0 && s.ui.held == a->owner->id, "pressed"); step(""); Check(clicks == 1, "let go: clicked", clicks, 1); step("", 0, 0, 3); Check(clicks == 1, "once"); step("[MouseLeft]"); step("[MouseLeft]", 500, 0); step(""); Check(clicks == 1, "not when it was let go elsewhere");
    s.ui.x = 860; s.ui.y = 610; step("[MouseLeft]"); Near(s.globals["power"], 10, 0.01f, "a slider at its left end"); step("[MouseLeft]", 100, 300); Near(power, 15, 0.01f, "it follows the pointer, also outside"); step(""); s.ui.x = 860; s.ui.y = 680; step("[MouseLeft]"); step(""); Check(s.globals["inverted"] == 1, "a switch"); step("[MouseLeft]"); step(""); Check(s.globals["inverted"] == 0, "and back");
    s.ui.focus = 0; step("[PadKind=0][PadDown]"); Check(s.ui.keys && s.ui.focus == a->owner->id, "a gamepad starts at the first"); step("[PadKind=0]"); step("[PadKind=0][PadDown]"); Check(s.ui.focus == b->owner->id, "and goes down"); step("[PadKind=0][PadA]"); Check(seconds == 1, "and clicks", seconds, 1); step("[PadKind=0]"); step("[Down]"); Check(s.ui.focus == sl->owner->id, "arrow keys too"); step(""); s.globals["power"] = 15; step("[Right]"); Near(s.globals["power"], 15.5f, 0.01f, "sideways changes a slider"); step(""); step("[Up]", 0, 0, 40); Check(s.ui.focus == a->owner->id, "holding goes on to the end"); step("", 3, 0); Check(!s.ui.keys, "the mouse takes over");
    window->owner->active = false; step(""); Check(!s.ui.open && s.Playing(), "closed: the player walks again"); s.gameInput = false; window->owner->active = true; step("", 0, 0, 2); step("[Enter]"); Check(clicks == 1 && seconds == 1, "nothing is clicked while the game does not have the keys");

    // From Lua, and through saving.
    namespace fs = std::filesystem; const std::string before = Assets::Root(), root = (fs::temp_directory_path() / ("4dspace_ui_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).generic_u8string(); fs::create_directories(fs::u8path(root + "/scripts")); Assets::SetRoot(root);
    WriteTextFile(root + "/scripts/U.lua", "function start() game.open = ui.is_open() and 1 or 0 end\nfunction on_click() game.c = (game.c or 0) + 1 self:set('UIButton', 'Text', 'Again') ui.focus(self) end\nfunction on_change(v) game.v = v end\nfunction update() game.jump = input.down('Jump') and 1 or 0 game.space = input.down('Space') and 1 or 0 end\n");
    { Scene t; t.Load(s.Save()); auto* o = t.Find(std::string("A")); auto* z = t.Find(std::string("S")); Check(o && z && o->Get<UIButton>()->event == "clicked" && z->Get<UISlider>()->max == 20 && o->Get<UIButton>()->y == 50, "saved and loaded"); if (o && z) { for (auto* x : { o, z }) dynamic_cast<LuaScript*>(x->Add("LuaScript"))->script = "U.lua"; t.gameInput = true; Input::Simulate(""); Input::NewFrame(nullptr); t.Update(dt); t.Update(dt); UI::Click(t, *o->Get<UIButton>()); UI::Click(t, *z->Get<UISlider>(), 0.2f);
      Check(t.globals["c"] == 1 && o->Get<UIButton>()->text == "Again" && t.ui.focus == o->id, "on_click in Lua"); Near(t.globals["v"], 12, 0.01f, "on_change in Lua"); Check(t.globals["open"] == 1, "ui.is_open"); Input::Simulate("[Space]"); Input::NewFrame(nullptr); t.Update(dt); t.Update(dt); Check(t.globals["jump"] == 0 && t.globals["space"] == 1, "actions rest while a menu is open, keys do not"); } }
    Input::Simulate(""); Input::SimulateMouse(0, 0); Audio::SetVolume(loud); Assets::SetRoot(before); std::error_code ec; fs::remove_all(fs::u8path(root), ec);
}

// C++ scripts: names, the project that is written, and, where there is a compiler, compiling, loading, crashing and unloading.
static void TestCpp() {
    namespace fs = std::filesystem; const std::string before = Assets::Root(), root = (fs::temp_directory_path() / ("4dspace_cpp_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).generic_u8string(), dir = root + "/assets/scripts"; std::error_code ec; fs::create_directories(fs::u8path(dir + "/more"), ec); Assets::SetRoot(root + "/assets");
    for (const char* n : { "Door", "Big_Door2" }) Check(CppProject::GoodName(n), n); for (const char* n : { "", "2x", "a b", "class", "a-b", "Scene" }) Check(!CppProject::GoodName(n), n);

    // Components that do not exist keep everything they have.
    { Scene s; const std::string text = R"({"format":"4DSpace scene","version":1,"name":"L","objects":[{"id":5,"name":"O","active":true,"position":[0,0,0,0],"rotation":[0,0,0,0,0,0],"scale":[1,1,1,1],"components":[{"type":"NoSuchThing","enabled":true,"Speed":2.5,"List":[1,2]}],"children":[]}]})"; Json j; std::string e; Check(Json::Parse(text, j, e), "test scene"); s.Load(j); const std::string back = s.Save().Dump(); Check(back.find("NoSuchThing") != std::string::npos && back.find("2.5") != std::string::npos && back.find("List") != std::string::npos, "unknown components are kept"); }
    // Events, timers and messages without Lua.
    { Scene s; auto *a = s.Create("A"), *b = s.Create("B"); auto* c = a->Add<Light>(); int n = 0; float got = 0; s.On("x", c, [&](const Json& v) { n++; got = v.arr[0].FloatOr(0); }); s.On(*b, "x", c, [&](const Json&) { n += 100; }); Json v = Json::MakeArray(); v.arr.emplace_back(4.5); s.Fire("x", v); Check(n == 1 && got == 4.5f, "an event arrives"); s.Fire(*b, "x", v); Check(n == 101, "that of an object by itself", n, 101); bool rang = false; s.After(0.1f, c, [&] { rang = true; }); for (int i = 0; i < 4; i++) s.Update(1 / 60.0f); Check(!rang, "a timer waits"); for (int i = 0; i < 6; i++) s.Update(1 / 60.0f); Check(rang, "and rings"); a->destroyed = true; s.Update(1 / 60.0f); s.Fire("x", v); Check(n == 101, "nobody is called after its end", n, 101); }

    WriteTextFile(dir + "/more/Helper.h", "#pragma once\ninline float Twice(float v) { return v * 2; }\n"); WriteTextFile(dir + "/Door.cpp", "#include \"4DSpace.h\"\n#include \"more/Helper.h\"\n// SCRIPT(Nothing)\nstruct Door : Behaviour {\n    float speed = 3; std::string word = \"a\";\n    void Reflect(Visitor& v) override { v.Float(\"Speed\", speed); v.Text(\"Word\", word); }\n    void Start(Scene& s) override { s.globals[\"started\"] = Twice(speed); s.On(\"open\", this, [this, &s](const Json& a) { s.globals[\"opened\"] = NumberAt(a, 0); s.Fire(\"answer\", Arguments(Position())); }); }\n    void Update(Scene& s, float dt) override {\n        Move(Vec4(speed * dt, 0, 0, 0)); if (s.globals[\"crash\"] == 1) { int* p = nullptr; *p = 1; }\n        if (s.globals[\"crash\"] == 2) throw std::runtime_error(\"stuck\");\n    }\n};\nSCRIPT(Door)\n"); WriteTextFile(dir + "/more/New.cpp", CppProject::Template("Spin"));
    Check(CppProject::Files(root) == std::vector<std::string>({ "Door.cpp", "more/New.cpp" }) && CppProject::TypesIn(dir + "/Door.cpp") == std::vector<std::string>({ "Door" }), "scripts are found"); const std::string state = CppProject::State(root); Check(state == CppProject::State(root), "the state stays"); auto list = Code::Errors("a.cpp:3:5: error: no such thing\nC:/x/b.cpp(3,1): error C2065: 'y'\n3 errors", "C:/x"); Check(list.size() == 2, "errors of every compiler", (double)list.size(), 2);
    size_t guide = 0; { std::string text; if (ReadTextFile("docs/Cpp.md", text)) for (size_t p = 0; (p = text.find("```cpp", p)) != std::string::npos; p += 6) { const size_t end = text.find("```", p + 6); WriteTextFile(dir + "/Guide" + std::to_string(guide++) + ".cpp", text.substr(p + 6, end - p - 6)); p = end; } }        // the examples of the guide have to compile
    std::string e; Code::Builder::Steps steps; if (!CppProject::Steps(root, false, steps, e)) { printf("  no compiler here (%s), so nothing was compiled\n", e.c_str()); Assets::SetRoot(before); fs::remove_all(fs::u8path(root), ec); return; }
    Code::Builder build; auto compile = [&](std::string& log) { bool ok = false; if (!build.Run(root, CppProject::Work(root), steps, e)) { log = e; return false; } while (!build.Poll(ok, log)) std::this_thread::sleep_for(std::chrono::milliseconds(20)); return ok; }; std::string log; const bool made = compile(log); Check(made, ("scripts compile, the template too: " + (made ? "" : log.substr(0, 1500))).c_str());
    const size_t types = ComponentTypes().size(), fromGuide = guide; auto load = [&](const char* name) { const std::string copy = root + "/" + name; fs::copy_file(fs::u8path(CppProject::Library(root, false)), fs::u8path(copy), ec); return CppScripts::Load(copy, e); };
    if (made && load("1.dll")) {
        Check(CppScripts::Types().size() == 2 + fromGuide && ComponentTypes().size() == types + 2 + fromGuide, "both are components now"); Scene s; auto* o = s.Create("O"); auto* c = o->Add("Door"); Check(c != nullptr && std::string(c->TypeName()) == "Door", "it can be added"); Vec4 where; s.On("answer", nullptr, [&](const Json& a) { if (!a.arr.empty()) if (auto* v = a.arr[0].Find("v")) where.x = v->arr[0].FloatOr(0); }); std::string saved = s.Save().Dump(); Check(saved.find("\"Word\"") != std::string::npos, "its values are saved");
        std::string problem; auto run = [&] { return CppScripts::Guarded([&] { for (int i = 0; i < 30; i++) s.Update(1 / 60.0f); }, problem); }; Check(run(), "it runs"); Near(o->transform.position.x, 1.5f, 1e-3f, "it moves"); Check(s.globals["started"] == 6, "with a function from a header"); Json v = Json::MakeArray(); v.arr.emplace_back(8); s.Fire("open", v); Check(s.globals["opened"] == 8, "it hears events"); Near(where.x, 1.5f, 1e-3f, "and sends them");
        s.globals["crash"] = 1; if (true) { Check(!run() && problem.find("assets/scripts/Door.cpp(9)") != std::string::npos && problem.find("null") != std::string::npos, ("a crash is caught: " + problem).c_str()); } s.globals["crash"] = 2; Check(!run() && problem.find("stuck") != std::string::npos && problem.find("Door.cpp(10)") != std::string::npos, ("and an exception: " + problem).c_str()); s.globals["crash"] = 0; Check(run(), "everything goes on after it");
        saved = s.Save().Dump(); s.Clear(); CppScripts::Unload(); Check(ComponentTypes().size() == types && !CppScripts::Loaded(), "unloaded"); Json j; Json::Parse(saved, j, e); s.Load(j); Check(s.Save().Dump() == saved, "without it the scene stays the same"); Check(load("2.dll"), "loaded again"); s.Load(j); auto* d = s.Find(std::string("O")); Check(d && std::string(d->components[0]->TypeName()) == "Door", "and it is itself again"); s.Clear(); CppScripts::Unload();
    } else if (made) Check(false, ("the library loads: " + e).c_str());
    WriteTextFile(dir + "/Door.cpp", "#include \"4DSpace.h\"\nint x = y;\n"); Check(!compile(log), "mistakes are noticed"); const auto errors = Code::Errors(log, root); Check(!errors.empty() && Code::FromMessage(root, errors[0], "assets/scripts/").line == 2, "with their line"); Assets::SetRoot(before); fs::remove_all(fs::u8path(root), ec);
}

int RunSelfTest(const std::string& group) {
    bool all = group.empty(), known = all;
    auto want = [&](const char* n) { bool w = all || group == n; known |= w; return w; };
    if (want("math")) TestMath();
    if (want("mesh")) TestMeshes();
    if (want("physics")) TestPhysics();
    if (want("convex")) TestConvex(7);
    if (group == "convex2") { known = true; TestConvex(99); }   // same checks, other random pairs
    if (group == "convex3") { known = true; TestConvex(12345); }
    if (want("rest")) TestRest();
    if (want("query")) TestQueries();
    if (want("player")) { TestPlayers(); TestBumps(); }
    if (want("input")) { TestInput(); TestInputEvents(); }
    if (want("vr")) TestVR();
    if (want("shader")) TestShaders();
    for (int i = 1; i <= 3; i++) if (want(i == 1 ? "graph" : i == 2 ? "graph2" : "graph3")) TestGraphs(i);
    for (int i = 0; i < 4; i++) if (want(("hits" + std::to_string(i + 1)).c_str())) TestCollisions(i);
    for (int i = 0; i < 3; i++) if (want(("models" + std::to_string(i + 1)).c_str())) TestModels(i);
    if (want("anim")) TestAnimations();
    if (want("sound")) TestSounds();
    if (want("ui")) TestUI();
    if (want("cpp")) TestCpp();
    if (want("script")) TestResults();
    if (want("script")) TestReference();
    if (want("whole")) TestWhole();
    for (int i = 0; i < 3; i++) if (want(i == 0 ? "net" : i == 1 ? "net2" : "net3")) TestNet(i);
    if (want("doors")) TestDoors();
    if (want("human")) TestHumanoids();
    if (group == "sounddevice") { known = true; TestSoundDevice(); }
    if (want("glsl")) TestGlsl();
    if (want("particles")) TestParticles();
    if (want("script")) TestScripts();
    if (want("scene")) TestScene();
    if (!known) { printf("Unknown test group '%s'\n", group.c_str()); return 2; }
    printf("\n%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
    return failures ? 1 : 0;
}
