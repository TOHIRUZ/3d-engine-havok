#include "assets/ModelLibrary.h"

#include "core/Log.h"
#include "core/Path.h"

#include <stdexcept>

namespace engine {

const ModelLibrary::Entry& ModelLibrary::entry(const std::string& path) {
    const auto [found, isNew] = entries_.try_emplace(path);
    if (isNew) {
        try {
            found->second.model = std::make_unique<const Model>(loadModel(pathFromUtf8(path)));
        } catch (const std::exception& error) {
            found->second.error = error.what();
            logError(error.what());
        }
    }
    return found->second;
}

void ModelLibrary::forget(const std::string& path) {
    if (const auto found = entries_.find(path); found != entries_.end()) {
        if (found->second.model) {
            retired_.push_back(std::move(found->second.model));
        }
        entries_.erase(found);
    }
}

const Model* ModelLibrary::find(const std::string& path) { return entry(path).model.get(); }

const Model& ModelLibrary::load(const std::string& path) {
    const Entry& result = entry(path);
    if (!result.model) {
        throw std::runtime_error(result.error);
    }
    return *result.model;
}

} // namespace engine
