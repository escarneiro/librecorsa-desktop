#pragma once

#include "content/model.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// One of the objects Three.js's GLTFLoader makes of a model: a node, or one part of a node's mesh of several parts
struct ThreeObject {
    /// As the loader names it: unique, but for the copies of a mesh that several nodes draw
    std::string name;
    /// The node's extras over its mesh's, as `userData`: always an object
    nlohmann::json userData = nlohmann::json::object();
    std::optional<std::size_t> parent;
    /// In Three.js's order: a node's mesh parts first, then its children
    std::vector<std::size_t> children;
    /// The model's node it is, or holds a part of
    std::optional<std::size_t> node;
    /// For a mesh, which part of which of the model's meshes it draws
    std::optional<std::size_t> mesh;
    std::size_t part = 0;
    /// To the root's space, as `matrixWorld` once the root is updated
    Matrix world;
};

/// The shown scene as Three.js's loader gives it (`gltf.scene`), for code that reads it as the web does. Object 0 is
/// the scene's group, named `rootName` (the web renames it). Not kept: cameras, lights and skins, which our models
/// don't load; the pivots of Three.js's own exporter.
struct ThreeTree {
    std::vector<ThreeObject> objects;

    /// Depth first from `from`, each object before its children: Object3D.traverse
    void traverse(std::size_t from, const std::function<void(std::size_t)>& visit) const;
    void traverse(const std::function<void(std::size_t)>& visit) const { traverse(0, visit); }
};

ThreeTree threeTree(const Model& model, const std::string& rootName);

/// A name as `PropertyBinding.sanitizeNodeName` leaves it: spaces made `_`, and no `[ ] . : /`
std::string sanitizedName(const std::string& name);

/// Whether the object has the key and its value is as JavaScript's `if (value)` takes it
bool jsTruthy(const nlohmann::json& object, const char* key);

/// A node's or mesh's extras, as an object: anything else counts as none, as Three.js copies only an object's keys
nlohmann::json extrasObject(const std::string& text);

} // namespace lcd
