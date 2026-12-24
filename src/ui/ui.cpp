#include "app/app.hpp"
#include <iomanip>
#include <sstream>
#include <iostream>

namespace mp {
static std::string dimension(int k) {
    return k == 0 ? "主世界" : k == 1 ? "下界" : k == 2 ? "末地" : "维度 " + std::to_string(k);
}

static std::string escape(std::string s) {
    std::string r;
    for (char c : s) {
        if (c == '&') {
            r += "&amp;";
        } else if (c == '<') {
            r += "&lt;";
        } else if (c == '>') {
            r += "&gt;";
        } else if (c != '\r' && c != '\n') {
            r += c;
        }
    }
    return r;
}

static std::string xyz(Point q) {
    return std::to_string(int(floor(q.x))) + "  " + std::to_string(int(floor(q.y))) + "  " +
           std::to_string(int(floor(q.z)));
}

std::string App::coord() const {
    return xyz(selected.value_or(cam.position));
}

std::string App::hit(double x, double y) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        auto r = it->first;
        if (x >= r.x && x < r.x + r.z && y >= r.y && y < r.y + r.w) {
            return it->second;
        }
    }
    return "";
}

void App::renderUI() {
    panes.clear();
    hits.clear();
    std::string out;
    std::map<std::string, std::string> dynamic;
    bool content = true;
    const bool isMaximized = SDL_GetWindowFlags(win) & SDL_WINDOW_MAXIMIZED;
    int w = int(cam.width / density), h = int(cam.height / density);
    h -= 44;
    bool narrow = w < 1040;
    auto glass = [&](int x, int y, int width, int height) {
        if (content) {
            y += 44;
        }
        glm::vec4 a(x, y, width, height);
        panes.push_back(a * density);
        hits.push_back({a, "pane"});
    };
    auto elem = [&](int x, int y, int width, int height, const std::string& text, std::string key = "",
                    std::string klass = "") {
        if (content) {
            y += 44;
        }
        std::string style = "left:" + std::to_string(x) + "dp;top:" + std::to_string(y) +
                            "dp;width:" + std::to_string(width) + "dp;height:" + std::to_string(height) +
                            "dp;line-height:" + std::to_string(height) + "dp;";
        if (!key.empty()) {
            hits.push_back({glm::vec4(x, y, width, height), key});
            klass += " button";
        }
        static const std::map<std::string, std::string> icons = {
            {"terms", "document"},    {"theme", "theme"},    {"github", "github"},  {"close", "close"},
            {"maximize", "maximize"}, {"minimize", "minus"}, {"places", "sidebar"}, {"refresh", "refresh"},
            {"shot", "camera"},       {"menu", "more"},      {"move", "hand"},      {"pick", "cursor"},
            {"measure", "ruler"},     {"layers", "layers"},  {"clean", "expand"},   {"fit", "fit"},
            {"plus", "plus"},         {"minus", "minus"}};
        std::string display = escape(text);
        if (auto i = icons.find(key); i != icons.end() && width <= 58) {
            auto color = (dark || klass.starts_with("active")) ? "w" : "n";
            auto size = klass.starts_with("cap") ? "15dp" : "19dp";
            auto icon = key == "maximize" && isMaximized ? "restore" : i->second;
            display = std::string("<img style='width:") + size + ";height:" + size +
                      ";vertical-align:middle;pointer-events:none;' src='ic-" + color + icon + "'/>";
        }
        std::string identifier;
        if (key == "copy" || key == "stats" || key == "rate" || key == "counter") {
            auto id = key + std::to_string(x);
            if (key == "rate") {
                id = key;
            }
            dynamic[id] = display;
            identifier = "id='" + id + "' ";
            display.clear();
        }
        out += "<div " + identifier + "class='" + klass + "' style='" + style + "'>" + display + "</div>";
    };
    bool visible = ready || loading.total;
    auto& m = ready ? manifest : loading;
    if (visible) {
        auto shortname = m.name;
        if (auto p = shortname.find(" V"); p != std::string::npos) {
            shortname.resize(p);
        }
        int count = 0;
        for (size_t i = 0; i < shortname.size(); i++) {
            if ((shortname[i] & 192) != 128) {
                count += uint8_t(shortname[i]) < 128 ? 1 : 2;
                if (count > 13) {
                    shortname.resize(i);
                    shortname += "…";
                    break;
                }
            }
        }
        int left = narrow ? 186 : 259;
        glass(18, 18, left, 46);
        elem(24, 24, 38, 34, "☰", "places", "icon");
        elem(62, 24, 134, 34, shortname, "file", "heading");
        if (!narrow) {
            elem(197, 24, 72, 34, dimension(m.dim), "dimension", "small");
        }
        int c = w / 2 - 103;
        glass(c, 18, 206, 46);
        elem(c + 5, 23, 65, 36, "立体", "iso",
             cam.mode == Projection::Spatial || cam.mode == Projection::Orthographic ? "selected" : "");
        elem(c + 71, 23, 65, 36, "俯视", "top", cam.top() ? "selected" : "");
        elem(c + 137, 23, 64, 36, "透视", "persp", cam.mode == Projection::Perspective ? "selected" : "");
        int x = w - 18 - (narrow ? 200 : 318);
        glass(x, 18, w - x - 18, 46);
        elem(x + 5, 24, narrow ? 74 : 180, 34, narrow ? "定位" : "搜索坐标   Ctrl K", "search", "small");
        elem(w - 138, 24, 38, 34, "↻", "refresh", "icon");
        elem(w - 98, 24, 38, 34, "截图", "shot", "small");
        elem(w - 60, 24, 35, 34, "•••", "menu");
        int toolWidth = narrow ? 218 : 245;
        int l = w / 2 - toolWidth / 2;
        glass(l, h - 68, toolWidth, 50);
        int j = 0;
        for (auto [k, t] : std::array<std::pair<std::string, std::string>, 5>{{{"move", "平移"},
                                                                               {"pick", "拾取"},
                                                                               {"measure", "测距"},
                                                                               {"layers", "图层"},
                                                                               {"clean", "隐藏"}}}) {
            int width = (toolWidth - 12) / 5;
            elem(l + 6 + j * width, h - 62, width - 2, 38, t, k, k == tool || k == panel ? "active" : "");
            ++j;
        }
        glass(w - 62, h - 198, 44, 125);
        elem(w - 59, h - 194, 38, 38, "+", "plus", "big");
        elem(w - 59, h - 155, 38, 38, "−", "minus", "big");
        elem(w - 59, h - 116, 38, 38, "全图", "fit", "small");
        auto a = selected.value_or(cam.position);
        std::string pos = "X " + std::to_string(int(floor(a.x))) + "   Y " +
                          std::to_string(int(floor(a.y))) + "   Z " + std::to_string(int(floor(a.z)));
        int side = std::min(narrow ? 198 : 228, l - 32);
        glass(18, h - 60, side, 42);
        elem(23, h - 56, side - 10, 34, pos, "copy", "small");
        int width = narrow ? 172 : 195;
        std::string status =
            busy            ? (loading.total
                                   ? std::to_string(100 * pages / std::max<size_t>(loading.expected, 1)) + "%  载入中"
                                   : "读取存档…")
            : failed        ? "加载失败"
            : notes.empty() ? "已就绪"
                            : "资源提示 " + std::to_string(notes.size());
        if (cam.top()) {
            status += "   ·   " + std::to_string(std::llround(cam.initial / cam.extent * 100)) + "%";
        } else if (!cam.planar()) {
            status += "   ·   " + std::to_string(int(std::round(speed))) + " 格/秒";
        }
        glass(w - width - 18, h - 60, width, 42);
        elem(w - width - 12, h - 56, width - 12, 34, status, "stats", "small");
        if (opts.showStats) {
            glass(18, 77, 268, 36);
            elem(30, 77, 248, 36,
                 std::to_string(int(fps)) + " FPS   ·   " + std::to_string(stats.visible) + " 页   ·   " +
                     std::to_string(stats.bytes >> 20) + " MiB",
                 "", "note");
        }
    } else if (panel != "roots") {
        const bool showRecent = !busy && !history.entries().empty();
        const int cardHeight = showRecent ? 412 : 250;
        int x = w / 2 - 220, y = (h - cardHeight) / 2;
        glass(x, y, 440, cardHeight);
        elem(x + 30, y + 23, 375, 44, busy ? "正在打开世界…" : "打开基岩版地图", "", "big");
        elem(x + 30, y + 73, 385, 30, "将存档文件夹、.mcworld 或 ZIP 拖入窗口", "", "small");
        elem(x + 30, y + 121, 180, 43, "选择文件夹", "folder", "selected");
        elem(x + 226, y + 121, 180, 43, "打开地图文件", "archive", "active");
        if (!showRecent) {
            elem(x + 30, y + 184, 384, 35, "只读预览   ·   原始存档保留在原处", "", "note");
        }
    }
    if ((!visible && !busy && !history.entries().empty() && panel.empty()) || panel == "recent") {
        const auto& entries = history.entries();
        const int x = w / 2 - 220;
        const int y = visible ? 75 : (h - 412) / 2 + 178;
        if (visible) {
            glass(x, y, 440, 232);
        }
        elem(x + 30, y + 5, 180, 32, "最近打开", "", "heading");
        if (recentPage > 0) {
            elem(x + 243, y + 5, 65, 32, "上一页", "recentPrev", "small");
        }
        if (recentPage + 3 < entries.size()) {
            elem(x + 311, y + 5, 65, 32, "下一页", "recentNext", "small");
        }
        if (visible) {
            elem(x + 382, y + 5, 36, 32, "×", "dismiss", "icon");
        }
        for (size_t i = recentPage; i < entries.size() && i < recentPage + 3; ++i) {
            const auto& entry = entries[i];
            const int row = y + 43 + int(i - recentPage) * 57;
            elem(x + 20, row, 400, 54, "", "recent:" + std::to_string(i));
            elem(x + 30, row + 2, 210, 26, entry.name, "", "recent-name");
            elem(x + 240, row + 2, 170, 26, dimension(entry.dimension) + "  ·  " + xyz(entry.view.position),
                 "", "note recent-position");
            auto path = utf(entry.path);
            if (entry.root != ".") {
                path += "  /  " + entry.root;
            }
            elem(x + 30, row + 26, 380, 22, path, "", "note recent-path");
        }
    }
    auto item = [&](int x, int y, int width, int i, std::string label, std::string cmd, bool on = false) {
        elem(x + 8, y + 8 + i * 36, width - 16, 34, label, cmd, on ? "selected small" : "small");
    };
    if (panel == "roots") {
        int x = w / 2 - 229, y = std::max(12, h / 2 - 162);
        glass(x, y, 458, 324);
        elem(x + 20, y + 9, 305, 35, "选择要打开的世界", "", "heading");
        elem(x + 365, y + 9, 79, 35, "取消", "dismiss", "small");
        for (size_t i = 0; i < 6 && rootPage + i < roots.size(); ++i) {
            auto idx = rootPage + i;
            item(x, y + 39, 458, int(i), roots[idx].empty() ? "根目录" : roots[idx],
                 "root:" + std::to_string(idx));
        }
        if (rootPage) {
            elem(x + 15, y + 272, 110, 36, "上一页", "rootPrev", "small");
        }
        if (rootPage + 6 < roots.size()) {
            elem(x + 332, y + 272, 110, 36, "下一页", "rootNext", "small");
        }
        elem(x + 195, y + 272, 120, 36,
             std::to_string(rootPage / 6 + 1) + " / " + std::to_string((roots.size() + 5) / 6), "", "note");
    } else if (panel == "menu" || panel == "file") {
        int x = panel == "file" ? 18 : w - 250;
        glass(x, 75, 232, 376);
        item(x, 75, 232, 0, "打开文件夹", "folder");
        item(x, 75, 232, 1, "打开 .mcworld / ZIP", "archive");
        item(x, 75, 232, 2, "最近打开", "recent");
        item(x, 75, 232, 9, "切换维度", "dimension");
        item(x, 75, 232, 3, dark ? "浅色外观" : "深色外观", "dark");
        item(x, 75, 232, 4, "资源包与性能", "stats");
        item(x, 75, 232, 5, "快捷键", "help");
        item(x, 75, 232, 6, "选择游戏资源目录", "game");
        item(x, 75, 232, 7, "完整重载   Shift F5", "reload");
        item(x, 75, 232, 8, cam.multisample ? "抗锯齿 · 开   F6" : "单采样 · 开   F6", "sampling");
    } else if (panel == "dimension") {
        int x = 18;
        glass(x, 75, 236, int(m.dims.size()) * 36 + 16);
        int i = 0;
        for (int dim : m.dims) {
            item(x, 75, 236, i++, dimension(dim), "dim:" + std::to_string(dim), dim == m.dim);
        }
    } else if (panel == "places") {
        glass(18, 75, 253, 124 + int(saved.size()) * 36);
        item(18, 75, 253, 0, "全图", "fit");
        item(18, 75, 253, 1, "＋  收藏当前视角", "save");
        int i = 0;
        for (auto& a : saved) {
            item(18, 75, 253, i + 2, xyz(a.position), "go:" + std::to_string(i));
            i++;
        }
        item(18, 75, 253, 2 + i, "关闭", "dismiss");
    } else if (panel == "layers") {
        int x = w / 2 - 114, y = h - 310;
        glass(x, y, 228, 230);
        item(x, y, 228, 0, "区块网格   G", "grid", grid);
        item(x, y, 228, 1, "显示流体   V", "water", water);
        item(x, y, 228, 2, cut >= 2048 ? "地下剖切" : "剖切高度 Y " + std::to_string(cut), "slice",
             cut < 2048);
        item(x, y, 228, 3, "升高一层   ]", "up");
        item(x, y, 228, 4, "降低一层   [", "down");
        item(x, y, 228, 5, "还原全部高度", "all");
    } else if (panel == "point") {
        glass(w - 287, 76, 267, 158);
        elem(w - 266, 88, 224, 32, "选取位置", "", "heading");
        item(w - 287, 110, 267, 0, coord(), "copy");
        item(w - 287, 110, 267, 1, "将视角移到此处", "focus");
        item(w - 287, 110, 267, 2, "关闭", "dismiss");
    } else if (panel == "search") {
        int x = w / 2 - 188;
        glass(x, 80, 376, 129);
        elem(x + 20, 89, 340, 28, "输入 X Y Z，空格分隔", "", "note");
        elem(x + 18, 120, 345, 36, search + " |", "", "heading");
        elem(x + 12, 160, 164, 36, "取消", "dismiss");
        elem(x + 187, 160, 174, 36, "前往", "jump", "active");
    } else if (panel == "stats" || panel == "help") {
        std::vector<std::string> info;
        if (panel == "help") {
            info = {"立体绕中心转 · Alt + 左键绕指定点 · 透视原地转向",
                    "中键、右键或 Q + 左键拖动平移 · 双击靠近",
                    "滚轮进退 / 俯视缩放 · WASD 移动 · 空格 / Shift 升降",
                    "P 透视    T 俯视    F 全图    F5 刷新地图和牌文",
                    "主键盘 = / − 调速   ·   右侧 + / − 前进后退",
                    "M 切书签    B 地点    更多切明暗",
                    "[ ] 剖切    Tab 隐藏 / 显示界面",
                    "已内置基础贴图 · 更多 → 选择游戏资源目录可替换",
                    "大地图自动分批绘制，临时缓存位于程序旁的 temp/"};
        } else {
            info = {"子区块  " + std::to_string(m.records) + "    绘制页  " + std::to_string(m.total),
                    "可见页  " + std::to_string(stats.visible) + "    实例缓冲  " +
                        std::to_string(stats.bytes >> 20) + " MiB",
                    "LOD 代理  " + std::to_string(stats.lod) + " 页    近景保真渲染",
                    "首批  " + std::to_string(int(first * 1000)) + " ms    全部  " +
                        std::to_string(int(total * 1000)) + " ms",
                    "资源提示  " + std::to_string(notes.size())};
            if (gpu->spilledBytes()) {
                info.push_back("按需绘制  " + std::to_string((gpu->spilledBytes() + 1048575) >> 20) +
                               " MiB");
            }
            for (size_t i = 0; i < std::min<size_t>(4, notes.size()); i++) {
                info.push_back(notes[i]);
            }
        }
        int x = w - 416;
        glass(x, 76, 398, int(info.size()) * 29 + 102);
        int row = 0;
        for (auto& t : info) {
            elem(x + 17, 85 + row++ * 29, 366, 29, t, "", "note");
        }
        elem(x + 12, 91 + row * 29, 370, 34, "视口统计", "toggleStats", opts.showStats ? "selected" : "");
        elem(x + 12, 128 + row * 29, 370, 34, "关闭", "dismiss");
    }
    h += 44;
    content = false;
    const int captionHeight = 44;

    hits.push_back({{0, 0, w, captionHeight}, "caption"});
    elem(0, 0, w, captionHeight, "", "", "titlebar");
    out += "<img style='position:absolute;left:15dp;top:10dp;width:24dp;height:24dp;' src='ic-napp'/>";
    elem(48, 0, 142, 43, "Map Previewer", "", "heading");
    if (visible) {
        elem(184, 9, 86, 26, "", "rate", "rate");
        dynamic["rate"] = fps > 0 ? std::to_string(int(std::round(fps))) + " FPS" : "FPS · 静止";
    }
    elem(w - 255, 7, 32, 30, "", "terms", "cap tool");
    elem(w - 219, 7, 32, 30, "", "github", "cap tool");
    elem(w - 183, 7, 32, 30, "", "theme", "cap tool");
    elem(w - 145, 14, 1, 16, "", "", "divider");
    elem(w - 138, 0, 46, 43, "", "minimize", "cap");
    elem(w - 92, 0, 46, 43, "", "maximize", "cap");
    elem(w - 46, 0, 46, 43, "", "close", "cap quit");
    if (panel == "theme") {
        const int x = w - 302;
        glass(x, 51, 190, 124);
        item(x, 51, 190, 0, "跟随系统", "theme-system", theme == Theme::System);
        item(x, 51, 190, 1, "浅色", "theme-light", theme == Theme::Light);
        item(x, 51, 190, 2, "深色", "theme-dark", theme == Theme::Dark);
    } else if (panel == "github") {
        int x = w - 352;
        glass(x, 51, 250, 160);
        item(x, 51, 250, 0, "项目仓库", "project-link");
        item(x, 51, 250, 1, "GitHub  /  RmlUi", "rml-link");
        item(x, 51, 250, 2, "GitHub  /  SDL", "sdl-link");
        item(x, 51, 250, 3, "GitHub  /  Amulet LevelDB", "db-link");
    } else if (panel == "terms") {
        int x = w - 498;
        glass(x, 51, 442, 218);
        elem(x + 20, 62, 390, 34, "使用说明与条款", "", "heading");
        elem(x + 20, 102, 403, 28, "只读预览。原存档保留在原处，临时副本退出时清理。", "", "small");
        elem(x + 20, 132, 403, 28, "基础材质已内置，可通过「更多」选择其他游戏资源。", "", "small");
        elem(x + 20, 162, 403, 28, "地图、资源包与第三方组件按各自许可使用。", "", "small");
        elem(x + 18, 210, 192, 38, "快捷键", "help", "selected");
        elem(x + 231, 210, 192, 38, "知道了", "dismiss", "active");
    }

    if (panel.empty() && !captionHover.empty()) {
        static const std::map<std::string, std::string> tips = {
            {"terms", "使用条款"},  {"github", "GitHub 仓库"}, {"theme", "外观主题"},
            {"minimize", "最小化"}, {"maximize", "最大化"},    {"close", "关闭"}};
        if (auto tip = tips.find(captionHover); tip != tips.end()) {
            for (const auto& button : hits) {
                if (button.second != captionHover) {
                    continue;
                }
                auto x = std::min(w - 114, int(button.first.x + button.first.z / 2) - 51);
                auto text = captionHover == "maximize" && isMaximized ? "还原" : tip->second;
                elem(x, 46, 102, 30, text, "", "tip");
                break;
            }
        }
    }
    if (!toast.empty()) {
        int a = std::min(w - 40, 600);
        glass((w - a) / 2, h - 126, a, 40);
        elem((w - a) / 2 + 7, h - 124, a - 14, 36, toast, "dismiss", "note");
    }
    std::string text = "<rml><head><style>" + css + "</style></head><body class='" +
                       (dark ? std::string("dark") : std::string("day")) + "'>" + out + "</body></rml>";
    if (text != layout) {
        if (doc) {
            doc->Close();
        }
        doc = ctx->LoadDocumentFromMemory(text);
        ensure(doc, "Invalid UI markup");
        doc->Show();
        layout = std::move(text);
        liveLabels.clear();
    }
    for (auto& [id, value] : dynamic) {
        if (liveLabels[id] == value) {
            continue;
        }
        if (auto* element = doc->GetElementById(id)) {
            element->SetInnerRML(value);
        }
        liveLabels[id] = value;
    }
    ctx->Update();
}
} // namespace mp
