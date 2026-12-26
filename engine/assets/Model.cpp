#include "assets/Model.h"

#include "core/Path.h"

#include <cgltf.h>
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace engine {
namespace {

struct GltfDeleter {
    void operator()(cgltf_data* data) const { cgltf_free(data); }
};

// cgltf opens files with fopen(), which cannot handle Unicode paths on Windows.
cgltf_result readForCgltf(const cgltf_memory_options*, const cgltf_file_options*, const char* path, cgltf_size* size,
                          void** data) {
    try {
        const std::vector<char> file = readFile(pathFromUtf8(path));
        // Zero means that the size is unknown; otherwise the file must have at least that much.
        if (*size > file.size()) {
            return cgltf_result_data_too_short;
        }
        *size = *size == 0 ? file.size() : *size;
        *data = std::malloc(std::max<std::size_t>(*size, 1));
        if (!*data) {
            return cgltf_result_out_of_memory;
        }
        std::memcpy(*data, file.data(), *size);
        return cgltf_result_success;
    } catch (const std::exception&) {
        return cgltf_result_file_not_found;
    }
}

void releaseForCgltf(const cgltf_memory_options*, const cgltf_file_options*, void* data) { std::free(data); }

struct ParsedFile {
    std::vector<char> bytes; // Referenced by data for .glb files.
    std::unique_ptr<cgltf_data, GltfDeleter> data;
};

ParsedFile parse(const std::filesystem::path& path, cgltf_options& options) {
    options.file.read = readForCgltf;
    options.file.release = releaseForCgltf;
    ParsedFile file;
    file.bytes = readFile(path);
    cgltf_data* data = nullptr;
    if (cgltf_parse(&options, file.bytes.data(), file.bytes.size(), &data) != cgltf_result_success) {
        throw std::runtime_error("это не модель glTF или файл повреждён");
    }
    file.data.reset(data);
    return file;
}

void checkExtensions(const cgltf_data& data) {
    constexpr std::string_view kSupported[] = {
        "KHR_mesh_quantization",   "KHR_texture_transform",    "KHR_materials_emissive_strength",
        // These refine the look; without them a model is still recognizable.
        "KHR_materials_ior",       "KHR_materials_specular",   "KHR_materials_clearcoat",
        "KHR_materials_sheen",     "KHR_materials_transmission", "KHR_materials_volume",
        "KHR_materials_iridescence", "KHR_materials_anisotropy", "KHR_materials_unlit",
        "KHR_lights_punctual"};
    for (cgltf_size i = 0; i < data.extensions_required_count; ++i) {
        const std::string_view name = data.extensions_required[i];
        if (std::find(std::begin(kSupported), std::end(kSupported), name) == std::end(kSupported)) {
            throw std::runtime_error("модель использует неподдерживаемое расширение " + std::string(name));
        }
    }
}

class Loader {
public:
    Loader(const cgltf_data& data, const cgltf_options& options, std::filesystem::path folder)
        : data_(data), options_(options), folder_(std::move(folder)) {}

    Model load() {
        const cgltf_scene* scene = data_.scene ? data_.scene : (data_.scenes_count > 0 ? data_.scenes : nullptr);
        if (scene) {
            for (cgltf_size i = 0; i < scene->nodes_count; ++i) {
                addNode(*scene->nodes[i]);
            }
        } else {
            for (cgltf_size i = 0; i < data_.nodes_count; ++i) {
                if (!data_.nodes[i].parent) {
                    addNode(data_.nodes[i]);
                }
            }
        }
        if (model_.parts.empty()) {
            throw std::runtime_error("в модели нет треугольников");
        }
        normalizeSize();
        collectCollision();
        return std::move(model_);
    }

private:
    void addNode(const cgltf_node& node) {
        if (node.mesh) {
            glm::mat4 transform;
            cgltf_node_transform_world(&node, &transform[0][0]);
            for (cgltf_size i = 0; i < node.mesh->primitives_count; ++i) {
                addPrimitive(node.mesh->primitives[i], transform);
            }
        }
        for (cgltf_size i = 0; i < node.children_count; ++i) {
            addNode(*node.children[i]);
        }
    }

    // Everything with the same material becomes one part, which means one draw call.
    ModelPart& partFor(const cgltf_material* material) {
        const auto [entry, isNew] = partIndices_.try_emplace(material, model_.parts.size());
        if (isNew) {
            model_.parts.push_back({{}, material ? readMaterial(*material) : ModelMaterial{}});
        }
        return model_.parts[entry->second];
    }

    void addPrimitive(const cgltf_primitive& primitive, const glm::mat4& transform) {
        if (primitive.type != cgltf_primitive_type_triangles) {
            return; // Points and lines have no surface to draw.
        }
        const cgltf_accessor* positions = cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
        if (!positions || positions->count == 0) {
            return;
        }
        const cgltf_accessor* normals = cgltf_find_accessor(&primitive, cgltf_attribute_type_normal, 0);
        const cgltf_accessor* tangents = cgltf_find_accessor(&primitive, cgltf_attribute_type_tangent, 0);
        const cgltf_texture_view* mainTexture = nullptr;
        if (primitive.material) {
            const cgltf_texture_view& base = primitive.material->pbr_metallic_roughness.base_color_texture;
            mainTexture = base.texture ? &base : &primitive.material->normal_texture;
        }
        const cgltf_accessor* uvs =
            cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, mainTexture ? mainTexture->texcoord : 0);

        const glm::mat3 linear(transform);
        const glm::mat3 normalMatrix = glm::transpose(glm::inverse(linear));
        const bool mirrored = glm::determinant(linear) < 0.0f;
        std::vector<Vertex> vertices(positions->count);
        for (cgltf_size i = 0; i < positions->count; ++i) {
            Vertex& vertex = vertices[i];
            glm::vec3 position(0.0f);
            cgltf_accessor_read_float(positions, i, &position.x, 3);
            vertex.position = glm::vec3(transform * glm::vec4(position, 1.0f));
            if (normals && i < normals->count) {
                glm::vec3 normal(0, 1, 0);
                cgltf_accessor_read_float(normals, i, &normal.x, 3);
                vertex.normal = normalMatrix * normal;
            }
            if (uvs && i < uvs->count) {
                cgltf_accessor_read_float(uvs, i, &vertex.uv.x, 2);
                if (mainTexture && mainTexture->has_transform) {
                    vertex.uv = applyTransform(mainTexture->transform, vertex.uv);
                }
            }
            if (tangents && i < tangents->count) {
                cgltf_accessor_read_float(tangents, i, &vertex.tangent.x, 4);
                vertex.tangent = glm::vec4(linear * glm::vec3(vertex.tangent),
                                           mirrored ? -vertex.tangent.w : vertex.tangent.w);
            }
        }

        std::vector<std::uint32_t> indices;
        const cgltf_size indexCount = primitive.indices ? primitive.indices->count : positions->count;
        indices.reserve(indexCount);
        for (cgltf_size i = 0; i + 2 < indexCount; i += 3) {
            std::array<std::uint32_t, 3> triangle{};
            for (cgltf_size corner = 0; corner < 3; ++corner) {
                const cgltf_size index =
                    primitive.indices ? cgltf_accessor_read_index(primitive.indices, i + corner) : i + corner;
                if (index >= vertices.size()) {
                    throw std::runtime_error("файл модели повреждён: неверный номер вершины");
                }
                triangle[corner] = static_cast<std::uint32_t>(index);
            }
            if (mirrored) {
                std::swap(triangle[1], triangle[2]);
            }
            indices.insert(indices.end(), triangle.begin(), triangle.end());
        }
        if (!normals) {
            makeFlat(vertices, indices);
        }

        MeshData& mesh = partFor(primitive.material).mesh;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.insert(mesh.vertices.end(), vertices.begin(), vertices.end());
        for (const std::uint32_t index : indices) {
            mesh.indices.push_back(base + index);
        }
    }

    static glm::vec2 applyTransform(const cgltf_texture_transform& t, const glm::vec2& uv) {
        const glm::vec2 scaled(uv.x * t.scale[0], uv.y * t.scale[1]);
        const float c = std::cos(t.rotation);
        const float s = std::sin(t.rotation);
        return {c * scaled.x + s * scaled.y + t.offset[0], -s * scaled.x + c * scaled.y + t.offset[1]};
    }

    // glTF asks for flat shading when a mesh comes without normals.
    static void makeFlat(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices) {
        std::vector<Vertex> flat;
        flat.reserve(indices.size());
        for (std::size_t i = 0; i < indices.size(); i += 3) {
            const Vertex& a = vertices[indices[i]];
            const Vertex& b = vertices[indices[i + 1]];
            const Vertex& c = vertices[indices[i + 2]];
            const glm::vec3 normal = glm::cross(b.position - a.position, c.position - a.position);
            for (Vertex vertex : {a, b, c}) {
                vertex.normal = normal;
                vertex.tangent = glm::vec4(0.0f);
                flat.push_back(vertex);
            }
        }
        vertices = std::move(flat);
        for (std::size_t i = 0; i < indices.size(); ++i) {
            indices[i] = static_cast<std::uint32_t>(i);
        }
    }

    ModelMaterial readMaterial(const cgltf_material& source) {
        ModelMaterial material;
        if (source.has_pbr_metallic_roughness) {
            const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
            material.baseColor = {pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2],
                                  pbr.base_color_factor[3]};
            material.metallic = pbr.metallic_factor;
            material.roughness = pbr.roughness_factor;
            material.baseColorTexture = readTexture(pbr.base_color_texture, true);
            material.metallicRoughnessTexture = readTexture(pbr.metallic_roughness_texture, false);
        }
        material.emissive = {source.emissive_factor[0], source.emissive_factor[1], source.emissive_factor[2]};
        if (source.has_emissive_strength) {
            material.emissive *= source.emissive_strength.emissive_strength;
        }
        material.normalTexture = readTexture(source.normal_texture, false);
        material.occlusionTexture = readTexture(source.occlusion_texture, false);
        material.emissiveTexture = readTexture(source.emissive_texture, true);
        material.normalScale = material.normalTexture ? source.normal_texture.scale : 1.0f;
        material.occlusionStrength = material.occlusionTexture ? source.occlusion_texture.scale : 1.0f;
        material.alphaMode = source.alpha_mode == cgltf_alpha_mode_mask    ? AlphaMode::Mask
                             : source.alpha_mode == cgltf_alpha_mode_blend ? AlphaMode::Blend
                                                                           : AlphaMode::Opaque;
        material.alphaCutoff = source.alpha_cutoff;
        material.doubleSided = source.double_sided;
        return material;
    }

    std::optional<std::uint32_t> readTexture(const cgltf_texture_view& view, bool srgb) {
        if (!view.texture || !view.texture->image) {
            return std::nullopt;
        }
        const cgltf_image& image = *view.texture->image;
        const auto key = std::pair(&image, srgb);
        if (const auto known = textureIndices_.find(key); known != textureIndices_.end()) {
            return known->second;
        }
        const std::vector<std::uint8_t> encoded = imageBytes(image);
        int width = 0, height = 0, channels = 0;
        const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &width, &height, &channels, 4),
            stbi_image_free);
        if (!pixels) {
            throw std::runtime_error("не удалось прочитать текстуру модели (нужен PNG или JPEG)");
        }
        TextureData texture;
        texture.width = static_cast<std::uint32_t>(width);
        texture.height = static_cast<std::uint32_t>(height);
        texture.srgb = srgb;
        texture.pixels.assign(pixels.get(), pixels.get() + static_cast<std::size_t>(width) * height * 4);
        model_.textures.push_back(std::move(texture));
        const auto index = static_cast<std::uint32_t>(model_.textures.size() - 1);
        textureIndices_.emplace(key, index);
        return index;
    }

    std::vector<std::uint8_t> imageBytes(const cgltf_image& image) const {
        if (image.buffer_view) {
            const std::uint8_t* bytes = cgltf_buffer_view_data(image.buffer_view);
            if (!bytes) {
                throw std::runtime_error("файл модели повреждён: нет данных текстуры");
            }
            return {bytes, bytes + image.buffer_view->size};
        }
        const std::string_view uri = image.uri ? image.uri : "";
        if (uri.starts_with("data:")) {
            const std::size_t comma = uri.find(',');
            if (comma == std::string_view::npos || uri.substr(0, comma).find(";base64") == std::string_view::npos) {
                throw std::runtime_error("файл модели повреждён: непонятная встроенная текстура");
            }
            const std::string_view encoded = uri.substr(comma + 1);
            const std::size_t padding = encoded.ends_with("==") ? 2 : encoded.ends_with("=") ? 1 : 0;
            const cgltf_size size = encoded.size() / 4 * 3 - std::min(padding, encoded.size() / 4 * 3);
            void* decoded = nullptr;
            if (cgltf_load_buffer_base64(&options_, size, encoded.data(), &decoded) != cgltf_result_success) {
                throw std::runtime_error("файл модели повреждён: непонятная встроенная текстура");
            }
            const std::unique_ptr<void, decltype(&std::free)> owner(decoded, std::free);
            const auto* bytes = static_cast<const std::uint8_t*>(decoded);
            return {bytes, bytes + size};
        }
        std::string decoded(uri);
        decoded.resize(cgltf_decode_uri(decoded.data()));
        const std::vector<char> file = readFile(folder_ / pathFromUtf8(decoded));
        return {file.begin(), file.end()};
    }

    void normalizeSize() {
        glm::vec3 low(std::numeric_limits<float>::max());
        glm::vec3 high(std::numeric_limits<float>::lowest());
        for (const ModelPart& part : model_.parts) {
            for (const std::uint32_t index : part.mesh.indices) {
                const glm::vec3& position = part.mesh.vertices[index].position;
                low = glm::min(low, position);
                high = glm::max(high, position);
            }
        }
        const glm::vec3 extent = high - low;
        const float largest = std::max({extent.x, extent.y, extent.z});
        if (!(largest > 0.0f) || !std::isfinite(largest)) {
            throw std::runtime_error("модель пустая или с неверными координатами");
        }
        // Flat models still need some thickness to be scaled.
        model_.size = glm::max(extent, glm::vec3(largest * 1e-3f));
        const glm::vec3 center = (low + high) * 0.5f;
        for (ModelPart& part : model_.parts) {
            for (Vertex& vertex : part.mesh.vertices) {
                vertex.position = (vertex.position - center) / model_.size;
                // Undone by the entity's scale; normals transform with its inverse.
                vertex.normal = safeNormalize(safeNormalize(vertex.normal, {0, 1, 0}) * model_.size, {0, 1, 0});
                const glm::vec3 tangent = safeNormalize(glm::vec3(vertex.tangent), {0, 0, 0}) / model_.size;
                vertex.tangent = glm::vec4(safeNormalize(tangent, {0, 0, 0}), vertex.tangent.w);
            }
        }
    }

    static glm::vec3 safeNormalize(const glm::vec3& v, const glm::vec3& fallback) {
        const float length = glm::length(v);
        return length > 0.0f && std::isfinite(length) ? v / length : fallback;
    }

    void collectCollision() {
        for (const ModelPart& part : model_.parts) {
            const auto base = static_cast<std::uint32_t>(model_.collisionVertices.size());
            for (const Vertex& vertex : part.mesh.vertices) {
                model_.collisionVertices.push_back(vertex.position);
            }
            for (const std::uint32_t index : part.mesh.indices) {
                model_.collisionIndices.push_back(base + index);
            }
        }
        // The outermost point in each of many evenly spread directions (a Fibonacci sphere).
        constexpr int kDirections = 128;
        std::vector<std::uint32_t> outermost;
        for (int i = 0; i < kDirections; ++i) {
            const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / kDirections;
            const float angle = 2.39996323f * static_cast<float>(i);
            const float radius = std::sqrt(1.0f - y * y);
            const glm::vec3 direction(radius * std::cos(angle), y, radius * std::sin(angle));
            std::uint32_t best = model_.collisionIndices.front();
            float bestDistance = std::numeric_limits<float>::lowest();
            for (const std::uint32_t index : model_.collisionIndices) {
                const float distance = glm::dot(model_.collisionVertices[index], direction);
                if (distance > bestDistance) {
                    bestDistance = distance;
                    best = index;
                }
            }
            outermost.push_back(best);
        }
        std::sort(outermost.begin(), outermost.end());
        outermost.erase(std::unique(outermost.begin(), outermost.end()), outermost.end());
        for (const std::uint32_t index : outermost) {
            model_.hullPoints.push_back(model_.collisionVertices[index]);
        }
    }

    const cgltf_data& data_;
    const cgltf_options& options_;
    std::filesystem::path folder_;
    Model model_;
    std::map<const cgltf_material*, std::size_t> partIndices_;
    std::map<std::pair<const cgltf_image*, bool>, std::uint32_t> textureIndices_;
};

std::runtime_error modelFailure(const std::filesystem::path& path, const std::exception& reason) {
    return std::runtime_error("Не удалось открыть модель " + pathToUtf8(path.filename()) + ": " + reason.what());
}

} // namespace

Model loadModel(const std::filesystem::path& path) {
    try {
        cgltf_options options{};
        const ParsedFile file = parse(path, options);
        checkExtensions(*file.data);
        if (cgltf_load_buffers(&options, file.data.get(), pathToUtf8(path).c_str()) != cgltf_result_success) {
            throw std::runtime_error("не хватает файлов рядом с моделью");
        }
        if (cgltf_validate(file.data.get()) != cgltf_result_success) {
            throw std::runtime_error("файл повреждён");
        }
        return Loader(*file.data, options, path.parent_path()).load();
    } catch (const std::exception& error) {
        throw modelFailure(path, error);
    }
}

std::filesystem::path importModel(const std::filesystem::path& source, const std::filesystem::path& folder) {
    try {
        cgltf_options options{};
        const ParsedFile file = parse(source, options);
        std::vector<std::filesystem::path> references;
        const auto addReference = [&references](const char* uri) {
            if (!uri || std::string_view(uri).starts_with("data:")) {
                return;
            }
            std::string decoded(uri);
            decoded.resize(cgltf_decode_uri(decoded.data()));
            const std::filesystem::path path = pathFromUtf8(decoded).lexically_normal();
            // A model must not be able to read or write outside of its own folder.
            if (path.is_absolute() || path.has_root_name() || path.empty() || *path.begin() == "..") {
                throw std::runtime_error("модель ссылается на файлы вне своей папки");
            }
            references.push_back(path);
        };
        for (cgltf_size i = 0; i < file.data->buffers_count; ++i) {
            addReference(file.data->buffers[i].uri);
        }
        for (cgltf_size i = 0; i < file.data->images_count; ++i) {
            addReference(file.data->images[i].uri);
        }

        // Models of several files get their own folder, so that they cannot mix with others.
        const std::filesystem::path target = references.empty() ? folder : folder / source.stem();
        const std::filesystem::path result = target / source.filename();
        references.push_back(source.filename());
        for (const std::filesystem::path& reference : references) {
            const std::filesystem::path from = source.parent_path() / reference;
            const std::filesystem::path to = target / reference;
            std::error_code ignored;
            if (std::filesystem::equivalent(from, to, ignored)) {
                continue;
            }
            std::filesystem::create_directories(to.parent_path());
            std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing);
        }
        return result;
    } catch (const std::exception& error) {
        throw modelFailure(source, error);
    }
}

bool isModelFile(const std::filesystem::path& path) {
    std::string extension = pathToUtf8(path.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return extension == ".glb" || extension == ".gltf";
}

} // namespace engine
