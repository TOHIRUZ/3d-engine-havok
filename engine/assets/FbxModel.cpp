#include "assets/ModelFormats.h"
#include "core/Log.h"
#include "core/Path.h"

#include <ufbx.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace engine {
namespace {

// --- Texture files ---------------------------------------------------------------------------

// Models from asset sites often come with textures that the file does not refer to, or refers to
// by a path on the author's computer. Those are recognized by their names, for example
// "Wall_BaseColor.png" and "Wall_Normal.png".
enum class MapKind { Color, Normal, Roughness, Glossiness, Metallic, Occlusion, Opacity, Emissive, Packed, Unknown };

struct MapSuffix {
    std::string_view text;
    MapKind kind;
};
constexpr MapSuffix kSuffixes[] = {
    {"basecolor", MapKind::Color},      {"albedotransparency", MapKind::Color},
    {"basecolour", MapKind::Color},     {"albedo", MapKind::Color},
    {"diffuse", MapKind::Color},        {"diff", MapKind::Color},
    {"dif", MapKind::Color},            {"color", MapKind::Color},
    {"colour", MapKind::Color},         {"col", MapKind::Color},
    {"alb", MapKind::Color},            {"bc", MapKind::Color},
    {"d", MapKind::Color},              {"normalopengl", MapKind::Normal},
    {"normaldirectx", MapKind::Normal}, {"normalgl", MapKind::Normal},
    {"normaldx", MapKind::Normal},      {"normalmap", MapKind::Normal},
    {"normal", MapKind::Normal},        {"norm", MapKind::Normal},
    {"nrm", MapKind::Normal},           {"nor", MapKind::Normal},
    {"n", MapKind::Normal},             {"roughness", MapKind::Roughness},
    {"rough", MapKind::Roughness},      {"rgh", MapKind::Roughness},
    {"r", MapKind::Roughness},          {"glossiness", MapKind::Glossiness},
    {"gloss", MapKind::Glossiness},     {"metalness", MapKind::Metallic},
    {"metallic", MapKind::Metallic},    {"metal", MapKind::Metallic},
    {"m", MapKind::Metallic},           {"ambientocclusion", MapKind::Occlusion},
    {"mixedao", MapKind::Occlusion},    {"occlusion", MapKind::Occlusion},
    {"ao", MapKind::Occlusion},         {"opacity", MapKind::Opacity},
    {"alpha", MapKind::Opacity},        {"mask", MapKind::Opacity},
    {"emissive", MapKind::Emissive},    {"emission", MapKind::Emissive},
    {"occlusionroughnessmetallic", MapKind::Packed}, {"orm", MapKind::Packed},
    {"arm", MapKind::Packed}};

// Letters and digits in lower case. Everything beyond ASCII is kept.
std::string simplified(std::string_view name) {
    std::string result;
    for (const char c : lowerCase(std::string(name))) {
        if (static_cast<unsigned char>(c) >= 128 || std::isalnum(static_cast<unsigned char>(c))) {
            result += c;
        }
    }
    return result;
}

struct ImageFile {
    std::filesystem::path path;
    std::string set; // Simplified name without the suffix; files of one material share it.
    MapKind kind = MapKind::Unknown;
};

ImageFile classify(const std::filesystem::path& path) {
    std::string stem = lowerCase(pathToUtf8(path.stem()));
    // Skips sizes such as "_4k" and "_2048" at the end.
    const auto isSize = [](std::string_view word) {
        if (word.ends_with('k')) {
            word.remove_suffix(1);
            return !word.empty() && word.size() <= 2 && word.find_first_not_of("0123456789") == std::string_view::npos;
        }
        return word == "512" || word == "1024" || word == "2048" || word == "4096" || word == "8192";
    };
    constexpr std::string_view kSeparators = "_-. ";
    while (true) {
        const std::size_t separator = stem.find_last_of(kSeparators);
        if (separator == std::string::npos || !isSize(std::string_view(stem).substr(separator + 1))) {
            break;
        }
        stem.resize(separator);
    }
    // The longest suffix wins. Short ones only count as separate words.
    ImageFile image{path, simplified(stem), MapKind::Unknown};
    const std::string whole = image.set;
    const std::size_t separator = stem.find_last_of(kSeparators);
    const std::string lastWord = simplified(separator == std::string::npos ? stem : stem.substr(separator + 1));
    std::size_t longest = 0;
    for (const MapSuffix& suffix : kSuffixes) {
        const bool matches = suffix.text.size() >= 5 ? whole.ends_with(suffix.text) : lastWord == suffix.text;
        if (matches && suffix.text.size() > longest) {
            longest = suffix.text.size();
            image.kind = suffix.kind;
        }
    }
    image.set.resize(whole.size() - longest);
    if (image.kind == MapKind::Unknown) {
        // Some authors put the kind first, as in "normal_map_wood".
        for (const MapSuffix& prefix : {MapSuffix{"normalmap", MapKind::Normal}, MapSuffix{"normal", MapKind::Normal},
                                        MapSuffix{"diffuse", MapKind::Color}, MapSuffix{"albedo", MapKind::Color},
                                        MapSuffix{"texture", MapKind::Color}}) {
            if (whole.starts_with(prefix.text)) {
                image.kind = prefix.kind;
                image.set = whole.substr(prefix.text.size());
                break;
            }
        }
    }
    return image;
}

// Images in the model's folder, below it, and in a texture folder beside it.
class ImageFolder {
public:
    explicit ImageFolder(const std::filesystem::path& folder) {
        add(folder);
        std::error_code ignored;
        const std::filesystem::path parent = std::filesystem::absolute(folder, ignored).parent_path();
        for (const auto& entry : std::filesystem::directory_iterator(parent, ignored)) {
            const std::string name = lowerCase(pathToUtf8(entry.path().filename()));
            if ((name.starts_with("tex") || name == "maps") && entry.is_directory(ignored)) {
                add(entry.path());
            }
        }
    }

    // Finds a file by its name alone, because the folders differ between computers.
    const ImageFile* find(std::string_view name) const {
        const std::size_t slash = name.find_last_of("/\\");
        const std::string wanted = lowerCase(std::string(slash == std::string_view::npos ? name : name.substr(slash + 1)));
        for (const ImageFile& image : images_) {
            if (!wanted.empty() && lowerCase(pathToUtf8(image.path.filename())) == wanted) {
                return &image;
            }
        }
        return nullptr;
    }

    const ImageFile* find(const std::string& set, MapKind kind) const {
        for (const ImageFile& image : images_) {
            if (image.kind == kind && image.set == set) {
                return &image;
            }
        }
        return nullptr;
    }

    // The set of textures whose name fits the material best.
    std::optional<std::string> setFor(const std::string& material, bool onlyMaterial) const {
        std::set<std::string> sets;
        for (const ImageFile& image : images_) {
            if (image.kind == MapKind::Color) {
                sets.insert(image.set);
            }
        }
        if (onlyMaterial && sets.size() == 1) {
            return *sets.begin();
        }
        std::optional<std::string> best;
        for (const std::string& set : sets) {
            // One name has to end with the other: exporters put the name of the model in front.
            const bool fits = set.size() >= 3 && material.size() >= 3 && (set.ends_with(material) || material.ends_with(set));
            if (fits && (!best || set.size() > best->size())) {
                best = set;
            }
        }
        return best;
    }

private:
    void add(const std::filesystem::path& folder) {
        constexpr std::size_t kMaxFiles = 20000; // The model may lie in a folder with everything else.
        constexpr int kMaxDepth = 4;
        std::size_t seen = 0;
        std::error_code error;
        std::filesystem::recursive_directory_iterator it(
            folder.empty() ? "." : folder, std::filesystem::directory_options::skip_permission_denied, error);
        for (; !error && it != std::filesystem::recursive_directory_iterator() && seen < kMaxFiles; it.increment(error)) {
            ++seen;
            if (it.depth() >= kMaxDepth) {
                it.disable_recursion_pending();
            }
            const std::string extension = lowerCaseExtension(it->path());
            for (const std::string_view known : {".png", ".jpg", ".jpeg", ".tga", ".bmp", ".psd"}) {
                if (extension == known) {
                    images_.push_back(classify(it->path()));
                }
            }
        }
    }

    std::vector<ImageFile> images_;
};

// --- Scene -----------------------------------------------------------------------------------

struct SceneDeleter {
    void operator()(ufbx_scene* scene) const { ufbx_free_scene(scene); }
};
using ScenePointer = std::unique_ptr<ufbx_scene, SceneDeleter>;

std::string text(const ufbx_string& string) { return {string.data, string.length}; }

ScenePointer parse(const std::filesystem::path& path) {
    ufbx_load_opts options{};
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1.0;
    options.generate_missing_normals = true;
    options.ignore_animation = true;
    options.load_external_files = true; // The materials of .obj files.
    options.ignore_missing_external_files = true;
    ufbx_error error{};
    ScenePointer scene(ufbx_load_file(pathToUtf8(path).c_str(), &options, &error));
    if (!scene) {
        throw std::runtime_error("файл повреждён или в неизвестном формате (" + text(error.description) + ")");
    }
    return scene;
}

glm::vec3 toGlm(const ufbx_vec3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

class FbxLoader {
public:
    FbxLoader(const ufbx_scene& scene, const std::filesystem::path& folder) : scene_(scene), images_(folder) {}

    Model load() {
        for (const ufbx_node* node : scene_.nodes) {
            if (node->mesh && shown(*node)) {
                addMesh(*node, *node->mesh);
            }
        }
        finishModel(model_);
        return std::move(model_);
    }

    // Images outside of the model file that load() has used.
    const std::set<std::filesystem::path>& usedFiles() const { return usedFiles_; }

private:
    struct Image {
        std::vector<std::uint8_t> bytes;
        std::string name;
    };

    static bool shown(const ufbx_node& node) {
        for (const ufbx_node* current = &node; current; current = current->parent) {
            if (!current->visible) {
                return false;
            }
            // Of several levels of detail, only the first is drawn.
            const ufbx_node* parent = current->parent;
            if (parent && parent->attrib_type == UFBX_ELEMENT_LOD_GROUP && parent->children.count > 0 &&
                parent->children.data[0] != current) {
                return false;
            }
        }
        // Collision shapes made for Unreal Engine.
        const std::string name = text(node.name);
        return !(name.starts_with("UCX_") || name.starts_with("UBX_") || name.starts_with("USP_"));
    }

    // Everything with the same material becomes one part, which means one draw call.
    ModelPart& partFor(const ufbx_material* material) {
        const auto [entry, isNew] = partIndices_.try_emplace(material, model_.parts.size());
        if (isNew) {
            model_.parts.push_back({{}, material ? readMaterial(*material) : defaultMaterial()});
        }
        return model_.parts[entry->second];
    }

    static ModelMaterial defaultMaterial() {
        ModelMaterial material;
        material.metallic = 0.0f;
        material.roughness = 0.8f;
        // Exporters do not agree on how to mark surfaces that are seen from both sides.
        material.doubleSided = true;
        return material;
    }

    void addMesh(const ufbx_node& node, const ufbx_mesh& mesh) {
        const ufbx_matrix normalMatrix = ufbx_matrix_for_normals(&node.geometry_to_world);
        const bool mirrored = ufbx_matrix_determinant(&node.geometry_to_world) < 0.0;
        std::vector<std::uint32_t> corners(mesh.max_face_triangles * 3);
        for (const ufbx_mesh_part& source : mesh.material_parts) {
            if (source.num_triangles == 0) {
                continue;
            }
            const ufbx_material* material =
                source.index < node.materials.count ? node.materials.data[source.index] : nullptr;
            std::vector<Vertex> vertices;
            vertices.reserve(source.num_triangles * 3);
            for (const std::uint32_t faceIndex : source.face_indices) {
                const std::uint32_t triangles =
                    ufbx_triangulate_face(corners.data(), corners.size(), &mesh, mesh.faces.data[faceIndex]);
                for (std::uint32_t i = 0; i < triangles * 3; ++i) {
                    // Mirroring turns triangles inside out, so their corners change places.
                    const std::uint32_t corner = corners[mirrored ? i - i % 3 + (3 - i % 3) % 3 : i];
                    Vertex vertex{};
                    vertex.position = toGlm(ufbx_transform_position(
                        &node.geometry_to_world, ufbx_get_vertex_vec3(&mesh.vertex_position, corner)));
                    vertex.normal = toGlm(ufbx_transform_direction(
                        &normalMatrix, ufbx_get_vertex_vec3(&mesh.vertex_normal, corner)));
                    if (mesh.vertex_uv.exists) {
                        const ufbx_vec2 uv = ufbx_get_vertex_vec2(&mesh.vertex_uv, corner);
                        // Texture coordinates start at the bottom here and at the top in the engine.
                        vertex.uv = {static_cast<float>(uv.x), 1.0f - static_cast<float>(uv.y)};
                    }
                    vertices.push_back(vertex);
                }
            }
            std::vector<std::uint32_t> indices(vertices.size());
            const ufbx_vertex_stream stream{vertices.data(), vertices.size(), sizeof(Vertex)};
            ufbx_error error{};
            const std::size_t unique =
                ufbx_generate_indices(&stream, 1, indices.data(), indices.size(), nullptr, &error);
            if (error.type != UFBX_ERROR_NONE) {
                throw std::runtime_error(text(error.description));
            }
            MeshData& target = partFor(material).mesh;
            const auto base = static_cast<std::uint32_t>(target.vertices.size());
            target.vertices.insert(target.vertices.end(), vertices.begin(),
                                   vertices.begin() + static_cast<std::ptrdiff_t>(unique));
            for (const std::uint32_t index : indices) {
                target.indices.push_back(base + index);
            }
        }
    }

    // --- Materials ---

    static const ufbx_texture* textureOf(std::initializer_list<const ufbx_material_map*> maps) {
        for (const ufbx_material_map* map : maps) {
            if (map->texture && map->texture_enabled) {
                // Layered and procedural textures lead to the files they are made of.
                const ufbx_texture* texture = map->texture;
                return texture->file_textures.count > 0 ? texture->file_textures.data[0] : texture;
            }
        }
        return nullptr;
    }

    std::optional<Image> imageFor(const ufbx_texture* texture) {
        if (!texture) {
            return std::nullopt;
        }
        for (const ufbx_string& name : {texture->relative_filename, texture->filename, texture->absolute_filename}) {
            if (const ImageFile* file = images_.find(text(name))) {
                return imageFor(file);
            }
        }
        if (texture->content.size > 0) {
            const auto* bytes = static_cast<const std::uint8_t*>(texture->content.data);
            return Image{{bytes, bytes + texture->content.size}, text(texture->filename)};
        }
        logWarning("Не найдена текстура модели: " + text(texture->filename));
        return std::nullopt;
    }

    std::optional<Image> imageFor(const ImageFile* file) {
        if (!file) {
            return std::nullopt;
        }
        const std::vector<char> bytes = readFile(file->path);
        usedFiles_.insert(file->path);
        return Image{{bytes.begin(), bytes.end()}, pathToUtf8(file->path.filename())};
    }

    static std::optional<TextureData> decode(const std::optional<Image>& image) {
        if (!image) {
            return std::nullopt;
        }
        std::optional<TextureData> result = decodeImage(image->bytes);
        if (!result) {
            logWarning("Не удалось прочитать текстуру модели: " + image->name);
        }
        return result;
    }

    std::uint32_t addTexture(TextureData texture, bool srgb) {
        texture.srgb = srgb;
        model_.textures.push_back(std::move(texture));
        return static_cast<std::uint32_t>(model_.textures.size() - 1);
    }

    ModelMaterial readMaterial(const ufbx_material& source) {
        ModelMaterial material = defaultMaterial();
        const ufbx_material_pbr_maps& pbr = source.pbr;
        const ufbx_material_fbx_maps& fbx = source.fbx;

        std::optional<Image> color = imageFor(textureOf({&pbr.base_color, &fbx.diffuse_color}));
        // The other files of the same set fill in what the material leaves out.
        std::optional<std::string> set;
        if (color) {
            const ImageFile known = classify(pathFromUtf8(color->name));
            if (!known.set.empty() && known.kind == MapKind::Color) {
                set = known.set;
            }
        } else {
            set = images_.setFor(simplified(text(source.name)), scene_.materials.count == 1);
            if (set) {
                color = imageFor(images_.find(*set, MapKind::Color));
            } else if (const std::string name = simplified(text(source.name)); !name.empty()) {
                color = imageFor(images_.find(name, MapKind::Unknown)); // "Wood.jpg" for the material "Wood".
            }
        }
        const auto imageOf = [&](const ufbx_texture* texture, MapKind kind) {
            std::optional<Image> image = imageFor(texture);
            return image || !set ? std::move(image) : imageFor(images_.find(*set, kind));
        };

        if (std::optional<TextureData> texture = decode(color)) {
            const std::optional<Image> opacity =
                imageOf(textureOf({&pbr.opacity, &fbx.transparency_color, &fbx.transparency_factor}), MapKind::Opacity);
            if (opacity && opacity->name != color->name) {
                applyOpacity(*texture, decode(opacity));
            }
            if (hasHoles(*texture)) {
                material.alphaMode = AlphaMode::Mask;
            }
            material.baseColorTexture = addTexture(std::move(*texture), true);
        } else if (pbr.base_color.has_value) {
            material.baseColor = glm::vec4(glm::clamp(toGlm(pbr.base_color.value_vec3), 0.0f, 1.0f), 1.0f);
        }
        if (material.alphaMode == AlphaMode::Opaque) {
            const float opacity = readOpacity(source);
            // Some exporters write zero for ordinary solid surfaces.
            if (opacity > 0.01f && opacity < 0.99f) {
                material.baseColor.a = opacity;
                material.alphaMode = AlphaMode::Blend;
            }
        }

        const std::optional<Image> normalImage =
            imageOf(textureOf({&pbr.normal_map, &fbx.normal_map, &fbx.bump}), MapKind::Normal);
        if (std::optional<TextureData> normal = decode(normalImage); normal && looksLikeNormals(*normal)) {
            const std::string name = simplified(normalImage->name);
            if (name.find("directx") != std::string::npos || name.find("normaldx") != std::string::npos) {
                for (std::size_t i = 1; i < normal->pixels.size(); i += 4) {
                    normal->pixels[i] = static_cast<std::uint8_t>(255 - normal->pixels[i]);
                }
            }
            material.normalTexture = addTexture(std::move(*normal), false);
        }

        readRoughnessAndMetal(source, material, imageOf);

        if (std::optional<TextureData> glow =
                decode(imageOf(textureOf({&pbr.emission_color, &fbx.emission_color}), MapKind::Emissive))) {
            material.emissive = glm::vec3(1.0f);
            material.emissiveTexture = addTexture(std::move(*glow), true);
        } else if (pbr.emission_color.has_value) {
            const float factor =
                pbr.emission_factor.has_value ? static_cast<float>(pbr.emission_factor.value_real) : 1.0f;
            material.emissive = glm::clamp(toGlm(pbr.emission_color.value_vec3) * factor, 0.0f, 100.0f);
        }
        return material;
    }

    template <class ImageOf>
    void readRoughnessAndMetal(const ufbx_material& source, ModelMaterial& material, const ImageOf& imageOf) {
        const ufbx_material_pbr_maps& pbr = source.pbr;
        if (std::optional<TextureData> packed = decode(imageOf(nullptr, MapKind::Packed))) {
            // Occlusion, roughness and metal in red, green and blue, as the engine expects them.
            material.occlusionTexture = material.metallicRoughnessTexture = addTexture(std::move(*packed), false);
            material.roughness = material.metallic = 1.0f;
            return;
        }
        std::optional<TextureData> roughness = decode(imageOf(textureOf({&pbr.roughness}), MapKind::Roughness));
        if (roughness && source.features.roughness_as_glossiness.enabled) {
            invert(*roughness);
        }
        if (!roughness) {
            roughness = decode(imageOf(textureOf({&pbr.glossiness}), MapKind::Glossiness));
            if (roughness) {
                invert(*roughness);
            }
        }
        const std::optional<TextureData> metallic = decode(imageOf(textureOf({&pbr.metalness}), MapKind::Metallic));

        const bool simple =
            source.shader_type == UFBX_SHADER_FBX_LAMBERT || source.shader_type == UFBX_SHADER_FBX_PHONG ||
            source.shader_type == UFBX_SHADER_WAVEFRONT_MTL;
        if (!simple) { // The shininess of older materials says little about roughness.
            // Exporters that cannot express roughness write zero, which would make everything a mirror.
            if (pbr.roughness.has_value && pbr.roughness.value_real > 0.0) {
                material.roughness = std::clamp(static_cast<float>(pbr.roughness.value_real), 0.0f, 1.0f);
            }
            if (pbr.metalness.has_value) {
                material.metallic = std::clamp(static_cast<float>(pbr.metalness.value_real), 0.0f, 1.0f);
            }
        }
        if (roughness || metallic) {
            const TextureData& main = roughness ? *roughness : *metallic;
            TextureData combined{main.width, main.height, false, {}};
            combined.pixels.assign(std::size_t{main.width} * main.height * 4, 255);
            for (std::uint32_t y = 0; y < main.height; ++y) {
                for (std::uint32_t x = 0; x < main.width; ++x) {
                    std::uint8_t* pixel = &combined.pixels[(std::size_t{y} * main.width + x) * 4];
                    pixel[1] = roughness ? sample(*roughness, x, y, main) : std::uint8_t{255};
                    pixel[2] = metallic ? sample(*metallic, x, y, main) : std::uint8_t{255};
                }
            }
            material.metallicRoughnessTexture = addTexture(std::move(combined), false);
            material.roughness = roughness ? 1.0f : material.roughness;
            material.metallic = metallic ? 1.0f : material.metallic;
        }
        if (std::optional<TextureData> occlusion =
                decode(imageOf(textureOf({&pbr.ambient_occlusion}), MapKind::Occlusion))) {
            material.occlusionTexture = addTexture(std::move(*occlusion), false);
        }
    }

    static float readOpacity(const ufbx_material& source) {
        if (source.pbr.opacity.has_value) {
            return static_cast<float>(source.pbr.opacity.value_components > 1
                                          ? (source.pbr.opacity.value_vec3.x + source.pbr.opacity.value_vec3.y +
                                             source.pbr.opacity.value_vec3.z) / 3.0
                                          : source.pbr.opacity.value_real);
        }
        const ufbx_material_map& color = source.fbx.transparency_color;
        const ufbx_material_map& factor = source.fbx.transparency_factor;
        if (!color.has_value || !factor.has_value) {
            return 1.0f;
        }
        return 1.0f - static_cast<float>((color.value_vec3.x + color.value_vec3.y + color.value_vec3.z) / 3.0 *
                                         factor.value_real);
    }

    // Red channel at the same place of a texture that may have another size.
    static std::uint8_t sample(const TextureData& texture, std::uint32_t x, std::uint32_t y, const TextureData& grid) {
        const std::size_t column = std::size_t{x} * texture.width / grid.width;
        const std::size_t row = std::size_t{y} * texture.height / grid.height;
        return texture.pixels[(row * texture.width + column) * 4];
    }

    static void invert(TextureData& texture) {
        for (std::size_t i = 0; i < texture.pixels.size(); ++i) {
            if (i % 4 != 3) {
                texture.pixels[i] = static_cast<std::uint8_t>(255 - texture.pixels[i]);
            }
        }
    }

    // Opacity is stored in the alpha channel of its image, or in the brightness when there is none.
    static void applyOpacity(TextureData& color, const std::optional<TextureData>& opacity) {
        if (!opacity) {
            return;
        }
        const bool inAlpha = hasHoles(*opacity);
        for (std::uint32_t y = 0; y < color.height; ++y) {
            for (std::uint32_t x = 0; x < color.width; ++x) {
                const std::size_t column = std::size_t{x} * opacity->width / color.width;
                const std::size_t row = std::size_t{y} * opacity->height / color.height;
                color.pixels[(std::size_t{y} * color.width + x) * 4 + 3] =
                    opacity->pixels[(row * opacity->width + column) * 4 + (inAlpha ? 3 : 0)];
            }
        }
    }

    static bool hasHoles(const TextureData& texture) {
        std::size_t transparent = 0;
        for (std::size_t i = 3; i < texture.pixels.size(); i += 4) {
            transparent += texture.pixels[i] < 128 ? 1 : 0;
        }
        const std::size_t total = texture.pixels.size() / 4;
        // An image that is transparent everywhere uses its alpha channel for something else.
        return transparent * 200 > total && transparent < total;
    }

    // Height maps are often connected in the same place, but they are gray.
    static bool looksLikeNormals(const TextureData& texture) {
        std::array<double, 3> sum{};
        for (std::size_t i = 0; i < texture.pixels.size(); i += 4) {
            for (std::size_t channel = 0; channel < 3; ++channel) {
                sum[channel] += texture.pixels[i + channel];
            }
        }
        return sum[2] > sum[0] * 1.25 && sum[2] > sum[1] * 1.25;
    }

    const ufbx_scene& scene_;
    ImageFolder images_;
    std::set<std::filesystem::path> usedFiles_;
    Model model_;
    std::map<const ufbx_material*, std::size_t> partIndices_;
};

} // namespace

Model loadFbx(const std::filesystem::path& path) {
    const ScenePointer scene = parse(path);
    return FbxLoader(*scene, path.parent_path()).load();
}

std::vector<ModelFile> fbxFiles(const std::filesystem::path& path) {
    const ScenePointer scene = parse(path);
    FbxLoader loader(*scene, path.parent_path());
    loader.load();
    std::vector<ModelFile> files;
    for (const std::filesystem::path& image : loader.usedFiles()) {
        files.push_back({image, image.filename()});
    }
    if (lowerCaseExtension(path) == ".obj") {
        const std::vector<char> bytes = readFile(path);
        std::istringstream lines(std::string(bytes.begin(), bytes.end()));
        for (std::string line; std::getline(lines, line);) {
            if (!line.starts_with("mtllib ")) {
                continue;
            }
            const std::size_t end = line.find_last_not_of(" \t\r");
            const std::filesystem::path name = pathFromUtf8(line.substr(7, end - 6)).filename();
            std::error_code ignored;
            if (!name.empty() && std::filesystem::is_regular_file(path.parent_path() / name, ignored)) {
                files.push_back({path.parent_path() / name, name});
            }
        }
    }
    return files;
}

} // namespace engine
