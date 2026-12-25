#include "raster.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstdlib>
#include <vector>

#include "imgui.h"

namespace {

inline float Edge(float ax, float ay, float bx, float by, float px, float py) {
  return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

}  // namespace

void RasterizeDrawData(ImDrawData* dd, RasterTarget& rt, const uint8_t* atlas, int atlasW, int atlasH) {
  if (!dd) return;
  if (std::getenv("HARNESS_DEBUG")) {
    for (int li = 0; li < dd->CmdListsCount; li++) {
      const ImDrawList* list = dd->CmdLists[li];
      for (const ImDrawCmd& cmd : list->CmdBuffer) {
        if (cmd.ElemCount < 6000) continue;
        const ImDrawVert& v0 = list->VtxBuffer.Data[list->IdxBuffer.Data[cmd.IdxOffset]];
        std::printf("big cmd elems=%u clip=%.0f,%.0f,%.0f,%.0f col=%08X\n", cmd.ElemCount, cmd.ClipRect.x,
                    cmd.ClipRect.y, cmd.ClipRect.z, cmd.ClipRect.w, v0.col);
      }
    }
  }
  for (int li = 0; li < dd->CmdListsCount; li++) {
    const ImDrawList* list = dd->CmdLists[li];
    if (std::getenv("HARNESS_DEBUG") && li > 0) {
      const uint8_t* q = &rt.px[(400 * rt.w + 10) * 4];
      std::printf("list %d start px(10,400)=%d,%d,%d\n", li, q[0], q[1], q[2]);
    }
    const ImDrawVert* vtx = list->VtxBuffer.Data;
    for (const ImDrawCmd& cmd : list->CmdBuffer) {
      if (cmd.UserCallback) continue;
      int x0 = (int)std::floor(cmd.ClipRect.x), y0 = (int)std::floor(cmd.ClipRect.y);
      int x1 = (int)std::ceil(cmd.ClipRect.z), y1 = (int)std::ceil(cmd.ClipRect.w);
      x0 = std::max(x0, 0); y0 = std::max(y0, 0);
      x1 = std::min(x1, rt.w); y1 = std::min(y1, rt.h);
      if (x0 >= x1 || y0 >= y1) continue;
      const ImDrawIdx* idx = list->IdxBuffer.Data + cmd.IdxOffset;
      if (std::getenv("HARNESS_DEBUG")) {
        float mnx = 1e9f, mny = 1e9f, mxx = -1e9f, mxy = -1e9f;
        for (unsigned int k = 0; k < cmd.ElemCount; k++) {
          const ImDrawVert& v = vtx[idx[k]];
          mnx = std::min(mnx, v.pos.x); mny = std::min(mny, v.pos.y);
          mxx = std::max(mxx, v.pos.x); mxy = std::max(mxy, v.pos.y);
        }
        if ((mxx - mnx) > rt.w * 0.7f && (mxy - mny) > rt.h * 0.7f)
          std::printf("FULL elems=%u bbox=%.0f,%.0f-%.0f,%.0f col=%08X\n", cmd.ElemCount, mnx, mny, mxx, mxy,
                      vtx[idx[0]].col);
      }
      for (unsigned int i = 0; i + 2 < cmd.ElemCount; i += 3) {
        ImDrawVert a = vtx[idx[i]];
        ImDrawVert b = vtx[idx[i + 1]];
        ImDrawVert c = vtx[idx[i + 2]];
        float area = Edge(a.pos.x, a.pos.y, b.pos.x, b.pos.y, c.pos.x, c.pos.y);
        if (std::fabs(area) < 1e-6f) continue;
        if (area < 0) {  // keep a consistent winding
          std::swap(b, c);
          area = -area;
        }
        int minx = (int)std::floor(std::min({a.pos.x, b.pos.x, c.pos.x}));
        int maxx = (int)std::ceil(std::max({a.pos.x, b.pos.x, c.pos.x}));
        int miny = (int)std::floor(std::min({a.pos.y, b.pos.y, c.pos.y}));
        int maxy = (int)std::ceil(std::max({a.pos.y, b.pos.y, c.pos.y}));
        minx = std::max(minx, x0); maxx = std::min(maxx, x1);
        miny = std::max(miny, y0); maxy = std::min(maxy, y1);
        if (minx >= maxx || miny >= maxy) continue;
        for (int y = miny; y < maxy; y++) {
          for (int x = minx; x < maxx; x++) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f;
            float w0 = Edge(b.pos.x, b.pos.y, c.pos.x, c.pos.y, px, py) / area;
            float w1 = Edge(c.pos.x, c.pos.y, a.pos.x, a.pos.y, px, py) / area;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float u = w0 * a.uv.x + w1 * b.uv.x + w2 * c.uv.x;
            float v = w0 * a.uv.y + w1 * b.uv.y + w2 * c.uv.y;
            float r = w0 * ((a.col >> IM_COL32_R_SHIFT) & 0xFF) + w1 * ((b.col >> IM_COL32_R_SHIFT) & 0xFF) +
                      w2 * ((c.col >> IM_COL32_R_SHIFT) & 0xFF);
            float g = w0 * ((a.col >> IM_COL32_G_SHIFT) & 0xFF) + w1 * ((b.col >> IM_COL32_G_SHIFT) & 0xFF) +
                      w2 * ((c.col >> IM_COL32_G_SHIFT) & 0xFF);
            float bl = w0 * ((a.col >> IM_COL32_B_SHIFT) & 0xFF) + w1 * ((b.col >> IM_COL32_B_SHIFT) & 0xFF) +
                       w2 * ((c.col >> IM_COL32_B_SHIFT) & 0xFF);
            float al = w0 * ((a.col >> IM_COL32_A_SHIFT) & 0xFF) + w1 * ((b.col >> IM_COL32_A_SHIFT) & 0xFF) +
                       w2 * ((c.col >> IM_COL32_A_SHIFT) & 0xFF);
            // Sample the atlas (white with alpha for glyphs).
            float ta = 1.0f, tr = 1.0f, tg = 1.0f, tb = 1.0f;
            if (atlas && atlasW > 0 && atlasH > 0) {
              int tx = (int)(u * atlasW), ty = (int)(v * atlasH);
              tx = std::clamp(tx, 0, atlasW - 1);
              ty = std::clamp(ty, 0, atlasH - 1);
              const uint8_t* p = atlas + (ty * atlasW + tx) * 4;
              tr = p[0] / 255.0f; tg = p[1] / 255.0f; tb = p[2] / 255.0f; ta = p[3] / 255.0f;
            }
            float sr = r * tr / 255.0f, sg = g * tg / 255.0f, sb = bl * tb / 255.0f;
            float sa = al * ta / 255.0f;
            if (sa <= 0.0001f) continue;
            uint8_t* d = &rt.px[(y * rt.w + x) * 4];
            d[0] = (uint8_t)std::clamp((int)(sr * 255.0f * sa + d[0] * (1.0f - sa) + 0.5f), 0, 255);
            d[1] = (uint8_t)std::clamp((int)(sg * 255.0f * sa + d[1] * (1.0f - sa) + 0.5f), 0, 255);
            d[2] = (uint8_t)std::clamp((int)(sb * 255.0f * sa + d[2] * (1.0f - sa) + 0.5f), 0, 255);
            d[3] = 255;
          }
        }
      }
    }
  }
}

// ---------------------------------------------------------------- PNG writer --
namespace {
uint32_t Crc(const uint8_t* d, size_t n, uint32_t crc = 0xFFFFFFFFu) {
  static uint32_t table[256];
  static bool init = false;
  if (!init) {
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    init = true;
  }
  for (size_t i = 0; i < n; i++) crc = table[(crc ^ d[i]) & 0xFF] ^ (crc >> 8);
  return crc;
}
void Put32(std::vector<uint8_t>& v, uint32_t x) {
  v.push_back((uint8_t)(x >> 24)); v.push_back((uint8_t)(x >> 16));
  v.push_back((uint8_t)(x >> 8)); v.push_back((uint8_t)x);
}
void Chunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& data) {
  Put32(out, (uint32_t)data.size());
  std::vector<uint8_t> body(type, type + 4);
  body.insert(body.end(), data.begin(), data.end());
  out.insert(out.end(), body.begin(), body.end());
  Put32(out, Crc(body.data(), body.size()) ^ 0xFFFFFFFFu);
}
}  // namespace

bool WritePng(const char* path, const RasterTarget& rt) {
  // Raw scanlines with filter byte 0, wrapped in stored (uncompressed) deflate
  // blocks: no zlib dependency, and the harness never ships these files.
  std::vector<uint8_t> raw;
  raw.reserve((size_t)rt.h * (rt.w * 4 + 1));
  for (int y = 0; y < rt.h; y++) {
    raw.push_back(0);
    raw.insert(raw.end(), rt.px.begin() + (size_t)y * rt.w * 4, rt.px.begin() + (size_t)(y + 1) * rt.w * 4);
  }
  std::vector<uint8_t> z;
  z.push_back(0x78); z.push_back(0x01);
  size_t pos = 0;
  while (pos < raw.size()) {
    size_t n = std::min<size_t>(65535, raw.size() - pos);
    z.push_back(pos + n >= raw.size() ? 1 : 0);
    z.push_back((uint8_t)(n & 0xFF)); z.push_back((uint8_t)(n >> 8));
    z.push_back((uint8_t)(~n & 0xFF)); z.push_back((uint8_t)((~n >> 8) & 0xFF));
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
  }
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  Put32(z, (b << 16) | a);

  std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::vector<uint8_t> ihdr;
  Put32(ihdr, (uint32_t)rt.w); Put32(ihdr, (uint32_t)rt.h);
  ihdr.push_back(8); ihdr.push_back(6); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
  Chunk(out, "IHDR", ihdr);
  Chunk(out, "IDAT", z);
  Chunk(out, "IEND", {});
  FILE* f = std::fopen(path, "wb");
  if (!f) return false;
  std::fwrite(out.data(), 1, out.size(), f);
  std::fclose(f);
  return true;
}
