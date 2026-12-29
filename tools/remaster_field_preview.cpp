// Renders a field scene written by tools/build_field_scene.py with the CPU
// reference renderer. Offline development tool; not connected to the game.
#include "software_renderer.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <string>

using namespace craftknight::remaster;

namespace {
bool load_rgba(const std::string& path, SurfaceTexture* out) {
    std::ifstream in(path, std::ios::binary);
    std::uint16_t size[2]{};
    if (!in.read(reinterpret_cast<char*>(size), 4)) return false;
    out->width = size[0];
    out->height = size[1];
    out->pixels.resize(static_cast<std::size_t>(size[0]) * size[1]);
    return static_cast<bool>(in.read(reinterpret_cast<char*>(out->pixels.data()),
                                     static_cast<std::streamsize>(out->pixels.size() * 4)));
}
bool read_vec(std::istream& in, Vec3* v) { return static_cast<bool>(in >> v->x >> v->y >> v->z); }
}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: remaster_field_preview SCENE.txt OUT.ppm\n";
        return 2;
    }
    std::ifstream in(argv[1]);
    const std::string dir = std::string(argv[1]).substr(0, std::string(argv[1]).find_last_of('/') + 1);
    Scene scene;
    scene.lighting.directional.ambient = 1.0f;  // original colours, unchanged
    scene.lighting.directional.diffuse = 0.0f;
    std::map<std::string, std::uint32_t> materials;
    int width = 0, height = 0, next_sprite = 1;
    for (std::string word; in >> word;) {
        if (word == "size") {
            in >> width >> height;
        } else if (word == "clear") {
            int r, g, b;
            in >> r >> g >> b;
            scene.clear_color = {static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g),
                                 static_cast<std::uint8_t>(b), 255};
        } else if (word == "camera") {
            scene.camera.projection = CameraProjection::Orthographic;
            if (!read_vec(in, &scene.camera.position) || !read_vec(in, &scene.camera.target) ||
                !(in >> scene.camera.orthographic_height))
                return 2;
            scene.camera.world_up = {0.0f, 0.0f, 1.0f};
        } else if (word == "quad") {
            std::string name;
            float tint = 1.0f;
            in >> name >> tint;
            const std::string key = name + "@" + std::to_string(tint);
            if (!materials.count(key)) {
                SurfaceMaterial m;
                if (!load_rgba(dir + name, &m.albedo)) return 2;
                const auto t = static_cast<std::uint8_t>(255.0f * tint);
                m.tint = {t, t, t, 255};
                materials[key] = static_cast<std::uint32_t>(scene.materials.size());
                scene.materials.push_back(std::move(m));
            }
            Mesh mesh;
            for (int i = 0; i < 4; ++i) {
                Vertex v;
                if (!read_vec(in, &v.position) || !(in >> v.u >> v.v)) return 2;
                v.normal = {0.0f, 0.0f, 1.0f};
                v.tangent = {1.0f, 0.0f, 0.0f};
                v.bitangent = {0.0f, 1.0f, 0.0f};
                mesh.vertices.push_back(v);
            }
            for (const auto& t : {std::pair<int, int>{1, 2}, std::pair<int, int>{2, 3}}) {
                Triangle tri;
                tri.a = 0;
                tri.b = static_cast<std::uint32_t>(t.first);
                tri.c = static_cast<std::uint32_t>(t.second);
                tri.material_index = materials[key];
                mesh.triangles.push_back(tri);
            }
            scene.meshes.push_back(std::move(mesh));
        } else if (word == "sprite") {
            std::string name;
            PixelSprite s;
            SurfaceTexture texture;
            in >> name;
            if (!load_rgba(dir + name, &texture) || !read_vec(in, &s.foot_position) ||
                !(in >> s.world_width >> s.world_height))
                return 2;
            s.id = static_cast<std::uint32_t>(next_sprite++);
            s.texture = {texture.width, texture.height, std::move(texture.pixels)};
            scene.sprites.push_back(std::move(s));
        }
    }
    Image image;
    std::string error;
    if (!SoftwareRenderer().render(scene, width, height, &image, nullptr, &error) ||
        !SoftwareRenderer::write_ppm(image, argv[2], &error)) {
        std::cerr << error << '\n';
        return 1;
    }
    return 0;
}
