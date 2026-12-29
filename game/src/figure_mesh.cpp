#include "figure_mesh.hpp"
#include <cgltf.h>
#include <stb_image.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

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
// Decode an embedded (or external) glTF image into a mipmapped GL texture.
GLuint loadTexture(const cgltf_texture_view& view, bool srgb, const std::string& glbPath,
                   std::map<const cgltf_image*, GLuint>& cache, std::map<const cgltf_image*, GLuint>& cacheSrgb) {
    if (!view.texture || !view.texture->image) return 0;
    const cgltf_image* img = view.texture->image;
    auto& c = srgb ? cacheSrgb : cache;
    if (auto it = c.find(img); it != c.end()) return it->second;
    int w = 0, h = 0, n = 0;
    unsigned char* px = nullptr;
    if (img->buffer_view) {
        const auto* bv = img->buffer_view;
        const auto* bytes = static_cast<const unsigned char*>(bv->buffer->data) + bv->offset;
        px = stbi_load_from_memory(bytes, (int)bv->size, &w, &h, &n, 4);
    } else if (img->uri) {
        const std::string dir = glbPath.substr(0, glbPath.find_last_of('/') + 1);
        px = stbi_load((dir + img->uri).c_str(), &w, &h, &n, 4);
    }
    if (!px) { std::fprintf(stderr, "figure: cannot decode texture %s\n", img->name ? img->name : "?"); return 0; }
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    stbi_image_free(px);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    float aniso = 0;
    glGetFloatv(0x84FF /*GL_MAX_TEXTURE_MAX_ANISOTROPY*/, &aniso);
    if (aniso > 1) glTexParameterf(GL_TEXTURE_2D, 0x84FE /*GL_TEXTURE_MAX_ANISOTROPY*/, std::min(aniso, 8.f));
    glGetError();   // anisotropy is optional
    c[img] = t;
    return t;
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
    std::map<const cgltf_image*, GLuint> texCache, texCacheSrgb;
    lo = {1e9f, 1e9f, 1e9f};
    hi = {-1e9f, -1e9f, -1e9f};
    for (cgltf_size mi = 0; mi < data->meshes_count; ++mi) {
        const cgltf_mesh& mesh = data->meshes[mi];
        for (cgltf_size pi = 0; pi < mesh.primitives_count; ++pi) {
            const cgltf_primitive& prim = mesh.primitives[pi];
            const cgltf_accessor *pos = nullptr, *nrm = nullptr, *col = nullptr, *jnt = nullptr, *wgt = nullptr,
                                 *uv = nullptr, *tan = nullptr;
            for (cgltf_size k = 0; k < prim.attributes_count; ++k) {
                const auto& at = prim.attributes[k];
                if (at.type == cgltf_attribute_type_position) pos = at.data;
                else if (at.type == cgltf_attribute_type_normal) nrm = at.data;
                else if (at.type == cgltf_attribute_type_color) col = at.data;
                else if (at.type == cgltf_attribute_type_joints) jnt = at.data;
                else if (at.type == cgltf_attribute_type_weights) wgt = at.data;
                else if (at.type == cgltf_attribute_type_texcoord && at.index == 0) uv = at.data;
                else if (at.type == cgltf_attribute_type_tangent) tan = at.data;
            }
            if (!pos || !nrm || !jnt || !wgt || !prim.indices) continue;
            FigurePart part;
            if (prim.material) {
                part.name = prim.material->name ? prim.material->name : "";
                const auto& pbr = prim.material->pbr_metallic_roughness;
                part.base = {pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2]};
                part.roughness = pbr.roughness_factor;
                part.doubleSided = prim.material->double_sided;
                const auto* m = prim.material;
                if (uv) {
                    part.texBase = loadTexture(pbr.base_color_texture, true, path, texCache, texCacheSrgb);
                    part.texNormal = loadTexture(m->normal_texture, false, path, texCache, texCacheSrgb);
                    part.texORM = loadTexture(pbr.metallic_roughness_texture.texture ? pbr.metallic_roughness_texture
                                                                                      : m->occlusion_texture,
                                              false, path, texCache, texCacheSrgb);
                    part.texMask = loadTexture(m->emissive_texture, false, path, texCache, texCacheSrgb);
                    if (m->normal_texture.texture) part.normalScale = m->normal_texture.scale;
                    if (m->occlusion_texture.texture) part.aoStrength = m->occlusion_texture.scale;
                }
                if (m->alpha_mode == cgltf_alpha_mode_mask) part.alphaCutoff = m->alpha_cutoff;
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
            std::vector<float> UV = uv ? readAccessor<float>(uv, 2) : std::vector<float>(pos->count * 2, 0.f);
            std::vector<float> T;
            if (tan) {
                T = readAccessor<float>(tan, 4);   // w = handedness; the axis swap is a rotation, so w stays
                for (size_t i = 0; i + 3 < T.size(); i += 4) {
                    const float y = T[i + 1], z = T[i + 2];
                    T[i + 1] = -z; T[i + 2] = y;
                }
                part.hasTangents = true;
            } else {
                T.assign(pos->count * 4, 0.f);
                part.texNormal = 0;   // a normal map needs tangents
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

            // hand morph targets (by name in mesh.extras.targetNames, else the
            // documented order flat_l, flat_r, fist_l, fist_r). Left and right
            // never overlap, so each kind is packed into one attribute; w holds
            // the side (+1 left = physics +y, -1 right) to pick the weight.
            std::vector<float> DF(pos->count * 4, 0.f), DK(pos->count * 3, 0.f), NF(pos->count * 3, 0.f), NK(pos->count * 3, 0.f);
            if (prim.targets_count >= 4) {
                int slot[4] = {0, 1, 2, 3};   // flat_l, flat_r, fist_l, fist_r -> target index
                if (mesh.target_names_count == prim.targets_count) {
                    const char* want[4] = {"hand_flat_l", "hand_flat_r", "hand_fist_l", "hand_fist_r"};
                    for (int w = 0; w < 4; ++w)
                        for (cgltf_size ti = 0; ti < mesh.target_names_count; ++ti)
                            if (mesh.target_names[ti] && std::string(mesh.target_names[ti]) == want[w]) slot[w] = int(ti);
                }
                for (int w = 0; w < 4; ++w) {
                    const cgltf_morph_target& tg = prim.targets[slot[w]];
                    for (cgltf_size k = 0; k < tg.attributes_count; ++k) {
                        const auto& at = tg.attributes[k];
                        if (at.type != cgltf_attribute_type_position && at.type != cgltf_attribute_type_normal) continue;
                        auto D = readAccessor<float>(at.data, 3);
                        const bool isPos = at.type == cgltf_attribute_type_position, fist = w >= 2;
                        for (cgltf_size i = 0; i < pos->count && i * 3 + 2 < D.size(); ++i) {
                            const float x = D[i * 3], y = -D[i * 3 + 2], z = D[i * 3 + 1];   // Y-up -> Z-up
                            if (isPos && !fist) { DF[i * 4] += x; DF[i * 4 + 1] += y; DF[i * 4 + 2] += z; }
                            else if (isPos) { DK[i * 3] += x; DK[i * 3 + 1] += y; DK[i * 3 + 2] += z; }
                            else if (!fist) { NF[i * 3] += x; NF[i * 3 + 1] += y; NF[i * 3 + 2] += z; }
                            else { NK[i * 3] += x; NK[i * 3 + 1] += y; NK[i * 3 + 2] += z; }
                        }
                    }
                }
                for (cgltf_size i = 0; i < pos->count; ++i) {
                    // on the head the same targets hold the face: "flat" a blink, "fist" the effort (w = 2)
                    float head = 0;
                    for (int k = 0; k < 4; ++k) if (int(J[i * 4 + k]) == 3) head += W[i * 4 + k];
                    DF[i * 4 + 3] = head > 0.5f ? 2.f : P[i * 3 + 1] >= 0 ? 1.f : -1.f;
                }
                part.hasHandMorphs = true;
            }

            if (part.name == "body") {
                skin = {P, N, J, W, UV, T, idx};
                // faces under the glb's own singlet and shorts are left out of its index list
                if (const char* x = prim.extras.data ? std::strstr(prim.extras.data, "\"hidden_faces_accessor\"") : nullptr) {
                    const size_t at = std::strtoul(x + std::strcspn(x, ":") + 1, nullptr, 10);
                    if (at < data->accessors_count) {
                        const cgltf_accessor* a = &data->accessors[at];
                        for (cgltf_size i = 0; i < a->count; ++i)
                            if (const auto v = cgltf_accessor_read_index(a, i); v < pos->count) skin.faces.push_back(unsigned(v));
                    }
                }
            }

            glGenVertexArrays(1, &part.vao);
            glBindVertexArray(part.vao);
            const int nb = part.hasHandMorphs ? 11 : 7;   // without targets, attributes 7-10 read the default (zero delta)
            glGenBuffers(nb, part.vbo);
            const std::vector<float>* src[11] = {&P, &N, &C, &J, &W, &UV, &T, &DF, &DK, &NF, &NK};
            const int comps[11] = {3, 3, 3, 4, 4, 2, 4, 4, 3, 3, 3};
            for (int b = 0; b < nb; ++b) {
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
            part.owned[0] = part.texBase; part.owned[1] = part.texNormal; part.owned[2] = part.texORM; part.owned[3] = part.texMask;
            parts.push_back(part);
        }
    }
    if (data->asset.extras.data) notes = data->asset.extras.data;
    cgltf_free(data);
    if (parts.empty()) { if (err) *err = "no skinned primitives in " + path; return false; }
    return true;
}

void FigureMesh::unload() {
    std::vector<GLuint> tex;
    for (auto& p : parts) {
        glDeleteVertexArrays(1, &p.vao);
        for (GLuint& b : p.vbo) if (b) glDeleteBuffers(1, &b);
        glDeleteBuffers(1, &p.ebo);
        for (GLuint t : p.owned) if (t) tex.push_back(t);
    }
    std::sort(tex.begin(), tex.end());
    tex.erase(std::unique(tex.begin(), tex.end()), tex.end());
    if (!tex.empty()) glDeleteTextures(GLsizei(tex.size()), tex.data());
    parts.clear();
    skin = {};
}
