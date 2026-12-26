#pragma once

#include "assets/Model.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace engine {

// Loads each model file once and keeps it. Paths are UTF-8 and relative to the working folder,
// which is how scenes store them.
class ModelLibrary {
public:
    // Returns null when the model cannot be loaded; the reason is logged once.
    const Model* find(const std::string& path);
    // Like find(), but throws std::runtime_error with the reason.
    const Model& load(const std::string& path);
    // Reads the file again the next time. Models handed out before stay valid.
    void forget(const std::string& path);

private:
    struct Entry {
        std::unique_ptr<const Model> model;
        std::string error;
    };
    const Entry& entry(const std::string& path);

    std::map<std::string, Entry> entries_;
    std::vector<std::unique_ptr<const Model>> retired_;
};

} // namespace engine
