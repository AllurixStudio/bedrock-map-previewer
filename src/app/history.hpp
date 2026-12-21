#pragma once
#include "view/camera.hpp"

namespace mp {
struct RecentMap {
    Path path;
    std::string name, root;
    int dimension = 0;
    ViewPose view;
};

class History {
    Path file;
    std::vector<RecentMap> items;

  public:
    explicit History(Path path);
    const std::vector<RecentMap>& entries() const;
    const RecentMap* find(const Input& input) const;
    bool remember(const Input& active, const std::string& name, const ViewPose& view);
};
} // namespace mp
