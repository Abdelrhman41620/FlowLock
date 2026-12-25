// Software rasteriser for ImGui draw data: the harness has no GPU, so the
// draw lists are filled here, one triangle at a time, into an RGBA buffer.
#pragma once
#include <cstdint>
#include <vector>

struct RasterTarget {
  int w = 0, h = 0;
  std::vector<uint8_t> px;  // RGBA8, top-left origin
};

void RasterizeDrawData(struct ImDrawData* dd, RasterTarget& rt, const uint8_t* atlas, int atlasW,
                       int atlasH);
bool WritePng(const char* path, const RasterTarget& rt);
