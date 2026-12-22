// A small software renderer for ImGui draw data, and a PNG writer: the test host's pictures need no GPU.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct ImDrawData;

namespace testhost {

struct Texture {
  int w = 0, h = 0;
  std::vector<uint32_t> rgba;   // R in the low byte
};

class Canvas {
 public:
  Canvas(int w, int h) : w_(w), h_(h), px_((size_t)w * h, 0xFF000000u) {}
  int width() const { return w_; }
  int height() const { return h_; }
  void clear(uint32_t rgba);
  void fill_rect(int x0, int y0, int x1, int y1, uint32_t rgba);
  // Draws every list of the draw data. Textures are looked up by ImTextureID (a Texture*), or read from the
  // ImTextureData an ImGui atlas holds.
  void render(const ImDrawData* dd);
  bool write_png(const std::string& path) const;
  const std::vector<uint32_t>& pixels() const { return px_; }

 private:
  int w_, h_;
  std::vector<uint32_t> px_;
};

bool write_png(const std::string& path, int w, int h, const std::vector<uint32_t>& rgba);

}  // namespace testhost
