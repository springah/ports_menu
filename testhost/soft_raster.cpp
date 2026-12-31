#include "soft_raster.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "imgui.h"

namespace testhost {
namespace {

struct Sampler {
  int w = 1, h = 1;
  const uint32_t* rgba = nullptr;        // RGBA32
  const unsigned char* alpha = nullptr;  // Alpha8
  bool linear = false;                   // between the four nearest pixels, as a graphics card samples ImGui's font atlas
  uint32_t at(float u, float v) const {
    if (!rgba && !alpha) return 0xFFFFFFFFu;
    if (!linear) return pixel((int)std::floor(u * w), (int)std::floor(v * h));
    const float x = u * w - 0.5f, y = v * h - 0.5f;
    const int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    const float kx = x - x0, ky = y - y0;
    const uint32_t c[4] = {pixel(x0, y0), pixel(x0 + 1, y0), pixel(x0, y0 + 1), pixel(x0 + 1, y0 + 1)};
    if (c[0] == c[1] && c[0] == c[2] && c[0] == c[3]) return c[0];
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
      const auto part = [&](int i) { return float((c[i] >> shift) & 0xFF); };
      const float top = part(0) + (part(1) - part(0)) * kx, bottom = part(2) + (part(3) - part(2)) * kx;
      out |= (uint32_t)std::lround(top + (bottom - top) * ky) << shift;
    }
    return out;
  }
  uint32_t pixel(int x, int y) const {
    x = std::clamp(x, 0, w - 1);
    y = std::clamp(y, 0, h - 1);
    if (alpha) return 0x00FFFFFFu | ((uint32_t)alpha[(size_t)y * w + x] << 24);
    return rgba[(size_t)y * w + x];
  }
};

Sampler sampler_for(const ImDrawCmd& cmd) {
  Sampler s;
  if (ImTextureData* td = cmd.TexRef._TexData) {
    if (td->Pixels) {
      s.linear = true;
      s.w = td->Width;
      s.h = td->Height;
      if (td->Format == ImTextureFormat_Alpha8) s.alpha = td->Pixels;
      else s.rgba = reinterpret_cast<const uint32_t*>(td->Pixels);
    }
    return s;
  }
  const ImTextureID id = cmd.TexRef._TexID;
  if (id != ImTextureID_Invalid) {
    const Texture* t = reinterpret_cast<const Texture*>((uintptr_t)id);
    s.w = t->w;
    s.h = t->h;
    s.rgba = t->rgba.data();
  }
  return s;
}

inline float ch(uint32_t c, int i) { return float((c >> (i * 8)) & 0xFF) / 255.0f; }

}  // namespace

void Canvas::clear(uint32_t rgba) { std::fill(px_.begin(), px_.end(), rgba); }

void Canvas::fill_rect(int x0, int y0, int x1, int y1, uint32_t rgba) {
  x0 = std::max(0, x0);
  y0 = std::max(0, y0);
  x1 = std::min(w_, x1);
  y1 = std::min(h_, y1);
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) px_[(size_t)y * w_ + x] = rgba;
}

void Canvas::render(const ImDrawData* dd) {
  if (!dd) return;
  for (const ImDrawList* list : dd->CmdLists) {
    const ImDrawVert* vtx = list->VtxBuffer.Data;
    const ImDrawIdx* idx = list->IdxBuffer.Data;
    for (const ImDrawCmd& cmd : list->CmdBuffer) {
      if (cmd.UserCallback) continue;
      const Sampler smp = sampler_for(cmd);
      const int cx0 = std::max(0, (int)std::floor(cmd.ClipRect.x - dd->DisplayPos.x));
      const int cy0 = std::max(0, (int)std::floor(cmd.ClipRect.y - dd->DisplayPos.y));
      const int cx1 = std::min(w_, (int)std::ceil(cmd.ClipRect.z - dd->DisplayPos.x));
      const int cy1 = std::min(h_, (int)std::ceil(cmd.ClipRect.w - dd->DisplayPos.y));
      if (cx0 >= cx1 || cy0 >= cy1) continue;
      for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3) {
        const ImDrawVert& a = vtx[cmd.VtxOffset + idx[cmd.IdxOffset + i]];
        const ImDrawVert& b = vtx[cmd.VtxOffset + idx[cmd.IdxOffset + i + 1]];
        const ImDrawVert& c = vtx[cmd.VtxOffset + idx[cmd.IdxOffset + i + 2]];
        const float ax = a.pos.x - dd->DisplayPos.x, ay = a.pos.y - dd->DisplayPos.y;
        const float bx = b.pos.x - dd->DisplayPos.x, by = b.pos.y - dd->DisplayPos.y;
        const float cxp = c.pos.x - dd->DisplayPos.x, cyp = c.pos.y - dd->DisplayPos.y;
        const float area = (bx - ax) * (cyp - ay) - (by - ay) * (cxp - ax);
        if (std::fabs(area) < 1e-6f) continue;
        const int x0 = std::max(cx0, (int)std::floor(std::min({ax, bx, cxp})));
        const int x1 = std::min(cx1, (int)std::ceil(std::max({ax, bx, cxp})));
        const int y0 = std::max(cy0, (int)std::floor(std::min({ay, by, cyp})));
        const int y1 = std::min(cy1, (int)std::ceil(std::max({ay, by, cyp})));
        const bool flat = a.col == b.col && b.col == c.col;
        for (int y = y0; y < y1; ++y) {
          const float py = y + 0.5f;
          for (int x = x0; x < x1; ++x) {
            const float pxf = x + 0.5f;
            float w0 = (bx - pxf) * (cyp - py) - (by - py) * (cxp - pxf);
            float w1 = (cxp - pxf) * (ay - py) - (cyp - py) * (ax - pxf);
            float w2 = (ax - pxf) * (by - py) - (ay - py) * (bx - pxf);
            w0 /= area;
            w1 /= area;
            w2 /= area;
            if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f) continue;
            const float u = a.uv.x * w0 + b.uv.x * w1 + c.uv.x * w2;
            const float v = a.uv.y * w0 + b.uv.y * w1 + c.uv.y * w2;
            const uint32_t t = smp.at(u, v);
            float r, g, bl, al;
            if (flat) {
              r = ch(a.col, 0); g = ch(a.col, 1); bl = ch(a.col, 2); al = ch(a.col, 3);
            } else {
              r = ch(a.col, 0) * w0 + ch(b.col, 0) * w1 + ch(c.col, 0) * w2;
              g = ch(a.col, 1) * w0 + ch(b.col, 1) * w1 + ch(c.col, 1) * w2;
              bl = ch(a.col, 2) * w0 + ch(b.col, 2) * w1 + ch(c.col, 2) * w2;
              al = ch(a.col, 3) * w0 + ch(b.col, 3) * w1 + ch(c.col, 3) * w2;
            }
            r *= ch(t, 0); g *= ch(t, 1); bl *= ch(t, 2); al *= ch(t, 3);
            if (al <= 0.0f) continue;
            uint32_t& d = px_[(size_t)y * w_ + x];
            const float ia = 1.0f - al;
            const int R = (int)std::lround((r * al + ch(d, 0) * ia) * 255.0f);
            const int G = (int)std::lround((g * al + ch(d, 1) * ia) * 255.0f);
            const int B = (int)std::lround((bl * al + ch(d, 2) * ia) * 255.0f);
            d = 0xFF000000u | (uint32_t)std::clamp(B, 0, 255) << 16 | (uint32_t)std::clamp(G, 0, 255) << 8 | (uint32_t)std::clamp(R, 0, 255);
          }
        }
      }
    }
  }
}

bool Canvas::write_png(const std::string& path) const { return testhost::write_png(path, w_, h_, px_); }

// ------------------------------------------------------------------------------------------------------------------
// PNG: zlib stream with fixed-Huffman deflate and a hash-chain match finder; plain enough for flat UI pictures.
// ------------------------------------------------------------------------------------------------------------------
namespace {

struct Bits {
  std::vector<uint8_t> out;
  uint32_t acc = 0;
  int n = 0;
  void put(uint32_t v, int bits) {   // LSB first
    acc |= v << n;
    n += bits;
    while (n >= 8) {
      out.push_back((uint8_t)acc);
      acc >>= 8;
      n -= 8;
    }
  }
  void flush() {
    if (n > 0) out.push_back((uint8_t)acc);
    acc = 0;
    n = 0;
  }
};
uint32_t reverse(uint32_t v, int bits) {
  uint32_t r = 0;
  for (int i = 0; i < bits; ++i) r |= ((v >> i) & 1u) << (bits - 1 - i);
  return r;
}
void put_lit(Bits& b, int v) {
  if (v < 144) b.put(reverse(0x30 + v, 8), 8);
  else if (v < 256) b.put(reverse(0x190 + (v - 144), 9), 9);
  else if (v < 280) b.put(reverse(v - 256, 7), 7);
  else b.put(reverse(0xC0 + (v - 280), 8), 8);
}
const int kLenBase[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const int kLenExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const int kDistBase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
                         6145, 8193, 12289, 16385, 24577};
const int kDistExtra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

void put_match(Bits& b, int len, int dist) {
  int li = 28;
  while (kLenBase[li] > len) --li;
  put_lit(b, 257 + li);
  if (kLenExtra[li]) b.put(len - kLenBase[li], kLenExtra[li]);
  int di = 29;
  while (kDistBase[di] > dist) --di;
  b.put(reverse(di, 5), 5);
  if (kDistExtra[di]) b.put(dist - kDistBase[di], kDistExtra[di]);
}

std::vector<uint8_t> deflate(const std::vector<uint8_t>& in) {
  Bits b;
  b.put(1, 1);   // final block
  b.put(1, 2);   // fixed Huffman
  const int kWin = 32768, kHash = 1 << 15, kChain = 24;
  std::vector<int> head(kHash, -1), prev(in.size(), -1);
  auto hash = [&](size_t i) { return ((in[i] << 10) ^ (in[i + 1] << 5) ^ in[i + 2]) & (kHash - 1); };
  size_t i = 0;
  const size_t n = in.size();
  while (i < n) {
    int best_len = 0, best_dist = 0;
    if (i + 3 <= n) {
      const int h = hash(i);
      int cand = head[h];
      for (int c = 0; c < kChain && cand >= 0 && (int)i - cand <= kWin - 1; ++c, cand = prev[cand]) {
        int len = 0;
        const int max = (int)std::min<size_t>(258, n - i);
        while (len < max && in[cand + len] == in[i + len]) ++len;
        if (len > best_len) {
          best_len = len;
          best_dist = (int)i - cand;
          if (len == max) break;
        }
      }
    }
    const size_t step = best_len >= 3 ? (size_t)best_len : 1;
    if (best_len >= 3) put_match(b, best_len, best_dist);
    else put_lit(b, in[i]);
    for (size_t k = 0; k < step; ++k, ++i) {
      if (i + 3 <= n) {
        const int h = hash(i);
        prev[i] = head[h];
        head[h] = (int)i;
      }
    }
  }
  put_lit(b, 256);
  b.flush();
  return b.out;
}

uint32_t crc_table[256];
void crc_init() {
  for (uint32_t k = 0; k < 256; ++k) {
    uint32_t c = k;
    for (int j = 0; j < 8; ++j) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    crc_table[k] = c;
  }
}
uint32_t crc(const uint8_t* p, size_t n, uint32_t c = 0xFFFFFFFFu) {
  for (size_t i = 0; i < n; ++i) c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
  return c;
}
void be32(std::vector<uint8_t>& v, uint32_t x) {
  v.push_back((uint8_t)(x >> 24));
  v.push_back((uint8_t)(x >> 16));
  v.push_back((uint8_t)(x >> 8));
  v.push_back((uint8_t)x);
}
void chunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& data) {
  be32(out, (uint32_t)data.size());
  std::vector<uint8_t> td(type, type + 4);
  td.insert(td.end(), data.begin(), data.end());
  out.insert(out.end(), td.begin(), td.end());
  be32(out, crc(td.data(), td.size()) ^ 0xFFFFFFFFu);
}

}  // namespace

bool write_png(const std::string& path, int w, int h, const std::vector<uint32_t>& rgba) {
  static bool inited = false;
  if (!inited) {
    crc_init();
    inited = true;
  }
  std::vector<uint8_t> raw;
  raw.reserve((size_t)h * (w * 3 + 1));
  for (int y = 0; y < h; ++y) {
    raw.push_back(0);
    for (int x = 0; x < w; ++x) {
      const uint32_t c = rgba[(size_t)y * w + x];
      raw.push_back((uint8_t)c);
      raw.push_back((uint8_t)(c >> 8));
      raw.push_back((uint8_t)(c >> 16));
    }
  }
  std::vector<uint8_t> z = {0x78, 0x01};
  const std::vector<uint8_t> d = deflate(raw);
  z.insert(z.end(), d.begin(), d.end());
  uint32_t s1 = 1, s2 = 0;
  for (uint8_t c : raw) {
    s1 = (s1 + c) % 65521;
    s2 = (s2 + s1) % 65521;
  }
  be32(z, (s2 << 16) | s1);
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  std::vector<uint8_t> ihdr;
  be32(ihdr, (uint32_t)w);
  be32(ihdr, (uint32_t)h);
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
  chunk(png, "IHDR", ihdr);
  chunk(png, "IDAT", z);
  chunk(png, "IEND", {});
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
  return (std::fclose(f) == 0) && ok;
}

}  // namespace testhost
