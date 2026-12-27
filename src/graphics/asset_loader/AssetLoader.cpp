#include "AssetLoader.hpp"

#include "AssetManager.hpp"
#include "Model.hpp"
#include "Shader.hpp"
#include "Texture.hpp"
#include "AssetsRoot.hpp"

void flushPendingAssetLoads() { AssetManager::get().flushPendingLoads(); }

std::filesystem::path AssetLoader::s_root = FE_ASSETS_DEFAULT_ROOT;

static std::filesystem::path s_engineRoot = FE_ASSETS_DEFAULT_ROOT;

void AssetLoader::setAssetsRoot(std::filesystem::path root) { s_root = std::move(root); }

const std::filesystem::path& AssetLoader::assetsRoot() { return s_root; }

void AssetLoader::setEngineRoot(std::filesystem::path root) { s_engineRoot = std::move(root); }

const std::filesystem::path& AssetLoader::engineRoot() { return s_engineRoot; }

std::filesystem::path AssetLoader::resolve(std::string_view relativeOrAbsolute)
{
    // Os caminhos vêm do ImGui e das cenas em JSON, ou seja, UTF-8. Construir o
    // path a partir de std::string os leria no code page ANSI do Windows.
    std::filesystem::path p(std::u8string(relativeOrAbsolute.begin(), relativeOrAbsolute.end()));
    if (p.is_absolute())
        return p;
    return s_root / p;
}

std::string AssetLoader::displayName(const std::filesystem::path& path)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path abs  = fs::weakly_canonical(fs::absolute(path, ec), ec);
    const fs::path root = fs::weakly_canonical(fs::absolute(s_root, ec), ec);

    fs::path rel = abs.lexically_relative(root);
    const fs::path& shown = (rel.empty() || *rel.begin() == "..") ? abs : rel;

    const std::u8string u8 = shown.generic_u8string();
    return std::string(u8.begin(), u8.end());
}

std::shared_ptr<Model> AssetLoader::loadModel(const std::string& relativePath)
{
    const std::string abs = resolve(relativePath).generic_string();
    return AssetManager::get().loadModel(abs);
}

std::shared_ptr<Texture> AssetLoader::loadTexture(const std::string& relativePath,
                                                    TextureType type,
                                                    bool        flipY,
                                                    bool        sRGB)
{
    const std::string abs = resolve(relativePath).generic_string();
    return AssetManager::get().loadTexture(abs, type, flipY, sRGB);
}

bool AssetLoader::loadShader(Shader&            shader,
                             const std::string& vertRelative,
                             const std::string& fragRelative,
                             const std::string& geomRelative)
{
    const std::string v = resolve(vertRelative).string();
    const std::string f = resolve(fragRelative).string();
    const std::string g = geomRelative.empty() ? std::string{} : resolve(geomRelative).string();
    return shader.LoadFromFiles(v, f, g);
}
