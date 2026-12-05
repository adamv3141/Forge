// scene_tests.cpp - checks that run without a GPU: geometry, math, culling, shadow coverage, model importers.
// Build and run:  g++ -std=c++17 -O1 scene_tests.cpp -o scene_tests && ./scene_tests
#include "scene.h"
#include "gmath.h"
#include <cstdio>
static int fails = 0;
#define EXPECT(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } else printf("ok:   %s\n", msg); } while (0)

static void WriteFile(const char* name, const char* text) { FILE* f = fopen(name, "wb"); fwrite(text, 1, strlen(text), f); fclose(f); }

int main() {
  // ---- scene geometry
  SceneOut a; BuildScene(a, 300, 250, 800, nullptr);
  size_t nv = a.vs.size(), wrong = 0, badWind = 0; float maxCell = 0; bool idxOk = true;
  for (auto i : a.ix) if (i >= nv) idxOk = false;
  for (size_t t = 0; t < a.ix.size() / 3; t++) {
    const Vtx &p = a.vs[a.ix[t*3]], &q = a.vs[a.ix[t*3+1]], &r = a.vs[a.ix[t*3+2]];
    float ux = q.p[0]-p.p[0], uy = q.p[1]-p.p[1], uz = q.p[2]-p.p[2], wx = r.p[0]-p.p[0], wy = r.p[1]-p.p[1], wz = r.p[2]-p.p[2];
    float gx = uy*wz-uz*wy, gy = uz*wx-ux*wz, gz = ux*wy-uy*wx, area = 0.5f * sqrtf(gx*gx + gy*gy + gz*gz);
    if (t >= a.objIdx / 3) {   // the floor
      if (gy <= 0) wrong++;
      float ext = std::max(std::max(fabsf(ux), fabsf(wx)), std::max(fabsf(uz), fabsf(wz)));
      if (fabsf(p.p[0]) < 14 && fabsf(p.p[2]) < 14) maxCell = std::max(maxCell, ext);
    } else if (area > 1e-5f && gx*(p.n[0]+q.n[0]+r.n[0]) + gy*(p.n[1]+q.n[1]+r.n[1]) + gz*(p.n[2]+q.n[2]+r.n[2]) < 0) badWind++;
  }
  EXPECT(idxOk, "all indices valid");
  EXPECT(badWind == 0, "every object triangle is wound counter-clockwise (faces outward)");
  EXPECT(wrong == 0, "every floor triangle faces up");
  EXPECT(maxCell < 14.f, "no huge floor triangles near the scene");
  // ---- projection conventions
  float eye[3] = {0, 1.4f, 10.5f}, fwd[3] = {0, sinf(-0.12f), -cosf(-0.12f)};
  Mat vp = Mul(Persp(16.f / 9.f), LookAt(eye, fwd)); float c[4];
  ProjectPt(vp, 0, 0, 0, c); EXPECT(c[3] > 0 && fabsf(c[0] / c[3]) < 0.01f && fabsf(c[1] / c[3]) < 1.f, "point ahead projects near the screen center");
  ProjectPt(vp, 0, 1.4f, 20, c); EXPECT(c[3] < 0, "point behind the camera has w < 0");
  ProjectPt(vp, 3, 0, 0, c); EXPECT(c[0] / c[3] > 0, "+x appears on the right");
  ProjectPt(vp, 0, 3, 0, c); EXPECT(c[1] / c[3] > 0, "up appears higher on screen");
  // ---- mirror reflection matrix and screen rectangle
  Mat vpr = Mul(vp, ReflectZ(kMirrorZ)); float c1[4], c2[4];
  ProjectPt(vpr, 1.f, 0.5f, 2.f, c1); ProjectPt(vp, 1.f, 0.5f, 2.f * kMirrorZ - 2.f, c2);
  EXPECT(fabsf(c1[0]/c1[3] - c2[0]/c2[3]) < 1e-4f && fabsf(c1[1]/c1[3] - c2[1]/c2[3]) < 1e-4f, "reflected view-projection equals projecting the mirrored point");
  float pts[4][3] = {{kWallX0, kG, kMirrorZ}, {kWallX1, kG, kMirrorZ}, {kWallX0, kG + kWallH, kMirrorZ}, {kWallX1, kG + kWallH, kMirrorZ}}; int rc[4];
  EXPECT(ProjectRect(vp, pts, 4, 1280, 720, 4, rc) && rc[2] > rc[0] && rc[3] > rc[1], "mirror rectangle is visible from the default camera");
  float fwdB[3] = {0, 0, 1}; Mat vpB = Mul(Persp(16.f / 9.f), LookAt(eye, fwdB));
  EXPECT(!ProjectRect(vpB, pts, 4, 1280, 720, 4, rc), "mirror rectangle is empty when looking away");
  // ---- frustum culling of the five particle emitters
  float pl[6][4]; Frustum(vp, pl); int seen = 0;
  for (int k = 0; k < 5; k++) if (SphereVisible(pl, a.em[k].x, a.em[k].y + 1.4f, a.em[k].z, 2.5f)) seen++;
  EXPECT(seen == 5, "all five pedestals are visible from the default camera");
  Frustum(vpB, pl); seen = 0;
  for (int k = 0; k < 5; k++) if (SphereVisible(pl, a.em[k].x, a.em[k].y + 1.4f, a.em[k].z, 2.5f)) seen++;
  EXPECT(seen == 0, "no pedestal is visible when looking away");
  // ---- the sun's shadow map must contain every object at every sun direction
  float worstXY = 0, zmin = 1e9f, zmax = -1e9f;
  for (int ai = 0; ai < 24; ai++) for (int ei = 0; ei < 8; ei++) {
    float az = ai * 6.2831853f / 24, el = 0.15f + ei * (1.45f - 0.15f) / 7, ce = cosf(el), Ld[3] = {ce * sinf(az), sinf(el), ce * cosf(az)};
    float le[3] = {Ld[0]*30.f, Ld[1]*30.f, Ld[2]*30.f - 2.5f}, lf[3] = {-Ld[0], -Ld[1], -Ld[2]}; Mat lvp = Mul(Ortho(13.5f, 0.1f, 60.f), LookAt(le, lf));
    for (uint32_t i = 0; i < a.objIdx; i += 7) { const Vtx& v = a.vs[a.ix[i]]; float o[4]; ProjectPt(lvp, v.p[0], v.p[1], v.p[2], o);
      worstXY = std::max(worstXY, std::max(fabsf(o[0]/o[3]), fabsf(o[1]/o[3]))); zmin = std::min(zmin, o[2]/o[3]); zmax = std::max(zmax, o[2]/o[3]); }
  }
  EXPECT(worstXY < 1.0f && zmin > 0 && zmax < 1, "every object fits inside the shadow map at every sun direction");
  // ---- floor texture
  std::vector<uint8_t> px; GenFloorTexture(px, 512); size_t dark = 0; for (size_t i = 0; i < px.size(); i += 4) if (px[i] + px[i+1] + px[i+2] == 0) dark++;
  EXPECT(px.size() == 512u * 512u * 4u && dark == 0, "floor texture is generated");
  // ---- model importers
  WriteFile("forge_t.mtl", "newmtl red\nKd 1 0 0\nnewmtl blue\nKd 0 0 1\n");
  WriteFile("forge_t.obj", "mtllib forge_t.mtl\nv -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\nv -1 -1 1\nv 1 -1 1\nv 1 1 1\nv -1 1 1\nusemtl red\nf 1 2 3 4\nf 5 8 7 6\nusemtl blue\nf 1/1 5/2 6/3 2/4\nf 2//1 6//1 7//1 3//1\nf -4 -3 -2 -1\n");
  MeshData m; std::string err;
  EXPECT(LoadModel("forge_t.obj", m, err) && m.idx.size() / 3 == 10, "OBJ with quads and materials loads (10 triangles)");
  EXPECT(m.c[0] > 0.9f && m.c[m.c.size() - 1] > 0.9f, "OBJ material colors are applied");
  WriteFile("forge_t.stl", "solid t\nfacet normal 0 0 1\n outer loop\n vertex 0 0 0\n vertex 1 0 0\n vertex 0 1 0\n endloop\nendfacet\nendsolid t\n");
  EXPECT(LoadModel("forge_t.stl", m, err) && m.idx.size() == 3, "ASCII STL loads");
  WriteFile("forge_t.gltf", R"X({"asset": {"version": "2.0"}, "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}, "indices": 2}]}], "nodes": [{"mesh": 0}], "buffers": [{"byteLength": 108, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAACAPwAAgD8AAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAABAAIAAAACAAMA"}], "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 48}, {"buffer": 0, "byteOffset": 48, "byteLength": 48}, {"buffer": 0, "byteOffset": 96, "byteLength": 12}], "accessors": [{"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3"}, {"bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3"}, {"bufferView": 2, "componentType": 5123, "count": 6, "type": "SCALAR"}]})X");
  EXPECT(LoadModel("forge_t.gltf", m, err) && m.idx.size() == 6 && m.verts() == 4, "glTF with an embedded buffer loads (2 triangles)");
  { SceneOut s; BuildScene(s, 300, 250, 0, &m); bool ok = s.objIdx > 0; for (auto i : s.ix) if (i >= s.vs.size()) ok = false; EXPECT(ok, "a scene with an imported model is valid"); }
  EXPECT(!LoadModel("model.blend", m, err) && err.find("glTF") != std::string::npos, ".blend gives a helpful message");
  EXPECT(!LoadModel("model.fbx", m, err), "unsupported types are refused");
  remove("forge_t.mtl"); remove("forge_t.obj"); remove("forge_t.stl"); remove("forge_t.gltf");
  printf("%s (%d failures)\n", fails ? "SOME TESTS FAILED" : "ALL TESTS PASSED", fails);
  return fails ? 1 : 0;
}
