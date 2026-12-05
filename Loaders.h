// loaders.h - model import for Forge Lite. Plain C++17, no Windows or graphics dependencies.
// Supports: .obj (+ .mtl diffuse colors), .glb / .gltf (meshes, node transforms, base color factor), .stl (binary + ascii).
// Not supported: textures, skinning/animation, .blend, .fbx (export those to glTF/GLB from Blender or another tool).
#pragma once
#include <vector>
#include <string>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cctype>
#include <algorithm>
#include <unordered_map>
#include <initializer_list>

struct MeshData {
  std::vector<float> p, n, c;       // per vertex: position xyz, normal xyz, color rgb
  std::vector<uint32_t> idx;        // triangle list
  size_t verts() const { return p.size() / 3; }
};

inline bool ReadAll(const std::string& path, std::vector<uint8_t>& out) {
  FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  out.resize(n > 0 ? (size_t)n : 0);
  size_t r = out.empty() ? 0 : fread(out.data(), 1, out.size(), f);
  fclose(f); return r == out.size();
}
inline std::string DirOf(const std::string& p) { size_t k = p.find_last_of("/\\"); return k == std::string::npos ? "" : p.substr(0, k + 1); }
inline std::string ExtOf(const std::string& p) {
  size_t k = p.find_last_of('.'); if (k == std::string::npos) return "";
  std::string e = p.substr(k + 1); for (auto& ch : e) ch = (char)tolower((unsigned char)ch); return e;
}

// Area-weighted smooth normals for vertices >= v0, using triangles from index i0. Vertices flagged in `has` keep their normal.
inline void SmoothNormals(MeshData& m, size_t v0, size_t i0, const std::vector<char>* has) {
  size_t nv = m.p.size() / 3; if (m.n.size() < nv * 3) m.n.resize(nv * 3, 0.f);
  std::vector<float> acc((nv - v0) * 3, 0.f);
  for (size_t i = i0; i + 2 < m.idx.size(); i += 3) {
    uint32_t a = m.idx[i], b = m.idx[i + 1], c = m.idx[i + 2];
    const float *A = &m.p[a * 3], *B = &m.p[b * 3], *C = &m.p[c * 3];
    float ux = B[0] - A[0], uy = B[1] - A[1], uz = B[2] - A[2], wx = C[0] - A[0], wy = C[1] - A[1], wz = C[2] - A[2];
    float nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx;
    for (uint32_t v : {a, b, c}) { if (v < v0) continue; float* q = &acc[(v - v0) * 3]; q[0] += nx; q[1] += ny; q[2] += nz; }
  }
  for (size_t v = v0; v < nv; v++) {
    if (has && (*has)[v]) continue;
    float* q = &acc[(v - v0) * 3]; float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
    if (l < 1e-20f) { q[0] = 0; q[1] = 1; q[2] = 0; l = 1; }
    m.n[v * 3] = q[0] / l; m.n[v * 3 + 1] = q[1] / l; m.n[v * 3 + 2] = q[2] / l;
  }
}

// ------------------------------------------------------------------ OBJ (+MTL)
inline void LoadMTL(const std::string& path, std::vector<std::array<float, 3>>& mats, std::unordered_map<std::string, int>& names) {
  std::vector<uint8_t> raw; if (!ReadAll(path, raw)) return;
  std::string t(raw.begin(), raw.end()); size_t pos = 0;
  while (pos < t.size()) {
    size_t e = t.find('\n', pos); if (e == std::string::npos) e = t.size();
    std::string line = t.substr(pos, e - pos); pos = e + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    size_t q = line.find_first_not_of(" \t"); if (q == std::string::npos) continue;
    if (line.compare(q, 6, "newmtl") == 0) {
      std::string nm = line.substr(q + 6); size_t s = nm.find_first_not_of(" \t"); nm = s == std::string::npos ? "" : nm.substr(s);
      names[nm] = (int)mats.size(); mats.push_back({0.8f, 0.8f, 0.8f});
    } else if (line.compare(q, 3, "Kd ") == 0 && mats.size() > 1) {
      char* ep; const char* b = line.c_str() + q + 3;
      float r = strtof(b, &ep), g = strtof(ep, &ep), bl = strtof(ep, &ep);
      mats.back() = {r, g, bl};
    }
  }
}

inline bool LoadOBJ(const std::string& path, MeshData& m, std::string& err) {
  std::vector<uint8_t> raw; if (!ReadAll(path, raw)) { err = "cannot read the file"; return false; }
  std::string text(raw.begin(), raw.end());
  std::vector<float> P, N; std::vector<char> hasN;
  std::vector<std::array<float, 3>> mats(1, std::array<float, 3>{0.8f, 0.8f, 0.8f}); std::unordered_map<std::string, int> names; int cur = 0;
  struct Key { uint32_t v, n, m; bool operator==(const Key& o) const { return v == o.v && n == o.n && m == o.m; } };
  struct KH { size_t operator()(const Key& k) const { return ((size_t)k.v * 73856093u) ^ ((size_t)k.n * 19349663u) ^ ((size_t)k.m * 83492791u); } };
  std::unordered_map<Key, uint32_t, KH> map;
  const char* s = text.c_str(); const char* end = s + text.size();
  auto tok = [&](const char*& t, const char* lim, long& vi, long& ni) -> bool {
    while (t < lim && (*t == ' ' || *t == '\t' || *t == '\r')) t++;
    if (t >= lim) return false;
    char* ep; long a = strtol(t, &ep, 10); if (ep == t) return false; t = ep; vi = a; ni = 0;
    if (t < lim && *t == '/') {
      t++; if (t < lim && *t != '/') { strtol(t, &ep, 10); t = ep; }
      if (t < lim && *t == '/') { t++; long c = strtol(t, &ep, 10); if (ep != t) ni = c; t = ep; }
    }
    return true;
  };
  while (s < end) {
    const char* e = s; while (e < end && *e != '\n') e++;
    const char* q = s; while (q < e && (*q == ' ' || *q == '\t')) q++;
    if (q + 2 < e) {
      if (q[0] == 'v' && q[1] == ' ') { char* ep; float x = strtof(q + 2, &ep), y = strtof(ep, &ep), z = strtof(ep, &ep); P.push_back(x); P.push_back(y); P.push_back(z); }
      else if (q[0] == 'v' && q[1] == 'n' && q[2] == ' ') { char* ep; float x = strtof(q + 3, &ep), y = strtof(ep, &ep), z = strtof(ep, &ep); N.push_back(x); N.push_back(y); N.push_back(z); }
      else if (q[0] == 'f' && q[1] == ' ') {
        const char* t = q + 2; std::vector<uint32_t> fv; long vi, ni;
        while (tok(t, e, vi, ni)) {
          long pv = vi > 0 ? vi - 1 : (long)(P.size() / 3) + vi; long pn = ni > 0 ? ni - 1 : (ni < 0 ? (long)(N.size() / 3) + ni : -1);
          if (pv < 0 || pv >= (long)(P.size() / 3)) { fv.clear(); break; }
          bool useN = pn >= 0 && pn < (long)(N.size() / 3);
          Key k{(uint32_t)pv, useN ? (uint32_t)pn + 1u : 0u, (uint32_t)cur};
          auto it = map.find(k);
          if (it == map.end()) {
            uint32_t id = (uint32_t)m.verts(); map[k] = id; it = map.find(k);
            for (int c = 0; c < 3; c++) m.p.push_back(P[pv * 3 + c]);
            for (int c = 0; c < 3; c++) m.n.push_back(useN ? N[pn * 3 + c] : 0.f);
            for (int c = 0; c < 3; c++) m.c.push_back(mats[cur][c]);
            hasN.push_back(useN ? 1 : 0);
          }
          fv.push_back(it->second);
        }
        for (size_t i = 1; i + 1 < fv.size(); i++) { m.idx.push_back(fv[0]); m.idx.push_back(fv[i]); m.idx.push_back(fv[i + 1]); }
      }
      else if (strncmp(q, "usemtl", 6) == 0) {
        std::string nm(q + 6, e); while (!nm.empty() && (nm.back() == '\r' || nm.back() == ' ')) nm.pop_back();
        size_t b = nm.find_first_not_of(" \t"); nm = b == std::string::npos ? "" : nm.substr(b);
        auto it = names.find(nm); cur = it == names.end() ? 0 : it->second;
      }
      else if (strncmp(q, "mtllib", 6) == 0) {
        std::string nm(q + 6, e); while (!nm.empty() && (nm.back() == '\r' || nm.back() == ' ')) nm.pop_back();
        size_t b = nm.find_first_not_of(" \t"); nm = b == std::string::npos ? "" : nm.substr(b);
        if (!nm.empty()) LoadMTL(DirOf(path) + nm, mats, names);
      }
    }
    s = e + 1;
  }
  if (m.idx.empty()) { err = "the OBJ file has no faces"; return false; }
  SmoothNormals(m, 0, 0, &hasN);
  return true;
}

// ------------------------------------------------------------------ minimal JSON parser (for glTF)
struct JV {
  enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
  double n = 0; bool b = false; std::string s;
  std::vector<JV> a; std::vector<std::string> keys; std::vector<JV> vals;
  const JV* get(const char* k) const { if (t != Obj) return nullptr; for (size_t i = 0; i < keys.size(); i++) if (keys[i] == k) return &vals[i]; return nullptr; }
  double num(double d = 0) const { return t == Num ? n : d; }
  size_t size() const { return a.size(); }
};
inline double JNum(const JV& o, const char* k, double d) { const JV* c = o.get(k); return c ? c->num(d) : d; }
struct JP {
  const char *p, *e; bool ok = true;
  void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
  bool lit(const char* w) { size_t l = strlen(w); if ((size_t)(e - p) >= l && !strncmp(p, w, l)) { p += l; return true; } return false; }
  std::string str() {
    std::string r; p++;
    while (p < e && *p != '"') {
      if (*p == '\\' && p + 1 < e) {
        p++; char c = *p++;
        switch (c) {
          case 'n': r += '\n'; break; case 't': r += '\t'; break; case 'r': r += '\r'; break; case 'b': r += '\b'; break; case 'f': r += '\f'; break;
          case 'u': { unsigned v = 0; for (int i = 0; i < 4 && p < e; i++, p++) { char h = *p; v = v * 16 + (h >= '0' && h <= '9' ? h - '0' : ((h | 32) - 'a' + 10)); } r += v < 128 ? (char)v : '?'; break; }
          default: r += c;
        }
      } else r += *p++;
    }
    if (p < e) p++;
    return r;
  }
  JV val() {
    JV v; ws(); if (p >= e) { ok = false; return v; }
    if (*p == '{') {
      v.t = JV::Obj; p++; ws(); if (p < e && *p == '}') { p++; return v; }
      while (p < e) {
        ws(); if (p >= e || *p != '"') { ok = false; return v; }
        std::string k = str(); ws(); if (p >= e || *p != ':') { ok = false; return v; } p++;
        JV c = val(); v.keys.push_back(k); v.vals.push_back(std::move(c)); ws();
        if (p < e && *p == ',') { p++; continue; } if (p < e && *p == '}') { p++; break; } ok = false; return v;
      }
    } else if (*p == '[') {
      v.t = JV::Arr; p++; ws(); if (p < e && *p == ']') { p++; return v; }
      while (p < e) {
        JV c = val(); v.a.push_back(std::move(c)); ws();
        if (p < e && *p == ',') { p++; continue; } if (p < e && *p == ']') { p++; break; } ok = false; return v;
      }
    } else if (*p == '"') { v.t = JV::Str; v.s = str(); }
    else if (lit("true")) { v.t = JV::Bool; v.b = true; }
    else if (lit("false")) { v.t = JV::Bool; }
    else if (lit("null")) {}
    else { char* ep; v.n = strtod(p, &ep); if (ep == p) { ok = false; return v; } p = ep; v.t = JV::Num; }
    return v;
  }
};

// ------------------------------------------------------------------ glTF / GLB
struct GltfCtx { JV j; std::vector<std::vector<uint8_t>> bufs; std::string dir; };

inline std::vector<uint8_t> B64(const std::string& s, size_t from) {
  std::vector<uint8_t> out; uint32_t acc = 0; int bits = 0;
  for (size_t i = from; i < s.size(); i++) {
    char c = s[i]; int v;
    if (c >= 'A' && c <= 'Z') v = c - 'A'; else if (c >= 'a' && c <= 'z') v = c - 'a' + 26; else if (c >= '0' && c <= '9') v = c - '0' + 52;
    else if (c == '+' || c == '-') v = 62; else if (c == '/' || c == '_') v = 63; else continue;
    acc = (acc << 6) | (uint32_t)v; bits += 6;
    if (bits >= 8) { bits -= 8; out.push_back((uint8_t)((acc >> bits) & 0xFF)); }
  }
  return out;
}
inline std::string UrlDecode(const std::string& s) {
  std::string r;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) { r += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; }
    else r += s[i];
  }
  return r;
}

template <class T>
inline bool ReadAcc(const GltfCtx& g, int ai, std::vector<T>& out, int& ncomp) {
  const JV* accs = g.j.get("accessors"); if (!accs || ai < 0 || ai >= (int)accs->size()) return false;
  const JV& a = accs->a[ai];
  int ct = (int)JNum(a, "componentType", 5126); size_t count = (size_t)JNum(a, "count", 0);
  const JV* ty = a.get("type"); if (!ty) return false;
  ncomp = ty->s == "SCALAR" ? 1 : ty->s == "VEC2" ? 2 : ty->s == "VEC3" ? 3 : ty->s == "VEC4" ? 4 : ty->s == "MAT4" ? 16 : 0; if (!ncomp) return false;
  int cs = (ct == 5120 || ct == 5121) ? 1 : (ct == 5122 || ct == 5123) ? 2 : 4;
  bool norm = a.get("normalized") && a.get("normalized")->b;
  out.assign(count * ncomp, T());
  int bvi = (int)JNum(a, "bufferView", -1); if (bvi < 0) return true;   // all zeros
  const JV* bvs = g.j.get("bufferViews"); if (!bvs || bvi >= (int)bvs->size()) return false;
  const JV& bv = bvs->a[bvi]; int bi = (int)JNum(bv, "buffer", 0); if (bi < 0 || bi >= (int)g.bufs.size()) return false;
  const std::vector<uint8_t>& buf = g.bufs[bi];
  size_t off = (size_t)JNum(bv, "byteOffset", 0) + (size_t)JNum(a, "byteOffset", 0);
  size_t elem = (size_t)cs * ncomp, stride = (size_t)JNum(bv, "byteStride", 0); if (!stride) stride = elem;
  for (size_t k = 0; k < count; k++) {
    size_t base = off + k * stride; if (base + elem > buf.size()) return false;
    for (int c = 0; c < ncomp; c++) {
      const uint8_t* ptr = &buf[base + (size_t)c * cs]; double v = 0;
      switch (ct) {
        case 5120: { int8_t x; memcpy(&x, ptr, 1); v = norm ? std::max(x / 127.0, -1.0) : x; break; }
        case 5121: { uint8_t x = *ptr; v = norm ? x / 255.0 : x; break; }
        case 5122: { int16_t x; memcpy(&x, ptr, 2); v = norm ? std::max(x / 32767.0, -1.0) : x; break; }
        case 5123: { uint16_t x; memcpy(&x, ptr, 2); v = norm ? x / 65535.0 : x; break; }
        case 5125: { uint32_t x; memcpy(&x, ptr, 4); v = x; break; }
        default:   { float x; memcpy(&x, ptr, 4); v = x; }
      }
      out[k * ncomp + c] = (T)v;
    }
  }
  return true;
}

inline void MatMul(const double* A, const double* B, double* O) {
  for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { double s = 0; for (int k = 0; k < 4; k++) s += A[k * 4 + r] * B[c * 4 + k]; O[c * 4 + r] = s; }
}

inline void EmitPrim(const GltfCtx& g, const JV& prim, const double* M, MeshData& m) {
  if ((int)JNum(prim, "mode", 4) != 4) return;
  const JV* at = prim.get("attributes"); if (!at) return;
  int pa = (int)JNum(*at, "POSITION", -1), na = (int)JNum(*at, "NORMAL", -1);
  std::vector<float> P, Nn; int nc = 0;
  if (!ReadAcc(g, pa, P, nc) || nc != 3) return;
  bool hasN = false; if (na >= 0) { int nc2 = 0; hasN = ReadAcc(g, na, Nn, nc2) && nc2 == 3 && Nn.size() == P.size(); }
  size_t nv = P.size() / 3;
  std::vector<uint32_t> ids; int ia = (int)JNum(prim, "indices", -1);
  if (ia >= 0) { int c1 = 0; if (!ReadAcc(g, ia, ids, c1)) return; }
  else { ids.resize(nv); for (size_t i = 0; i < nv; i++) ids[i] = (uint32_t)i; }
  float col[3] = {1.f, 1.f, 1.f};
  int mi = (int)JNum(prim, "material", -1); const JV* mats = g.j.get("materials");
  if (mi >= 0 && mats && mi < (int)mats->size()) {
    const JV* pbr = mats->a[mi].get("pbrMetallicRoughness"); const JV* bc = pbr ? pbr->get("baseColorFactor") : nullptr;
    if (bc && bc->size() >= 3) for (int i = 0; i < 3; i++) col[i] = (float)bc->a[i].num(1);
  }
  size_t v0 = m.verts(), i0 = m.idx.size();
  for (size_t v = 0; v < nv; v++) {
    double x = P[v * 3], y = P[v * 3 + 1], z = P[v * 3 + 2];
    m.p.push_back((float)(M[0] * x + M[4] * y + M[8] * z + M[12]));
    m.p.push_back((float)(M[1] * x + M[5] * y + M[9] * z + M[13]));
    m.p.push_back((float)(M[2] * x + M[6] * y + M[10] * z + M[14]));
    if (hasN) {
      double a = Nn[v * 3], b = Nn[v * 3 + 1], c = Nn[v * 3 + 2];
      double qx = M[0] * a + M[4] * b + M[8] * c, qy = M[1] * a + M[5] * b + M[9] * c, qz = M[2] * a + M[6] * b + M[10] * c;
      double l = sqrt(qx * qx + qy * qy + qz * qz); if (l < 1e-20) { qx = 0; qy = 1; qz = 0; l = 1; }
      m.n.push_back((float)(qx / l)); m.n.push_back((float)(qy / l)); m.n.push_back((float)(qz / l));
    } else { m.n.push_back(0.f); m.n.push_back(1.f); m.n.push_back(0.f); }
    m.c.push_back(col[0]); m.c.push_back(col[1]); m.c.push_back(col[2]);
  }
  for (uint32_t id : ids) m.idx.push_back((uint32_t)v0 + (id < nv ? id : 0));
  if (!hasN) SmoothNormals(m, v0, i0, nullptr);
}

inline void WalkNode(const GltfCtx& g, int ni, const double* parent, MeshData& m, int depth) {
  const JV* nodes = g.j.get("nodes"); if (depth > 64 || !nodes || ni < 0 || ni >= (int)nodes->size()) return;
  const JV& nd = nodes->a[ni]; double L[16];
  const JV* mx = nd.get("matrix");
  if (mx && mx->size() == 16) { for (int i = 0; i < 16; i++) L[i] = mx->a[i].num(); }
  else {
    double t[3] = {0, 0, 0}, r[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
    if (const JV* v = nd.get("translation")) if (v->size() >= 3) for (int i = 0; i < 3; i++) t[i] = v->a[i].num();
    if (const JV* v = nd.get("rotation")) if (v->size() >= 4) for (int i = 0; i < 4; i++) r[i] = v->a[i].num();
    if (const JV* v = nd.get("scale")) if (v->size() >= 3) for (int i = 0; i < 3; i++) s[i] = v->a[i].num(1);
    double x = r[0], y = r[1], z = r[2], w = r[3];
    double c0[3] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)};
    double c1[3] = {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)};
    double c2[3] = {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};
    for (int i = 0; i < 3; i++) { L[i] = c0[i] * s[0]; L[4 + i] = c1[i] * s[1]; L[8 + i] = c2[i] * s[2]; L[12 + i] = t[i]; }
    L[3] = L[7] = L[11] = 0; L[15] = 1;
  }
  double W[16]; MatMul(parent, L, W);
  int mesh = (int)JNum(nd, "mesh", -1); const JV* meshes = g.j.get("meshes");
  if (mesh >= 0 && meshes && mesh < (int)meshes->size()) {
    if (const JV* prims = meshes->a[mesh].get("primitives")) for (const JV& pr : prims->a) EmitPrim(g, pr, W, m);
  }
  if (const JV* ch = nd.get("children")) for (const JV& c : ch->a) WalkNode(g, (int)c.num(-1), W, m, depth + 1);
}

inline bool LoadGLTF(const std::string& path, bool glb, MeshData& m, std::string& err) {
  std::vector<uint8_t> raw; if (!ReadAll(path, raw)) { err = "cannot read the file"; return false; }
  GltfCtx g; g.dir = DirOf(path); std::string json; std::vector<uint8_t> bin; bool haveBin = false;
  if (glb) {
    if (raw.size() < 20 || memcmp(raw.data(), "glTF", 4)) { err = "not a valid GLB file"; return false; }
    size_t off = 12;
    while (off + 8 <= raw.size()) {
      uint32_t len, type; memcpy(&len, &raw[off], 4); memcpy(&type, &raw[off + 4], 4); off += 8;
      if (off + len > raw.size()) break;
      if (type == 0x4E4F534Au) json.assign((const char*)&raw[off], len);
      else if (type == 0x004E4942u && !haveBin) { bin.assign(raw.begin() + off, raw.begin() + off + len); haveBin = true; }
      off += (len + 3) & ~3u;
    }
  } else json.assign(raw.begin(), raw.end());
  JP jp; jp.p = json.c_str(); jp.e = json.c_str() + json.size(); g.j = jp.val();
  if (!jp.ok || g.j.t != JV::Obj) { err = "the glTF JSON could not be read"; return false; }
  if (const JV* bs = g.j.get("buffers")) {
    for (const JV& b : bs->a) {
      const JV* uri = b.get("uri");
      if (!uri) { g.bufs.push_back(haveBin ? bin : std::vector<uint8_t>()); }
      else if (uri->s.compare(0, 5, "data:") == 0) { size_t k = uri->s.find("base64,"); g.bufs.push_back(k == std::string::npos ? std::vector<uint8_t>() : B64(uri->s, k + 7)); }
      else { std::vector<uint8_t> d; if (!ReadAll(g.dir + UrlDecode(uri->s), d)) { err = "missing buffer file: " + uri->s; return false; } g.bufs.push_back(std::move(d)); }
    }
  }
  double I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const JV* nodes = g.j.get("nodes"); const JV* scenes = g.j.get("scenes");
  if (scenes && scenes->size() > 0) {
    int si = (int)JNum(g.j, "scene", 0); if (si < 0 || si >= (int)scenes->size()) si = 0;
    if (const JV* rn = scenes->a[si].get("nodes")) for (const JV& r : rn->a) WalkNode(g, (int)r.num(-1), I, m, 0);
  } else if (nodes) {
    std::vector<char> isChild(nodes->size(), 0);
    for (const JV& nd : nodes->a) if (const JV* ch = nd.get("children")) for (const JV& c : ch->a) { int k = (int)c.num(-1); if (k >= 0 && k < (int)isChild.size()) isChild[k] = 1; }
    for (size_t i = 0; i < nodes->size(); i++) if (!isChild[i]) WalkNode(g, (int)i, I, m, 0);
  }
  if (m.idx.empty()) { err = "no triangle meshes found in the file"; return false; }
  return true;
}
