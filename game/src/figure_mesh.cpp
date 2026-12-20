#include "figure_mesh.hpp"
#include <cgltf.h>
#include <cstdio>

namespace {
template <typename T>
std::vector<T> readAccessor(const cgltf_accessor* a, int comps) {
    std::vector<T> out(a->count * comps);
    std::vector<float> tmp(comps);
    for (cgltf_size i = 0; i < a->count; ++i) {
        if constexpr (std::is_same_v<T, float>) {
            cgltf_accessor_read_float(a, i, &out[i * comps], comps);
        } else {
            cgltf_uint u[4] = {};
            cgltf_accessor_read_uint(a, i, u, comps);
            for (int c = 0; c < comps; ++c) out[i * comps + c] = (T)u[c];
        }
    }
    return out;
}
}  // namespace

bool FigureMesh::load(const std::string& path, std::string* err) {
    cgltf_options opt{};
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&opt, path.c_str(), &data) != cgltf_result_success ||
        cgltf_load_buffers(&opt, data, path.c_str()) != cgltf_result_success) {
        if (err) *err = "cannot read " + path;
        if (data) cgltf_free(data);
        return false;
    }
    lo = {1e9f, 1e9f, 1e9f};
    hi = {-1e9f, -1e9f, -1e9f};
    for (cgltf_size mi = 0; mi < data->meshes_count; ++mi) {
        const cgltf_mesh& mesh = data->meshes[mi];
        for (cgltf_size pi = 0; pi < mesh.primitives_count; ++pi) {
            const cgltf_primitive& prim = mesh.primitives[pi];
            const cgltf_accessor *pos = nullptr, *nrm = nullptr, *col = nullptr, *jnt = nullptr, *wgt = nullptr;
            for (cgltf_size k = 0; k < prim.attributes_count; ++k) {
                const auto& at = prim.attributes[k];
                if (at.type == cgltf_attribute_type_position) pos = at.data;
                else if (at.type == cgltf_attribute_type_normal) nrm = at.data;
                else if (at.type == cgltf_attribute_type_color) col = at.data;
                else if (at.type == cgltf_attribute_type_joints) jnt = at.data;
                else if (at.type == cgltf_attribute_type_weights) wgt = at.data;
            }
            if (!pos || !nrm || !jnt || !wgt || !prim.indices) continue;
            FigurePart part;
            if (prim.material) {
                part.name = prim.material->name ? prim.material->name : "";
                const auto& pbr = prim.material->pbr_metallic_roughness;
                part.base = {pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2]};
                part.roughness = pbr.roughness_factor;
                part.doubleSided = prim.material->double_sided;
            }
            auto P = readAccessor<float>(pos, 3);
            auto N = readAccessor<float>(nrm, 3);
            auto J = readAccessor<float>(jnt, 4);   // joints as float (exact for < 2^24)
            auto W = readAccessor<float>(wgt, 4);
            // glb is Y-up (root node rotates the physics Z-up frame); convert back
            // to the physics frame: (x, y, z)_zup = (x, -z, y)_yup.
            for (auto* A : {&P, &N})
                for (size_t i = 0; i + 2 < A->size(); i += 3) {
                    const float y = (*A)[i + 1], z = (*A)[i + 2];
                    (*A)[i + 1] = -z; (*A)[i + 2] = y;
                }
            std::vector<float> C;
            if (col) {
                const int nc = cgltf_num_components(col->type);
                auto c = readAccessor<float>(col, nc);
                C.resize(pos->count * 3);
                for (cgltf_size i = 0; i < pos->count; ++i)
                    for (int k = 0; k < 3; ++k) C[i * 3 + k] = c[i * nc + k];
                part.vertexColor = true;
            } else {
                C.assign(pos->count * 3, 1.f);
            }
            for (cgltf_size i = 0; i < pos->count; ++i) {
                lo = {std::min(lo.x, P[i * 3]), std::min(lo.y, P[i * 3 + 1]), std::min(lo.z, P[i * 3 + 2])};
                hi = {std::max(hi.x, P[i * 3]), std::max(hi.y, P[i * 3 + 1]), std::max(hi.z, P[i * 3 + 2])};
            }
            std::vector<unsigned> idx(prim.indices->count);
            for (cgltf_size i = 0; i < prim.indices->count; ++i) idx[i] = (unsigned)cgltf_accessor_read_index(prim.indices, i);

            glGenVertexArrays(1, &part.vao);
            glBindVertexArray(part.vao);
            glGenBuffers(5, part.vbo);
            const std::vector<float>* src[5] = {&P, &N, &C, &J, &W};
            const int comps[5] = {3, 3, 3, 4, 4};
            for (int b = 0; b < 5; ++b) {
                glBindBuffer(GL_ARRAY_BUFFER, part.vbo[b]);
                glBufferData(GL_ARRAY_BUFFER, src[b]->size() * sizeof(float), src[b]->data(), GL_STATIC_DRAW);
                glEnableVertexAttribArray(b);
                glVertexAttribPointer(b, comps[b], GL_FLOAT, GL_FALSE, 0, nullptr);
            }
            glGenBuffers(1, &part.ebo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, part.ebo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned), idx.data(), GL_STATIC_DRAW);
            part.count = (GLsizei)idx.size();
            glBindVertexArray(0);
            parts.push_back(part);
        }
    }
    cgltf_free(data);
    if (parts.empty()) { if (err) *err = "no skinned primitives in " + path; return false; }
    return true;
}
