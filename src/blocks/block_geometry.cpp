#include "blocks/block_model_internal.hpp"
#include <set>
#include <unordered_map>

namespace mp::blocks::detail {
namespace {
V3 add(V3 a, V3 b) {
    return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
}

V3 mul(V3 a, float f) {
    return {a[0] * f, a[1] * f, a[2] * f};
}

V3 modelPoint(V3 v) {
    return {-v[0], v[1], v[2]};
}

V3 modelAngles(V3 v) {
    return {-v[0], -v[1], v[2]};
}

float dot(V3 a, V3 b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

V3 cross(V3 a, V3 b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

template <size_t N> std::array<float, N> vector(const Json& a) {
    if (!a.is_array() || a.size() != N) {
        throw std::runtime_error("Invalid block geometry vector: " + a.dump());
    }
    std::array<float, N> v{};
    for (size_t i = 0; i < N; ++i) {
        v[i] = a.at(i).get<float>();
        if (!std::isfinite(v[i])) {
            throw std::runtime_error("Nonfinite block geometry coordinate");
        }
    }
    return v;
}

std::array<V3, 4> corners(V3 lo, V3 hi, int f) {
    static constexpr int order[6][4] = {{2, 0, 4, 6}, {7, 5, 1, 3}, {4, 0, 1, 5},
                                        {2, 6, 7, 3}, {3, 1, 0, 2}, {6, 4, 5, 7}};
    std::array<V3, 4> result;
    for (int i = 0; i < 4; ++i) {
        int bits = order[f][i];
        result[i] = {bits & 1 ? hi[0] : lo[0], bits & 2 ? hi[1] : lo[1], bits & 4 ? hi[2] : lo[2]};
    }
    return result;
}

void quad(BlockModel& model,
          const std::array<V3, 4>& pos,
          const BlockSurface& surf,
          V2 uv,
          V2 uvSize,
          int angle) {
    if (angle % 90) {
        throw std::runtime_error("Unsupported non-quarter-turn block UV rotation");
    }
    std::array<BlockVertex, 4> verts;
    for (int i = 0; i < 4; ++i) {
        int k = ((i + angle / 90) % 4 + 4) % 4;
        verts[i] = {pos[i][0], pos[i][1], pos[i][2], uv[0] + (k >= 2 ? uvSize[0] : 0),
                    uv[1] + (k == 1 || k == 2 ? uvSize[1] : 0)};
    }
    for (int n = 1; n < 3; ++n) {
        BlockTriangle tri{{verts[0], verts[n], verts[n + 1]}, surf};
        auto normal = cross(add(pos[n], mul(pos[0], -1)), add(pos[n + 1], mul(pos[0], -1)));
        if (dot(normal, normal) > 1.e-16f) {
            model.triangles.push_back(std::move(tri));
        }
    }
}

// Vanilla cuboids keep the same texel density when clipped (e.g. side of a half slab).
V2 blockUv(V3 p, int face) {
    switch (face) {
    case 0:
        return {p[2], 1 - p[1]};
    case 1:
        return {1 - p[2], 1 - p[1]};
    case 2:
        return {p[0], 1 - p[2]};
    case 3:
        return {p[0], p[2]};
    case 4:
        return {1 - p[0], 1 - p[1]};
    default:
        return {p[0], 1 - p[1]};
    }
}

V2 dims(const Json& desc, bool netease, int texture) {
    if (netease) {
        const auto& a = desc.value("textures_descriptions", Json::array());
        if (texture >= 0 && size_t(texture) < a.size()) {
            return {a.at(texture).value("width", 16.f), a.at(texture).value("length", 16.f)};
        }
    }
    return {desc.value("texture_width", 16.f), desc.value("texture_height", 16.f)};
}

void cube(BlockModel& out,
          const Json& c,
          const Json& bone,
          const Json& desc,
          bool netease,
          const Transform& parent,
          const SurfaceLookup& surface) {
    auto lo = modelPoint(vec3(c.at("origin"))), size = vec3(c.at("size"));
    lo[0] -= size[0];
    auto hi = add(lo, size);
    float inflate = c.value("inflate", bone.value("inflate", 0.f));
    for (int i = 0; i < 3; ++i) {
        lo[i] -= inflate;
        hi[i] += inflate;
    }
    const auto middle = mul(add(lo, hi), .5f);
    auto pivot = c.contains("pivot") ? modelPoint(vec3(c.at("pivot"))) : middle;
    const Transform m =
        parent.compose(transform(pivot, modelAngles(vec3(c.value("rotation", Json({0, 0, 0}))))));
    auto uv = c.value("uv", Json({0, 0}));
    const float x = size[0], y = size[1], z = size[2];
    const float unwrap[6][4] = {{z + x, z, z, y}, {0, z, z, y}, {z + x, 0, x, z},
                                {z, 0, x, z},     {z, z, x, y}, {2 * z + x, z, x, y}};
    bool mirror = c.value("mirror", bone.value("mirror", false));
    for (int f = 0; f < 6; ++f) {
        int tex = c.value("texture", bone.value("texture", 0));
        std::string slot = faceNames[f];
        V2 origin{}, extent{};
        int angle = 0;
        if (uv.is_object()) {
            if (!uv.contains(faceNames[f])) {
                continue;
            }
            const auto& face = uv.at(faceNames[f]);
            origin = vector<2>(face.at("uv"));
            extent = vector<2>(face.value("uv_size", Json({unwrap[f][2], unwrap[f][3]})));
            tex = face.value("texture", tex);
            slot = face.value("material_instance", slot);
            angle = face.value(netease ? "rot" : "uv_rotation", 0);
            if (f == 2 || f == 3) {
                origin[0] += extent[0];
                origin[1] += extent[1];
                extent[0] = -extent[0];
                extent[1] = -extent[1];
            }
        } else {
            origin = vector<2>(uv);
            int source = mirror && f < 2 ? 1 - f : f;
            origin[0] += unwrap[source][0];
            origin[1] += unwrap[source][1];
            extent = {unwrap[source][2], unwrap[source][3]};
            if (f == 2 || f == 3) {
                origin[0] += extent[0];
                extent[0] = -extent[0];
            }
            if (f == 3) {
                origin[1] += extent[1];
                extent[1] = -extent[1];
            }
            if (mirror) {
                origin[0] += extent[0];
                extent[0] = -extent[0];
            }
        }
        V2 dim = dims(desc, netease, tex);
        if (dim[0] <= 0 || dim[1] <= 0) {
            throw std::runtime_error("Non-positive texture dimensions in geometry");
        }
        for (int i = 0; i < 2; ++i) {
            origin[i] /= dim[i];
            extent[i] /= dim[i];
        }
        auto points = corners(lo, hi, f);
        const V3 offset = netease ? V3{} : V3{.5f, 0, .5f};
        for (auto& point : points) {
            point = add(mul(m.point(point), 1.f / 16.f), offset);
        }
        quad(out, points, surface(f, slot, tex), origin, extent, angle);
    }
}

void polyMesh(BlockModel& out, const Json& mesh, const Transform& m, V2 dim, const BlockSurface& surf) {
    auto& pos = mesh.at("positions");
    auto& uvs = mesh.at("uvs");
    const bool normalized = mesh.value("normalized_uvs", false);
    if (dim[0] <= 0 || dim[1] <= 0) {
        throw std::runtime_error("Non-positive texture dimensions in poly_mesh");
    }
    auto vertex = [&](const Json& indices) {
        if (!indices.is_array() || indices.size() != 3) {
            throw std::runtime_error("Invalid poly_mesh indices");
        }
        auto p = add(mul(m.point(modelPoint(vec3(pos.at(indices.at(0).get<size_t>())))), 1 / 16.f),
                     {.5f, 0, .5f});
        // Polygon winding is preserved; the mesh builder derives its normals from the triangles.
        auto tex = vector<2>(uvs.at(indices.at(2).get<size_t>()));
        return BlockVertex{p[0], p[1], p[2], tex[0] / (normalized ? 1 : dim[0]),
                           1 - tex[1] / (normalized ? 1 : dim[1])};
    };
    auto emit = [&](const Json& poly) {
        if (!poly.is_array() || (poly.size() != 3 && poly.size() != 4)) {
            throw std::runtime_error("Expected triangle or quad mesh face");
        }
        auto a = vertex(poly[0]);
        for (size_t i = 1; i + 1 < poly.size(); ++i) {
            out.triangles.push_back({{a, vertex(poly[i + 1]), vertex(poly[i])}, surf, -1});
        }
    };
    const auto& polys = mesh.at("polys");
    if (polys.is_string()) {
        size_t n = polys == "tri_list" ? 3 : polys == "quad_list" ? 4 : 0;
        if (!n || pos.size() % n || pos.size() != uvs.size()) {
            throw std::runtime_error("Invalid sequential poly_mesh");
        }
        for (size_t i = 0; i < pos.size(); i += n) {
            Json indices = Json::array();
            for (size_t j = i; j < i + n; ++j) {
                indices.push_back({j, j, j});
            }
            emit(indices);
        }
    } else {
        for (const auto& poly : polys) {
            emit(poly);
        }
    }
}
} // namespace

V3 vec3(const Json& value) {
    return vector<3>(value);
}

V3 Transform::dir(const V3& v) const {
    return add(add(mul(x, v[0]), mul(y, v[1])), mul(z, v[2]));
}

V3 Transform::point(const V3& v) const {
    return add(t, dir(v));
}

Transform Transform::compose(const Transform& b) const {
    return {dir(b.x), dir(b.y), dir(b.z), point(b.t)};
}

Transform transform(V3 pivot, V3 rot, V3 translation, V3 scale) {
    constexpr float rad = .017453292519943295f;
    float a = std::cos(rot[0] * rad), b = std::sin(rot[0] * rad), c = std::cos(rot[1] * rad),
          d = std::sin(rot[1] * rad);
    float e = std::cos(rot[2] * rad), f = std::sin(rot[2] * rad);
    Transform m{mul({e * c, f * c, -d}, scale[0]),
                mul({e * d * b - f * a, f * d * b + e * a, c * b}, scale[1]),
                mul({e * d * a + f * b, f * d * a - e * b, c * a}, scale[2])};
    m.t = add(add(pivot, translation), mul(m.dir(pivot), -1));
    return m;
}

int boundary(const std::array<BlockVertex, 3>& vertices) {
    auto position = [](const BlockVertex& v) -> V3 {
        return {v.x, v.y, v.z};
    };
    auto a = position(vertices[0]);
    auto normal = cross(add(position(vertices[1]), mul(a, -1)), add(position(vertices[2]), mul(a, -1)));
    for (int f = 0; f < 6; ++f) {
        int axis = f / 2;
        if (normal[axis] * (f % 2 ? 1.f : -1.f) <= 0) {
            continue;
        }
        auto onFace = [&](const BlockVertex& v) {
            auto component = axis == 0 ? v.x : axis == 1 ? v.y : v.z;
            return std::abs(component - float(f % 2)) < 1.e-5f && v.x >= -1.e-5f && v.y >= -1.e-5f &&
                   v.z >= -1.e-5f && v.x <= 1.00001f && v.y <= 1.00001f && v.z <= 1.00001f;
        };
        if (std::all_of(vertices.begin(), vertices.end(), onFace)) {
            return f;
        }
    }
    return -1;
}

void applyTransform(BlockModel& model, const Transform& m) {
    const bool reflect = dot(m.x, cross(m.y, m.z)) < 0;
    for (auto& tri : model.triangles) {
        for (auto& v : tri.vertices) {
            auto p = m.point({v.x, v.y, v.z});
            v.x = p[0];
            v.y = p[1];
            v.z = p[2];
        }
        if (reflect) {
            std::swap(tri.vertices[1], tri.vertices[2]);
        }
        tri.boundary = boundary(tri.vertices);
    }
}

void note(BlockModel& model, std::string text, std::string code) {
    if (std::find(model.diagnostics.begin(), model.diagnostics.end(), text) == model.diagnostics.end()) {
        model.diagnostics.push_back(std::move(text));
        model.codes.push_back(std::move(code));
    }
}

void approximate(BlockModel& model, std::string text) {
    if (std::find(model.approximations.begin(), model.approximations.end(), text) ==
        model.approximations.end()) {
        model.approximations.push_back(std::move(text));
    }
}

void boxFace(BlockModel& model, V3 lo, V3 hi, int face, const BlockSurface& surface) {
    auto points = corners(lo, hi, face);
    V2 uv = blockUv(points[0], face), last = blockUv(points[2], face);
    quad(model, points, surface, uv, {last[0] - uv[0], last[1] - uv[1]}, 0);
}

void mappedFace(BlockModel& model, V3 lo, V3 hi, int face, const BlockSurface& surface, V2 uv, V2 extent) {
    quad(model, corners(lo, hi, face), surface, uv, extent, 0);
}

void box(BlockModel& model, V3 lo, V3 hi, const Faces& faces) {
    for (int f = 0; f < 6; ++f) {
        boxFace(model, lo, hi, f, faces[f]);
    }
}

void geometry(BlockModel& model,
              const Json& geom,
              bool netease,
              const SurfaceLookup& surface,
              const std::function<bool(const Json&)>& visible,
              const Json& bonesVisible) {
    const auto& bones = geom.at("bones");
    const auto& desc = geom.at("description");
    std::unordered_map<std::string, const Json*> byName;
    for (const auto& bone : bones) {
        if (!byName.emplace(bone.at("name").get<std::string>(), &bone).second) {
            throw std::runtime_error("Duplicate bone in block geometry");
        }
    }
    std::map<std::string, Transform> cache;
    std::set<std::string> visiting;
    auto pose = [&](auto& self, const std::string& name) -> Transform {
        if (auto t = cache.find(name); t != cache.end()) {
            return t->second;
        }
        if (!visiting.insert(name).second || visiting.size() > 128) {
            throw std::runtime_error("Invalid block bone hierarchy");
        }
        const auto& bone = *byName.at(name);
        auto result = transform(modelPoint(vec3(bone.value("pivot", Json({0, 0, 0})))),
                                modelAngles(vec3(bone.value("rotation", Json({0, 0, 0})))));
        if (bone.contains("parent")) {
            result = self(self, bone.at("parent")).compose(result);
        }
        visiting.erase(name);
        return cache.emplace(name, result).first->second;
    };
    for (const auto& bone : bones) {
        std::string name = bone.at("name");
        if (bonesVisible.contains(name) && !visible(bonesVisible.at(name))) {
            continue;
        }
        if (bone.contains("enable") && !visible(bone.at("enable"))) {
            continue;
        }
        auto matrix = pose(pose, name);
        for (const auto& c : bone.value("cubes", Json::array())) {
            cube(model, c, bone, desc, netease, matrix, surface);
        }
        if (bone.contains("poly_mesh")) {
            polyMesh(model, bone.at("poly_mesh"), matrix, dims(desc, netease, bone.value("texture", 0)),
                     surface(3, "*", bone.value("texture", 0)));
        }
        if (bone.contains("texture_meshes")) {
            note(model, "Unsupported block texture_meshes", "UNSUPPORTED_COMPONENT");
        }
    }
}
} // namespace mp::blocks::detail
