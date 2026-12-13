#pragma once
#include "Renderer.h"
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <stb_image.h>
#include <random>

namespace Eugenix::Vulkan::Tutorial
{
    using Vertices = std::vector<Vertex>;

    inline mat4 world(vec3 p, vec3 scale, float angle = 0)
    {
        return glm::scale(rotate(translate(mat4(1), p), angle, vec3(0, 1, 0)), scale);
    }

    inline Vertices quad(vec3 center, vec3 x, vec3 y)
    {
        Vertices data;
        for (int i : {0, 1, 2, 2, 3, 0})
        {
            float u = float(i == 1 || i == 2), v = float(i >= 2);
            data.emplace_back(center + x * (2 * u - 1) + y * (2 * v - 1), normalize(cross(x, y)),
                              vec2(u, 1 - v));
        }
        return data;
    }

    inline Vertices box()
    {
        return {

            {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}},
            {{0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}},
            {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}},
            {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}},
            {{-0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}},
            {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}},

            {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
            {{0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
            {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
            {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
            {{-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
            {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},

            {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
            {{-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
            {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
            {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
            {{-0.5f, -0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
            {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},

            {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
            {{0.5f, 0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
            {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
            {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
            {{0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
            {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},

            {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
            {{0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 1.0f}},
            {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}},
            {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}},
            {{-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}},
            {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},

            {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}},
            {{0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
            {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
            {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
            {{-0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
            {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}}};
    }

    template <class F> Vertices grid(int width, int height, F vertex)
    {
        Vertices data;
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
            {
                for (int i : {0, 1, 2, 2, 3, 0})
                    data.push_back(
                        vertex(float(x + (i == 1 || i == 2)) / width, float(y + (i >= 2)) / height));
            }
        return data;
    }

    inline Vertices floorVertices()
    {
        return {{{5.0f, -0.5f, 5.0f}, {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f}},
                {{-5.0f, -0.5f, 5.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
                {{-5.0f, -0.5f, -5.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 2.0f}},

                {{5.0f, -0.5f, 5.0f}, {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f}},
                {{-5.0f, -0.5f, -5.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 2.0f}},
                {{5.0f, -0.5f, -5.0f}, {0.0f, 1.0f, 0.0f}, {2.0f, 2.0f}}};
    }
    inline mat4 convert(aiMatrix4x4 m)
    {
        mat4 result;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                result[j][i] = m[i][j];
        return result;
    }

    struct Model
    {
        Assimp::Importer importer;
        const aiScene* source{};
        std::map<std::string, int> joints;
        std::vector<mat4> offsets, pose;
        mat4 fit{1};

        Result<Vertices> load(const fs::path& path, bool skinned, bool bakeTransforms = true)
        {
            source = importer.ReadFile(path.string(), aiProcess_Triangulate | aiProcess_GenSmoothNormals |
                                                          aiProcess_LimitBoneWeights |
                                                          (!bakeTransforms ? aiProcess_JoinIdenticalVertices
                                                           : skinned       ? 0
                                                                           : aiProcess_PreTransformVertices));
            if (!source || !source->mNumMeshes || (skinned && !source->mNumAnimations))
                return fail(ErrorKind::Asset, path.string() + ": " + importer.GetErrorString());
            Vertices result;
            vec3 lo(1e9f), hi(-1e9f);
            for (unsigned i = 0; i < source->mNumMeshes; i++)
            {
                auto& m = *source->mMeshes[i];
                if (!m.HasNormals() || !m.HasPositions())
                    return fail(ErrorKind::Asset, "Missing mesh positions or normals in " + path.string());
                Vertices unique;
                for (unsigned k = 0; k < m.mNumVertices; k++)
                {
                    auto p = m.mVertices[k], n = m.mNormals[k];
                    auto uv = m.HasTextureCoords(0) ? m.mTextureCoords[0][k] : aiVector3D{};
                    vec3 pos(p.x, p.y, p.z);
                    lo = glm::min(lo, pos);
                    hi = glm::max(hi, pos);
                    unique.emplace_back(pos, vec3(n.x, n.y, n.z), vec2(uv.x, 1 - uv.y));
                    unique.back().uv.z = float(i);
                }
                for (unsigned k = 0; k < m.mNumBones; k++)
                {
                    auto& b = *m.mBones[k];
                    auto [it, added] = joints.emplace(b.mName.C_Str(), int(joints.size()));
                    if (added)
                        offsets.push_back(convert(b.mOffsetMatrix));
                    for (unsigned w = 0; w < b.mNumWeights; w++)
                    {
                        auto weight = b.mWeights[w];
                        if (weight.mVertexId >= unique.size())
                            return fail(ErrorKind::Asset, "Invalid bone vertex index");
                        auto& v = unique[weight.mVertexId];
                        for (int j = 0; j < 4; j++)
                            if (v.weights[j] == 0)
                            {
                                v.weights[j] = weight.mWeight;
                                v.joints[j] = it->second;
                                break;
                            }
                    }
                }
                for (unsigned f = 0; f < m.mNumFaces; f++)
                    if (m.mFaces[f].mNumIndices == 3)
                        for (int j = 0; j < 3; j++)
                        {
                            auto index = m.mFaces[f].mIndices[j];
                            if (index >= unique.size())
                                return fail(ErrorKind::Asset, "Invalid triangle index");
                            result.push_back(unique[index]);
                        }
            }
            if (result.empty())
                return fail(ErrorKind::Asset, "No triangles in " + path.string());
            if (source->mNumAnimations)
                for (unsigned i = 0; i < source->mAnimations[0]->mNumChannels; ++i)
                {
                    const auto* c = source->mAnimations[0]->mChannels[i];
                    if (!c->mNumPositionKeys || !c->mNumRotationKeys || !c->mNumScalingKeys)
                        return fail(ErrorKind::Asset, "Missing animation keys");
                }
            pose.resize(joints.size(), mat4(1));
            fit = translate(scale(mat4(1), vec3(3.8f / length(hi - lo))), -(lo + hi) * .5f);
            return result;
        }

        template <class Key, class BlendFn>
        static auto interpolate(Key* keys, unsigned count, double time, BlendFn blend)
        {
            unsigned i = 0;
            while (i + 1 < count && keys[i + 1].mTime <= time)
                ++i;
            if (i + 1 == count)
                return keys[i].mValue;
            float t = float((time - keys[i].mTime) / (keys[i + 1].mTime - keys[i].mTime));
            return blend(keys[i].mValue, keys[i + 1].mValue, glm::clamp(t, 0.f, 1.f));
        }

        void animate(float seconds)
        {
            auto& a = *source->mAnimations[0];
            double tick =
                fmod(seconds * (a.mTicksPerSecond ? a.mTicksPerSecond : 25), std::max(a.mDuration, 1.0));
            auto visit = [&](auto& self, aiNode* node, mat4 parent) -> void
            {
                mat4 local = convert(node->mTransformation);
                for (unsigned i = 0; i < a.mNumChannels; i++)
                {
                    auto c = a.mChannels[i];
                    if (c->mNodeName != node->mName)
                        continue;
                    auto lerp = [](auto x, auto y, float f) { return x + (y - x) * f; };
                    auto p = interpolate(c->mPositionKeys, c->mNumPositionKeys, tick, lerp);
                    auto s = interpolate(c->mScalingKeys, c->mNumScalingKeys, tick, lerp);
                    auto r = interpolate(c->mRotationKeys, c->mNumRotationKeys, tick,
                                         [](auto x, auto y, float f)
                                         {
                                             aiQuaternion q;
                                             aiQuaternion::Interpolate(q, x, y, f);
                                             return q.Normalize();
                                         });
                    local = convert(aiMatrix4x4(s, r, p));
                    break;
                }
                mat4 global = parent * local;
                if (auto it = joints.find(node->mName.C_Str()); it != joints.end())
                    pose[it->second] = global * offsets[it->second];
                for (unsigned i = 0; i < node->mNumChildren; i++)
                    self(self, node->mChildren[i], global);
            };
            visit(visit, source->mRootNode, inverse(convert(source->mRootNode->mTransformation)));
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
