// gmath.h - Forge math helpers. Plain C++17. Matrices are column-major: element (row r, col c) = m[c*4+r].
// Conventions: right-handed world, y up, camera looks down -z, clip depth 0..1 (Direct3D).
#pragma once
#include <cmath>
#include <algorithm>

struct Mat { float m[16]; };

inline Mat Mul(const Mat& a, const Mat& b) {
  Mat o; for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float s = 0; for (int k = 0; k < 4; k++) s += a.m[k*4+r] * b.m[c*4+k]; o.m[c*4+r] = s; } return o;
}
// Eye position and unit forward direction (forward must not be parallel to world up).
inline Mat LookAt(const float e[3], const float f[3]) {
  float z[3] = {-f[0], -f[1], -f[2]};
  float x[3] = {z[2], 0, -z[0]}; float xl = sqrtf(x[0]*x[0] + x[2]*x[2]); x[0] /= xl; x[2] /= xl;
  float y[3] = {z[1]*x[2]-z[2]*x[1], z[2]*x[0]-z[0]*x[2], z[0]*x[1]-z[1]*x[0]};
  auto d = [&](const float* a) { return a[0]*e[0] + a[1]*e[1] + a[2]*e[2]; };
  return Mat{{x[0],y[0],z[0],0, x[1],y[1],z[1],0, x[2],y[2],z[2],0, -d(x),-d(y),-d(z),1}};
}
inline Mat Persp(float aspect) { const float fov = 0.9f, n = 0.05f, f = 4000.f, t = 1.f / tanf(fov / 2); return Mat{{t/aspect,0,0,0, 0,t,0,0, 0,0,f/(n-f),-1, 0,0,n*f/(n-f),0}}; }
inline Mat Ortho(float half, float n, float f) { return Mat{{1.f/half,0,0,0, 0,1.f/half,0,0, 0,0,1.f/(n-f),0, 0,0,n/(n-f),1}}; }
inline Mat ReflectZ(float pz) { return Mat{{1,0,0,0, 0,1,0,0, 0,0,-1,0, 0,0,2.f*pz,1}}; }   // mirror the world across the plane z = pz

inline void ProjectPt(const Mat& M, float x, float y, float z, float o[4]) {
  o[0] = M.m[0]*x + M.m[4]*y + M.m[8]*z  + M.m[12];
  o[1] = M.m[1]*x + M.m[5]*y + M.m[9]*z  + M.m[13];
  o[2] = M.m[2]*x + M.m[6]*y + M.m[10]*z + M.m[14];
  o[3] = M.m[3]*x + M.m[7]*y + M.m[11]*z + M.m[15];
}

// Six normalized frustum planes (left, right, bottom, top, near, far) in world space; inside = positive side.
inline void Frustum(const Mat& M, float pl[6][4]) {
  float r[4][4]; for (int i = 0; i < 4; i++) { r[i][0] = M.m[i]; r[i][1] = M.m[4+i]; r[i][2] = M.m[8+i]; r[i][3] = M.m[12+i]; }
  for (int k = 0; k < 4; k++) {
    pl[0][k] = r[3][k] + r[0][k]; pl[1][k] = r[3][k] - r[0][k];
    pl[2][k] = r[3][k] + r[1][k]; pl[3][k] = r[3][k] - r[1][k];
    pl[4][k] = r[2][k];           pl[5][k] = r[3][k] - r[2][k];
  }
  for (int i = 0; i < 6; i++) { float l = sqrtf(pl[i][0]*pl[i][0] + pl[i][1]*pl[i][1] + pl[i][2]*pl[i][2]); if (l > 0) for (int k = 0; k < 4; k++) pl[i][k] /= l; }
}
inline bool SphereVisible(const float pl[6][4], float x, float y, float z, float rad) {
  for (int i = 0; i < 6; i++) if (pl[i][0]*x + pl[i][1]*y + pl[i][2]*z + pl[i][3] < -rad) return false;
  return true;
}

// Screen-space pixel rectangle covered by a set of 3D points (e.g. the corners of a mirror).
// If some points are behind the camera the whole screen is returned. Returns false when nothing is visible.
inline bool ProjectRect(const Mat& vp, const float pts[][3], int n, int W, int H, int margin, int out[4]) {
  float minx = 1e30f, miny = 1e30f, maxx = -1e30f, maxy = -1e30f; bool behind = false, any = false;
  for (int k = 0; k < n; k++) {
    float c[4]; ProjectPt(vp, pts[k][0], pts[k][1], pts[k][2], c);
    if (c[3] <= 0.01f) { behind = true; continue; }
    float px = (c[0] / c[3] * 0.5f + 0.5f) * W, py = (1.f - (c[1] / c[3] * 0.5f + 0.5f)) * H;
    minx = std::min(minx, px); maxx = std::max(maxx, px); miny = std::min(miny, py); maxy = std::max(maxy, py); any = true;
  }
  if (!any) return false;
  if (behind) { minx = 0; miny = 0; maxx = (float)W; maxy = (float)H; }
  int l = std::max(0, (int)floorf(minx) - margin), t = std::max(0, (int)floorf(miny) - margin);
  int r = std::min(W, (int)ceilf(maxx) + margin),  b = std::min(H, (int)ceilf(maxy) + margin);
  if (r <= l || b <= t) return false;
  out[0] = l; out[1] = t; out[2] = r; out[3] = b; return true;
}
