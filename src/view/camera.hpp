#pragma once
#include "terrain/terrain.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace mp {
// Orthographic is retained for reproducible legacy CLI captures, not interactive 3D.
enum class Projection { Spatial, Perspective, Top, Orthographic };

struct ViewPose {
    // Eye in a 3D view; map center in a planar view.
    Point position{0};
    double yaw = -26, pitch = 47;
    double extent = 100;
    // The last working plane follows the eye when the center ray sees sky.
    double orbitDistance = 16;
    double overviewDistance = 0;
    Projection mode = Projection::Spatial;
    Projection returnMode = Projection::Spatial;
    bool planar() const;
    bool top() const;
};

struct Camera : ViewPose {
    Point center{0};
    double initial = 100, depth = 200;
    bool multisample = true;
    int width = 1280, height = 800;
    double aspect() const;
    double fov() const;
    Point back() const;
    Point right() const;
    Point up() const;
    Point eye() const;
    double halfHeight() const;
    glm::mat4 matrix() const;
    void setSceneBounds(const Bounds& bounds);
    void frame(const Bounds& b, double heading = -26, double tilt = 47);
    void focus(Point point, double halfSpan);
    void switchTo(Projection projection);
    bool overview() const;
    Point centerAnchor() const;
    void setWorkingPlane(Point surface);
    void turn(double dx, double dy);
    void orbit(const Point& anchor, double dx, double dy);
    void shift(double dx, double dy);
    void scroll(double steps, double speed, double mx = .5, double my = .5);
    Point point(double x, double y, double depth) const;

  private:
    Point sceneHalfSize{0};
    double focusDistance() const;
};
} // namespace mp
