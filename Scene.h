// scene.h - Forge demo scene. Plain C++17, no Windows or graphics dependencies, so it can be unit tested.
// Convention: every triangle is wound counter-clockwise when seen from outside (right-handed normal points outward).
#pragma once
#include "loaders.h"
#include <vector>
#include <cstdint>
#include <cmath>

struct Vtx { float p[3]; float n[3]; float c[4]; };   // c = rgb color + material id in w
enum { M_OBJ = 0, M_FLOOR = 1, M_PLASTER = 2, M_METAL = 3, M_MIRROR = 4, M_MARBLE = 5 };
static const float kG = -1.6f;          // floor height
static const float kMirrorZ = -9.35f;   // front face of the mirror and metal walls
static const float kWallX0 = -2.8f, kWallX1 = 8.8f, kWallH = 4.4f;   // x range of the mirror + metal wall, wall height
struct Emitter { float x, y, z; int type; int count; bool over; };
struct SceneOut { std::vector<Vtx> vs; std::vector<uint32_t> ix; uint32_t objIdx = 0; Emitter em[5]; };

inline void PV(std::vector<Vtx>& vs, float x, float y, float z, float nx, float ny, float nz, const float* c, float m) {
  Vtx v; v.p[0] = x; v.p[1] = y; v.p[2] = z; v.n[0] = nx; v.n[1] = ny; v.n[2] = nz;
  v.c[0] = c[0]; v.c[1] = c[1]; v.c[2] = c[2]; v.c[3] = m; vs.push_back(v);
}
inline void Tri6(std::vector<uint32_t>& ix, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f) {
  uint32_t t[6] = {a, b, c, d, e, f}; ix.insert(ix.end(), t, t + 6);
}

inline void AddSphere(std::vector<Vtx>& vs, std::vector<uint32_t>& ix, float cx, float cy, float cz, float r, const float* c, float m, int la, int lo) {
  uint32_t base = (uint32_t)vs.size();
  for (int i = 0; i <= la; i++) {
    float th = 3.14159265f * i / la, st = sinf(th), ct = cosf(th);
    for (int j = 0; j <= lo; j++) { float ph = 6.2831853f * j / lo, nx = st * cosf(ph), nz = st * sinf(ph); PV(vs, cx + r * nx, cy + r * ct, cz + r * nz, nx, ct, nz, c, m); }
  }
  for (int i = 0; i < la; i++) for (int j = 0; j < lo; j++) {
    uint32_t a = base + (uint32_t)(i * (lo + 1) + j), b = a + (uint32_t)lo + 1;
    Tri6(ix, a, a + 1, b, a + 1, b + 1, b);
  }
}

// cy = bottom of the cylinder. Open at the bottom (never seen), capped on top.
inline void AddCylinder(std::vector<Vtx>& vs, std::vector<uint32_t>& ix, float cx, float cy, float cz, float r, float h, const float* c, float m, int n) {
  uint32_t base = (uint32_t)vs.size();
  for (int j = 0; j <= n; j++) {
    float a = 6.2831853f * j / n, cs = cosf(a), sn = sinf(a);
    PV(vs, cx + r * cs, cy, cz + r * sn, cs, 0.f, sn, c, m); PV(vs, cx + r * cs, cy + h, cz + r * sn, cs, 0.f, sn, c, m);
  }
  for (int j = 0; j < n; j++) { uint32_t a = base + (uint32_t)(j * 2); Tri6(ix, a, a + 1, a + 2, a + 1, a + 3, a + 2); }
  uint32_t cc = (uint32_t)vs.size(); PV(vs, cx, cy + h, cz, 0.f, 1.f, 0.f, c, m);
  for (int j = 0; j <= n; j++) { float a = 6.2831853f * j / n; PV(vs, cx + r * cosf(a), cy + h, cz + r * sinf(a), 0.f, 1.f, 0.f, c, m); }
  for (int j = 0; j < n; j++) { uint32_t t[3] = {cc, cc + 2 + (uint32_t)j, cc + 1 + (uint32_t)j}; ix.insert(ix.end(), t, t + 3); }
}

// (cx,cy,cz) = center. yaw rotates around the y axis.
inline void AddBox(std::vector<Vtx>& vs, std::vector<uint32_t>& ix, float cx, float cy, float cz, float sx, float sy, float sz, float yaw, const float* c, float m) {
  float cs = cosf(yaw), sn = sinf(yaw), S3[3] = {sx, sy, sz};
  const int U[4] = {-1, 1, 1, -1}, V[4] = {-1, -1, 1, 1};
  for (int a = 0; a < 3; a++) for (int s = -1; s <= 1; s += 2) {
    uint32_t base = (uint32_t)vs.size(); int b = (a + 1) % 3, d = (a + 2) % 3;
    for (int k = 0; k < 4; k++) {
      float p[3], nn[3] = {0.f, 0.f, 0.f};
      p[a] = s * 0.5f * S3[a]; p[b] = U[k] * 0.5f * S3[b]; p[d] = V[k] * 0.5f * S3[d]; nn[a] = (float)s;
      PV(vs, cx + p[0] * cs + p[2] * sn, cy + p[1], cz - p[0] * sn + p[2] * cs, nn[0] * cs + nn[2] * sn, nn[1], -nn[0] * sn + nn[2] * cs, c, m);
    }
    if (s > 0) Tri6(ix, base, base + 1, base + 2, base, base + 2, base + 3);
    else       Tri6(ix, base, base + 2, base + 1, base, base + 3, base + 2);
  }
}

// Torus knot, normalized to radius 1.5 around the origin. Smooth outward normals.
inline void AddKnot(int S, int K, std::vector<Vtx>& vs, std::vector<uint32_t>& ix) {
  auto f = [](double t, double o[3]) { double r = cos(3 * t) + 2; o[0] = r * cos(2 * t); o[1] = sin(3 * t); o[2] = r * sin(2 * t); };
  auto nrm = [](double a[3]) { double l = sqrt(a[0]*a[0] + a[1]*a[1] + a[2]*a[2]); if (l == 0) l = 1; a[0] /= l; a[1] /= l; a[2] /= l; };
  auto crs = [](const double a[3], const double b[3], double o[3]) { o[0] = a[1]*b[2]-a[2]*b[1]; o[1] = a[2]*b[0]-a[0]*b[2]; o[2] = a[0]*b[1]-a[1]*b[0]; };
  const double TAU = 6.283185307179586;
  uint32_t base = (uint32_t)vs.size(); vs.resize(base + (size_t)S * K);
  for (int i = 0; i < S; i++) {
    double t = i / (double)S * TAU, c[3], c2[3], T[3], w[3] = {0, 1, 0.3}, N[3], B[3];
    f(t, c); f(t + 0.001, c2); for (int k = 0; k < 3; k++) T[k] = c2[k] - c[k]; nrm(T);
    crs(T, w, N); nrm(N); crs(T, N, B);
    for (int j = 0; j < K; j++) {
      double a = j / (double)K * TAU, ca = cos(a), sa = sin(a);
      Vtx& v = vs[base + (size_t)i * K + j];
      for (int k = 0; k < 3; k++) { double d = N[k] * ca + B[k] * sa; v.p[k] = (float)(c[k] + d * 0.42); v.n[k] = (float)d; }
      v.c[0] = 0.85f; v.c[1] = 0.42f; v.c[2] = 0.20f; v.c[3] = (float)M_OBJ;
    }
  }
  float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
  for (size_t q = base; q < vs.size(); q++) for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], vs[q].p[k]); hi[k] = std::max(hi[k], vs[q].p[k]); }
  float ce[3] = {(lo[0]+hi[0])/2, (lo[1]+hi[1])/2, (lo[2]+hi[2])/2}, m = 0;
  for (size_t q = base; q < vs.size(); q++) m = std::max(m, sqrtf((vs[q].p[0]-ce[0])*(vs[q].p[0]-ce[0]) + (vs[q].p[1]-ce[1])*(vs[q].p[1]-ce[1]) + (vs[q].p[2]-ce[2])*(vs[q].p[2]-ce[2])));
  float sc = 1.5f / m;
  for (size_t q = base; q < vs.size(); q++) for (int k = 0; k < 3; k++) vs[q].p[k] = (vs[q].p[k] - ce[k]) * sc;
  for (int i = 0; i < S; i++) for (int j = 0; j < K; j++) {
    uint32_t a = base + (uint32_t)(i * K + j), b = base + (uint32_t)(((i + 1) % S) * K + j);
    uint32_t cc = base + (uint32_t)(((i + 1) % S) * K + (j + 1) % K), d = base + (uint32_t)(i * K + (j + 1) % K);
    Tri6(ix, a, cc, b, a, d, cc);
  }
}

// Scale an imported model to ~3.2 units and stand it on the floor at the origin. Fixes triangle winding using the vertex normals.
inline void AddModel(const MeshData& md, std::vector<Vtx>& vs, std::vector<uint32_t>& ix) {
  size_t n = md.p.size() / 3; float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
  for (size_t v = 0; v < n; v++) for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], md.p[v*3+k]); hi[k] = std::max(hi[k], md.p[v*3+k]); }
  float ext = std::max(hi[0]-lo[0], std::max(hi[1]-lo[1], hi[2]-lo[2])); float sc = 3.2f / (ext > 0.f ? ext : 1.f);
  float cx = (lo[0]+hi[0])*0.5f, cz = (lo[2]+hi[2])*0.5f; uint32_t base = (uint32_t)vs.size();
  for (size_t v = 0; v < n; v++) {
    Vtx t; t.p[0] = (md.p[v*3]-cx)*sc; t.p[1] = (md.p[v*3+1]-lo[1])*sc + kG; t.p[2] = (md.p[v*3+2]-cz)*sc;
    for (int k = 0; k < 3; k++) { t.n[k] = md.n[v*3+k]; t.c[k] = md.c[v*3+k]; } t.c[3] = (float)M_OBJ; vs.push_back(t);
  }
  for (size_t i = 0; i + 2 < md.idx.size(); i += 3) {
    uint32_t a = md.idx[i], b = md.idx[i+1], c = md.idx[i+2];
    if (a >= n || b >= n || c >= n) continue;
    const float *A = &md.p[a*3], *B = &md.p[b*3], *C = &md.p[c*3], *Na = &md.n[a*3], *Nb = &md.n[b*3], *Nc = &md.n[c*3];
    float ux = B[0]-A[0], uy = B[1]-A[1], uz = B[2]-A[2], wx = C[0]-A[0], wy = C[1]-A[1], wz = C[2]-A[2];
    float gx = uy*wz-uz*wy, gy = uz*wx-ux*wz, gz = ux*wy-uy*wx;
    float d = gx*(Na[0]+Nb[0]+Nc[0]) + gy*(Na[1]+Nb[1]+Nc[1]) + gz*(Na[2]+Nb[2]+Nc[2]);
    if (d < 0.f) std::swap(b, c);
    ix.push_back(base + a); ix.push_back(base + b); ix.push_back(base + c);
  }
}

// The floor is a graded grid (fine near the origin, coarse far away) instead of two huge triangles:
// interpolating world positions across a 6000-unit triangle loses float precision and makes texture edges jitter.
inline void AddGround(std::vector<Vtx>& vs, std::vector<uint32_t>& ix) {
  const int N = 24; const float R = 3000.f, y = kG - 0.003f;   // slightly below kG so object bottoms never z-fight
  const float gc[3] = {0.f, 0.f, 0.f};
  auto coord = [&](int k) { float t = (float)abs(k) / N, v = t * t * t * R; return k < 0 ? -v : v; };
  uint32_t base = (uint32_t)vs.size();
  for (int j = -N; j <= N; j++) for (int i = -N; i <= N; i++) PV(vs, coord(i), y, coord(j), 0, 1, 0, gc, (float)M_FLOOR);
  auto id = [&](int i, int j) { return base + (uint32_t)((j + N) * (2 * N + 1) + (i + N)); };
  for (int j = -N; j < N; j++) for (int i = -N; i < N; i++) {
    uint32_t a = id(i, j), b = id(i + 1, j), c = id(i + 1, j + 1), d = id(i, j + 1);
    Tri6(ix, a, c, b, a, d, c);
  }
}

// The showroom: centerpiece, five pedestals (one per particle effect), props, and three wall materials.
inline void BuildScene(SceneOut& o, int S, int K, int extra, const MeshData* model) {
  auto& vs = o.vs; auto& ix = o.ix; vs.clear(); ix.clear();
  const float G = kG;
  if (model) AddModel(*model, vs, ix); else AddKnot(S, K, vs, ix);
  const float P[6][3] = {{0.85f,0.42f,0.20f},{0.20f,0.55f,0.85f},{0.30f,0.75f,0.40f},{0.90f,0.80f,0.30f},{0.80f,0.30f,0.45f},{0.88f,0.88f,0.90f}};
  const float marble[3] = {0.93f, 0.92f, 0.90f}, plaster[3] = {0.82f, 0.80f, 0.76f}, steel[3] = {0.80f, 0.81f, 0.84f}, mirror[3] = {0.9f, 0.9f, 0.9f};
  // pillars flanking the walls
  const float pil[4][2] = {{-9.8f,-9.5f},{9.8f,-9.5f},{-9.8f,2.f},{9.8f,2.f}};
  for (int i = 0; i < 4; i++) AddCylinder(vs, ix, pil[i][0], G, pil[i][1], 0.45f, 3.4f, P[5], (float)M_MARBLE, 32);
  // five pedestals on an arc in front of the centerpiece, one per particle effect
  const float ang[5] = {-50.f, -25.f, 0.f, 25.f, 50.f}; const int type[5] = {0, 1, 2, 3, 4}; const int cnt[5] = {2200, 450, 2600, 3000, 300}; const bool over[5] = {false, true, false, true, false};
  for (int k = 0; k < 5; k++) {
    float a = ang[k] * 3.14159265f / 180.f, px = 5.f * sinf(a), pz = 5.f * cosf(a);
    AddCylinder(vs, ix, px, G, pz, 0.95f, 0.18f, marble, (float)M_MARBLE, 40);
    AddCylinder(vs, ix, px, G + 0.18f, pz, 0.68f, 0.75f, marble, (float)M_MARBLE, 40);
    AddCylinder(vs, ix, px, G + 0.93f, pz, 0.85f, 0.10f, marble, (float)M_MARBLE, 40);
    o.em[k].x = px; o.em[k].y = G + 1.05f; o.em[k].z = pz; o.em[k].type = type[k]; o.em[k].count = cnt[k]; o.em[k].over = over[k];
  }
  // props behind the centerpiece
  const float sp[4][2] = {{-4.5f,-4.0f},{-1.8f,-6.2f},{2.4f,-5.4f},{5.0f,-3.2f}};
  for (int i = 0; i < 4; i++) AddSphere(vs, ix, sp[i][0], G + 0.7f, sp[i][1], 0.7f, P[1 + i % 5], (float)M_OBJ, 20, 40);
  const float bx[4][3] = {{-6.5f,-1.5f,0.4f},{6.5f,-0.5f,1.1f},{-2.8f,-2.8f,0.8f},{3.0f,-2.2f,0.2f}};
  for (int i = 0; i < 4; i++) AddBox(vs, ix, bx[i][0], G + 0.6f, bx[i][1], 1.2f, 1.2f, 1.2f, bx[i][2], P[1 + (i + 2) % 5], (float)M_OBJ);
  // three walls: plain plaster, brushed metal, mirror (with a metal frame)
  const float wz = -9.5f, wh = kWallH, ww = 5.6f;
  AddBox(vs, ix, -6.f, G + wh / 2, wz, ww, wh, 0.3f, 0.f, plaster, (float)M_PLASTER);
  AddBox(vs, ix, 6.f, G + wh / 2, wz, ww, wh, 0.3f, 0.f, steel, (float)M_METAL);
  AddBox(vs, ix, 0.f, G + wh / 2, wz, ww, wh, 0.3f, 0.f, mirror, (float)M_MIRROR);
  AddBox(vs, ix, 0.f, G + wh - 0.07f, wz, ww, 0.14f, 0.36f, 0.f, steel, (float)M_METAL);
  AddBox(vs, ix, 0.f, G + 0.07f, wz, ww, 0.14f, 0.36f, 0.f, steel, (float)M_METAL);
  AddBox(vs, ix, -ww / 2 + 0.07f, G + wh / 2, wz, 0.14f, wh - 0.28f, 0.36f, 0.f, steel, (float)M_METAL);
  AddBox(vs, ix, ww / 2 - 0.07f, G + wh / 2, wz, 0.14f, wh - 0.28f, 0.36f, 0.f, steel, (float)M_METAL);
  // random extra props (stress test), kept in front of the walls and clear of the pedestals
  uint32_t seed = 12345u; auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) / 16777216.0f; };
  for (int i = 0; i < extra; i++) {
    float x = -8.5f + 17.f * rnd(), z = -8.3f + 6.8f * rnd(), s = 0.25f + 0.35f * rnd(), yaw = 6.28f * rnd();
    if (x * x + z * z < 7.8f) continue;
    if (i & 1) AddSphere(vs, ix, x, G + s, z, s, P[1 + i % 5], (float)M_OBJ, 10, 18); else AddBox(vs, ix, x, G + s, z, 2 * s, 2 * s, 2 * s, yaw, P[1 + i % 5], (float)M_OBJ);
  }
  o.objIdx = (uint32_t)ix.size();
  AddGround(vs, ix);
}

// Polished stone tile texture: ONE tile in S x S pixels (the shader repeats it, flips it per tile and tints each tile).
// RGBA8: color is sRGB, alpha is roughness (grout is rough, the tile surface is polished).
inline void GenFloorTexture(std::vector<uint8_t>& px, int S) {
  px.assign((size_t)S * S * 4, 255);
  auto hash = [](int x, int y, uint32_t s) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + s * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; return (float)((h ^ (h >> 16)) & 0xFFFFFFu) / 16777216.0f; };
  auto vnoise = [&](float x, float y, uint32_t s) {
    int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi; fx = fx*fx*(3 - 2*fx); fy = fy*fy*(3 - 2*fy);
    float a = hash(xi, yi, s), b = hash(xi + 1, yi, s), c = hash(xi, yi + 1, s), d = hash(xi + 1, yi + 1, s);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
  };
  auto fbm = [&](float x, float y, uint32_t s) { float v = 0, a = 0.5f; for (int o = 0; o < 4; o++) { v += a * vnoise(x, y, s + (uint32_t)o * 17u); x *= 2; y *= 2; a *= 0.5f; } return v; };
  const int grout = std::max(3, S / 146), bevel = std::max(2, S / 200);
  for (int y = 0; y < S; y++) for (int x = 0; x < S; x++) {
    float u = (float)x / S, v = (float)y / S;
    float n = fbm(u * 6.f, v * 6.f, 3);                                   // soft cloudy variation
    float vein = fabsf(sinf((u * 9.f + v * 5.f) * 6.2831853f * 0.5f + fbm(u * 4.f, v * 4.f, 9) * 5.f));
    vein = powf(1.0f - vein, 9.0f) * 0.10f;                                // faint veins
    float sp = (hash(x, y, 11) - 0.5f) * 0.03f;                            // fine speckle
    float c[3] = {0.66f, 0.64f, 0.60f};
    for (int q = 0; q < 3; q++) c[q] = c[q] * (0.93f + 0.14f * n) * (1.0f - vein) + sp;
    int e = std::min(std::min(x, y), std::min(S - 1 - x, S - 1 - y)); float rough = 0.20f + 0.08f * n;
    if (e < grout) { c[0] = 0.17f; c[1] = 0.16f; c[2] = 0.15f; rough = 0.92f; }
    else if (e < grout + bevel) { float b = 1.0f + 0.08f * (1.0f - (float)(e - grout) / (float)bevel); for (int q = 0; q < 3; q++) c[q] *= b; }
    uint8_t* o = &px[((size_t)y * S + x) * 4];
    for (int q = 0; q < 3; q++) o[q] = (uint8_t)(std::min(1.f, std::max(0.f, c[q])) * 255.f + 0.5f);
    o[3] = (uint8_t)(std::min(1.f, std::max(0.f, rough)) * 255.f + 0.5f);
  }
}
