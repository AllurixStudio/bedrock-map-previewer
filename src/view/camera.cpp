#include "view/camera.hpp"
#include <cmath>

namespace mp {
bool ViewPose::top() const {
    return mode == Projection::Top;
}

bool ViewPose::planar() const {
    return top() || mode == Projection::Orthographic;
}

double Camera::aspect() const {
    return double(width) / height;
}

double Camera::fov() const {
    return glm::radians(mode == Projection::Perspective ? 50.0 : 38.0);
}

Point Camera::back() const {
    if (top()) {
        return {0, 1, 0};
    }
    double a = glm::radians(yaw), b = glm::radians(pitch);
    return {sin(a) * cos(b), sin(b), cos(a) * cos(b)};
}

Point Camera::right() const {
    if (top()) {
        return {1, 0, 0};
    }
    return glm::normalize(glm::cross(Point(0, 1, 0), back()));
}

Point Camera::up() const {
    return glm::cross(back(), right());
}

Point Camera::eye() const {
    if (planar()) {
        return position + back() * (depth * 2 + extent);
    }
    return position;
}

// Used only for pan sensitivity, map-view transitions and draw cost estimation.
// Moving or turning the eye never depends on the previous target or extent.
double Camera::focusDistance() const {
    const double elevation = position.y - center.y;
    const double slope = back().y;
    if (std::abs(slope) > .1 && elevation * slope > 0) {
        return std::clamp(elevation / slope, 8., 4 * depth);
    }
    return std::max(8., glm::length(position - center) - depth * .5);
}

double Camera::halfHeight() const {
    return planar() ? extent : focusDistance() * std::tan(fov() * .5);
}

glm::mat4 Camera::matrix() const {
    const auto offset = eye() - position;
    const auto view = glm::lookAt(offset, offset - back(), up());
    const double distance = glm::length(eye() - center);
    const double farClip = distance + depth + 100.;
    if (planar()) {
        return glm::mat4(glm::ortho(-extent * aspect(), extent * aspect(), -extent, extent, .01, farClip) *
                         view);
    }
    // A long, thin map can fill its bounding sphere while the camera is far above it.
    // Bound the nearest possible view-space depth, even along a corner ray. Leave
    // room for block models that protrude beyond the indexed subchunks.
    const auto outside = glm::max(glm::abs(position - center) - sceneHalfSize, Point(0));
    const double slope = std::tan(fov() * .5);
    const double longestRay = std::sqrt(1. + slope * slope * (1. + aspect() * aspect()));
    const double nearClip = std::max(.05, (glm::length(outside) - 16.) / longestRay);
    return glm::mat4(glm::perspective(fov(), aspect(), nearClip, farClip) * view);
}

void Camera::setSceneBounds(const Bounds& bounds) {
    if (!bounds.valid()) {
        return;
    }
    const Point lo(bounds.x, bounds.y, bounds.z);
    const Point hi = Point(bounds.u, bounds.v, bounds.w) + 1.;
    center = (lo + hi) * .5;
    sceneHalfSize = (hi - lo) * .5;
    depth = glm::length(hi - lo);
}

void Camera::frame(const Bounds& b, double heading, double tilt) {
    if (!b.valid()) {
        return;
    }
    setSceneBounds(b);
    const Point a = center - sceneHalfSize, v = center + sceneHalfSize;
    yaw = heading;
    pitch = std::clamp(tilt, -89., 89.);
    initial = std::max(12., .51 * std::max((v.x - a.x) / aspect(), v.z - a.z));
    double span = 12.;
    // Fit every corner, including the larger apparent size of the near edge.
    for (double x : {a.x, v.x}) {
        for (double y : {a.y, v.y}) {
            for (double z : {a.z, v.z}) {
                const auto corner = Point(x, y, z) - center;
                const double limit = std::max(std::abs(glm::dot(corner, right())) / aspect(),
                                              std::abs(glm::dot(corner, up())));
                const double nearEdge = planar() ? 0. : glm::dot(corner, back()) * std::tan(fov() * .5);
                span = std::max(span, limit * 1.02 + nearEdge);
            }
        }
    }
    focus(center, span);
    if (mode == Projection::Spatial) {
        overviewDistance = orbitDistance;
    }
}

void Camera::focus(Point point, double halfSpan) {
    overviewDistance = 0;
    if (planar()) {
        extent = halfSpan;
        position = point;
    } else {
        orbitDistance = halfSpan / std::tan(fov() * .5);
        position = point + back() * orbitDistance;
    }
}

void Camera::switchTo(Projection projection) {
    if (projection == mode) {
        return;
    }
    if (projection == Projection::Top && !planar()) {
        returnMode = mode;
        const double distance = mode == Projection::Spatial ? orbitDistance : focusDistance();
        extent = distance * std::tan(fov() * .5);
        position -= back() * distance;
    } else if (top()) {
        // Undo the top-view transition with the lens that was active on entry.
        mode = returnMode;
        const double previousOverview = overviewDistance;
        focus(position, extent);
        overviewDistance = previousOverview;
    }
    if (projection == Projection::Perspective) {
        overviewDistance = 0;
    }
    mode = projection;
}

bool Camera::overview() const {
    // Keep the full-map framing point until the user has moved in by 1.5x.
    return overviewDistance > 0 && orbitDistance * 1.5 >= overviewDistance;
}

Point Camera::centerAnchor() const {
    return position - back() * orbitDistance;
}

void Camera::setWorkingPlane(Point surface) {
    const double distance = glm::dot(position - surface, back());
    if (std::isfinite(distance) && distance > 0) {
        orbitDistance = distance;
        overviewDistance = 0;
    }
}

void Camera::turn(double dx, double dy) {
    if (!planar()) {
        const double degreesPerPixel =
            mode == Projection::Spatial ? 180. / std::max(360, height) : glm::degrees(fov()) / height * 1.5;
        yaw = std::remainder(yaw - dx * degreesPerPixel, 360.);
        pitch = std::clamp(pitch + dy * degreesPerPixel, -89., 89.);
    }
}

void Camera::orbit(const Point& anchor, double dx, double dy) {
    if (mode != Projection::Spatial) {
        turn(dx, dy);
        return;
    }

    // Keep all three eye-space coordinates of the clicked surface fixed. A radius
    // alone would recenter an off-axis point when the drag begins.
    const Point offset = position - anchor;
    const double horizontal = glm::dot(offset, right());
    const double vertical = glm::dot(offset, up());
    const double distance = glm::dot(offset, back());
    turn(dx, dy);
    position = anchor + horizontal * right() + vertical * up() + distance * back();
}

void Camera::shift(double dx, double dy) {
    // Screen-space panning uses one stable plane for the entire gesture.
    const double span = mode == Projection::Spatial ? orbitDistance * std::tan(fov() * .5) : halfHeight();
    position += (-dx * right() + dy * up()) * (2 * span / height);
}

void Camera::scroll(double steps, double speed, double mx, double my) {
    if (!std::isfinite(steps)) {
        return;
    }
    if (!planar()) {
        const double travel = steps * speed * .25;
        position -= back() * travel;
        if (mode == Projection::Spatial) {
            orbitDistance = std::max(.05, orbitDistance - travel);
            if (!overview()) {
                overviewDistance = 0;
            }
        }
        return;
    }
    const auto anchor = (2.0 * mx - 1.0) * aspect() * right() + (1.0 - 2.0 * my) * up();
    const double previous = extent;
    extent = std::clamp(previous * std::pow(.83, steps), .025, std::max(depth * 1.6, 100.));
    position += (previous - extent) * anchor;
}

Point Camera::point(double x, double y, double depth) const {
    auto v = glm::inverse(glm::dmat4(matrix())) * glm::dvec4(x * 2 - 1, 1 - y * 2, 2 * depth - 1, 1);
    return position + Point(v) / v.w;
}
} // namespace mp
