#include "resources.hpp"
#include "app/app.hpp"
#define NANOSVG_IMPLEMENTATION
#include <nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvgrast.h>

namespace mp {
Rml::TextureHandle Overlay::LoadTexture(Rml::Vector2i& size, const Rml::String& name) {
    static const std::map<std::string, std::string> paths = {
        {"document", "M5 2h10l4 4v16H5z M14 2v6h5 M8.5 12h7 M8.5 16h7"},
        {"theme", "M12 2a10 10 0 1 0 0 20a10 10 0 1 0 0-20M12 2v20M9 4v16M6 6v12M4 9v6"},
        {"maximize", "M4 4h16v16H4Z"},
        {"restore", "M8 8V3h13v13h-5M3 8h13v13H3Z"},
        {"down", "M6 9l6 6 6-6"},
        {"plus", "M5 12h14M12 5v14"},
        {"minus", "M5 12h14"},
        {"map", "M3 5 9 3 15 5 21 3V19L15 21 9 19 3 21ZM9 3V19M15 5V21"},
        {"cube", "M12 2 21 7V17L12 22 3 17V7ZM3 7l9 5 9-5M12 12V22"},
        {"mountain", "M2 19l7-14 5 10 3-6 5 10ZM6 11l3 1 2-2M16 5h.1"},
        {"search", "M16.3 16.3 21 21 M18 10.5a7.5 7.5 0 1 1-15 0a7.5 7.5 0 1 1 15 0"},
        {"refresh", "M20 5v5h-5M20 10a8.2 8.2 0 1 0-.5 6"},
        {"camera", "M4 6.8h3.5l1.6-2.6h5.8l1.6 2.6H20q2 0 2 2V18q0 2-2 2H4q-2 0-2-2V8.8q0-2 2-2ZM16 13a4 4 "
                   "0 1 1-8 0a4 4 0 1 1 8 0"},
        {"more", "M5 12h.01M12 12h.01M19 12h.01"},
        {"sidebar", "M5 4h14q2 0 2 2v12q0 2-2 2H5q-2 0-2-2V6q0-2 2-2ZM9 4v16"},
        {"cross", "M12 2v5m0 10v5M2 12h5m10 0h5M19.5 12a7.5 7.5 0 1 1-15 0a7.5 7.5 0 1 1 15 0"},
        {"copy", "M11 8h8q2 0 2 2v9q0 2-2 2h-8q-2 0-2-2v-9q0-2 2-2ZM15 5V4q0-2-2-2H5Q3 2 3 4v9q0 2 2 2h1"},
        {"pin", "M20 10c0 5.5-8 12-8 12S4 15.5 4 10a8 8 0 1 1 16 0ZM15 10a3 3 0 1 1-6 0a3 3 0 1 1 6 0"},
        {"help",
         "M22 12a10 10 0 1 1-20 0a10 10 0 1 1 20 0M9 9a3 3 0 1 1 4.6 2.6q-1.6.9-1.6 2.2M12 17.2v.1"},
        {"hand",
         "M8 12V5a1.55 1.55 0 0 1 3.1 0v5M11.1 6V3.7a1.55 1.55 0 0 1 3.1 0V10M14.2 6a1.55 1.55 0 0 1 3.1 "
         "0v5M17.3 8a1.55 1.55 0 0 1 3.1 0v6q0 7-7.2 7.3-4.6 0-6.4-3L3 12.8c-1.4-2.3 1-3.7 2.5-2.3L8 13"},
        {"cursor", "M4 3l16 9-7 1-3 7z"},
        {"ruler", "M2 15 15 2 22 9 9 22ZM6 11l3 3m0-6 2 2m1-5 3 3"},
        {"layers", "m12 3 10 5-10 5L2 8zM2 12l10 5 10-5M2 16l10 5 10-5"},
        {"expand",
         "M3 9V4a1 1 0 011-1h5M15 3h5a1 1 0 011 1v5M21 15v5a1 1 0 01-1 1h-5M9 21H4a1 1 0 01-1-1v-5"},
        {"contract", "M3 9h6V3M15 3v6h6M21 15h-6v6M9 21v-6H3"},
        {"fit", "M3 9V4h5M16 4h5v5M21 15v5h-5M8 20H3v-5M9 10h6v4H9Z"},
        {"close", "M6 6l12 12M6 18 18 6"},
        {"check", "M4 13l5 5L20 6"},
        {"folder", "M3 20V5h7l2 3h9v12Z"},
        {"sun", "M16 12a4 4 0 1 1-8 0a4 4 0 1 1 8 0M12 2v2m0 16v2M2 12h2m16 0h2M5 5l1 1m12 12 1 1M5 "
                "19l1-1M18 6l1-1"},
    };
    auto p = name.find("ic-");
    if (p == name.npos) {
        return RenderInterface_GL3::LoadTexture(size, name);
    }
    auto k = name.substr(p + 3);
    auto id = k.substr(1);
    auto it = paths.find(id);
    if (it == paths.end() && id != "app" && id != "github") {
        return 0;
    }
    std::string color = k.front() == 'w' ? "#f8fbff" : k.front() == 'b' ? "#1672df" : "#1d2735";
    std::string src;
    if (id == "app") {
        src = embedded::icon;
    } else if (id == "github") {
        src = embedded::github;
        src.insert(src.find("<path") + 5, " fill='" + color + "'");
    } else {
        src = "<svg width='24' height='24' viewBox='0 0 24 24'><path d='" + it->second +
              "' fill='none' stroke='" + color +
              "' stroke-linecap='round' stroke-linejoin='round' stroke-width='" +
              (id == "more" ? "3.3" : "1.8") + "'/></svg>";
    }
    auto* image = nsvgParse(src.data(), "px", 96);
    if (!image) {
        return 0;
    }
    auto* painter = nsvgCreateRasterizer();
    std::vector<uint8_t> pixels(48 * 48 * 4);
    nsvgRasterize(painter, image, 0, 0, 48.f / image->width, pixels.data(), 48, 48, 48 * 4);
    nsvgDeleteRasterizer(painter);
    nsvgDelete(image);
    size = {48, 48};
    for (size_t i = 0; i < pixels.size(); i += 4) {
        for (int j = 0; j < 3; ++j) {
            pixels[i + j] = uint8_t(pixels[i + j] * pixels[i + 3] / 255);
        }
    }
    return GenerateTexture({pixels.data(), pixels.size()}, size);
}
} // namespace mp
