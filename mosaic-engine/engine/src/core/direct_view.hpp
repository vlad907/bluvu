// Whether a receiving PC can make a screen's picture itself, from the NDI streams in it, instead of
// taking the picture this engine drew, read back, encoded and sent again. That works when what the
// screen shows is made of nothing but NDI streams, unturned and opaque: a 2 x 2 showing one input,
// or four. Where anything else is visible (a background video, a name tag, the rest of the mosaic
// through a gap) the engine's own picture is the only one that is right, and `why` says so.
//
// Pure layout arithmetic, no engine: `--direct-self-test`.
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "core/layout.hpp"

namespace mosaic {

// One stream on the screen: where on it, and which part of the stream, both as fractions. In
// drawing order (the last one on top).
struct DirectLayer {
    std::string ndiName;
    double x = 0, y = 0, w = 1, h = 1;
    double cx = 0, cy = 0, cw = 1, ch = 1;
};

struct DirectView {
    std::vector<DirectLayer> layers;
    std::string why;  // why not (no layers then)
};

// The cell x, y, w, h (fractions) of output `o`'s picture. `sizeOf` gives an NDI stream's size in
// pixels, {0, 0} when it isn't known.
DirectView directView(const Layout& l, const OutputConfig& o, double x, double y, double w, double h,
                      const std::function<std::pair<int, int>(const std::string& ndiName)>& sizeOf);

}  // namespace mosaic
