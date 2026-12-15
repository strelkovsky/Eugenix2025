#define STB_IMAGE_IMPLEMENTATION
#include "SandboxCommon/Assets/PbrModel.h"
#include "SandboxCommon/Assets/Skybox.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
    using namespace Eugenix;
    namespace Pbr = Sandbox::Pbr;
    int failures{};

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    void checkMesh()
    {
        aiMesh mesh;
        check(!Assets::ValidTriangles(mesh), "Empty mesh");
        mesh.mNumVertices = 3;
        mesh.mVertices = new aiVector3D[3]{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
        mesh.mNumFaces = 1;
        mesh.mFaces = new aiFace[1];
        auto& face = mesh.mFaces[0];
        face.mIndices = new unsigned[3]{0, 2, 1};
        face.mNumIndices = 2;
        check(!Assets::ValidTriangles(mesh), "Non-triangle face");
        face.mNumIndices = 3;
        check(Assets::ValidTriangles(mesh), "Valid triangle");

        std::vector<Assets::MeshVertex> vertices;
        std::vector<uint32_t> indices;
        for (int i = 0; i < 2; ++i)
            Assets::AppendMesh(mesh, vertices, indices, [](const auto& v) { return v; });
        check(vertices.size() == 6 && vertices[4].position.x == 1 && vertices[1].normal == glm::vec3(0) &&
                  vertices[0].uv == glm::vec2(0),
              "Optional vertex attributes");
        check(indices == std::vector<uint32_t>{0, 2, 1, 0, 2, 1}, "Local indices and winding");
        face.mIndices[1] = 3;
        check(!Assets::ValidTriangles(mesh), "Out-of-bounds index");
    }

    void checkImages(const Pbr::Model& helmet, const Pbr::Model& wicker)
    {
        const auto& file = helmet.baseColor.path;
        const auto original = Assets::LoadImage(file);
        const auto rgba = Assets::LoadImage(file, Assets::ImageChannels::RGBA);
        check(original && rgba && original->channels == 3 && rgba->channels == 4 &&
                  original->size() * 4 == rgba->size() * 3 && rgba->pixels[3] == 255 &&
                  std::equal(original->pixels.get(), original->pixels.get() + 3, rgba->pixels.get()),
              "Preserve RGB or expand to RGBA");
        check(!Assets::LoadImage(file.parent_path() / "DamagedHelmet.gltf"), "Invalid image data");

        const auto names = Sandbox::SkyboxPaths("sky");
        check(names.front().filename() == "right.jpg" && names.back().filename() == "back.jpg",
              "Skybox order");
        Assets::CubemapPaths faces;
        faces.fill(wicker.normal.path);
        faces[1] = wicker.baseColor.path;
        const auto cube = Assets::LoadCubemap(faces);
        const auto second = Assets::LoadImage(faces[1], Assets::ImageChannels::RGBA);
        check(cube && second && cube->Valid() && cube->layers == 6 &&
                  std::equal(second->pixels.get(), second->pixels.get() + second->size(),
                             cube->pixels.data() + second->size()),
              "Contiguous cubemap faces");
        faces[1] = file;
        check(!Assets::LoadCubemap(faces), "Mismatched cubemap dimensions");
    }

    void checkModel(const Pbr::Model& model, std::size_t count)
    {
        const auto& mesh = model.mesh;
        check(!mesh.vertices.empty() && mesh.indices.size() == count &&
                  *std::max_element(mesh.indices.begin(), mesh.indices.end()) < mesh.vertices.size(),
              "Imported triangle indices");
        const auto bounds = mesh.Bounds();
        check(bounds && std::ranges::all_of(
                            mesh.vertices,
                            [&](const auto& v)
                            {
                                const auto offset = glm::dvec3(v.position) - glm::dvec3(bounds->box.center);
                                return glm::all(glm::lessThanEqual(glm::abs(offset),
                                                                   glm::dvec3(bounds->box.extents))) &&
                                       glm::length(offset) <= bounds->sphere.radius;
                            }),
              "Box and sphere contain all baked Assimp vertices");
        check(model.baseColor.srgb && !model.normal.srgb && !model.metallicRoughness.srgb,
              "PBR map color spaces");
        check(model.factors.baseColor == glm::vec4(1) && model.factors.metallic == 1 &&
                  model.factors.roughness == 1,
              "PBR factors");
    }
} // namespace

int main()
{
    checkMesh();
    const auto helmet = Pbr::Load(Pbr::Asset::DamagedHelmet);
    const auto wicker = Pbr::Load(Pbr::Asset::ClearcoatWicker);
    if (!helmet || !wicker)
    {
        std::fprintf(stderr, "%s\n", (!helmet ? helmet.error() : wicker.error()).c_str());
        return 1;
    }

    checkModel(*helmet, 46356);
    checkModel(*wicker, 9216);
    check(helmet->emissive.srgb && !helmet->occlusion.srgb &&
              helmet->occlusion.path.filename() == "Default_AO.jpg",
          "Helmet maps");
    check(!wicker->clearcoatNormal.srgb &&
              wicker->clearcoatNormal.path.filename() == "clearcoat_normal.png" &&
              wicker->factors.clearcoat == 1 && std::abs(wicker->factors.coatRoughness - 0.1f) < 1.e-6f,
          "Clearcoat properties");
    checkImages(*helmet, *wicker);
    check(!Pbr::Import("missing.gltf", Pbr::Asset::DamagedHelmet), "Missing model");
    return failures == 0 ? 0 : 1;
}
