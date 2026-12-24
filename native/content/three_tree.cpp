#include "content/three_tree.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr Matrix kIdentity{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};

/// The loader's names, given in the order it gives them (`createUniqueName`)
class Names {
public:
    explicit Names(const Model& model) : model_(model), nodes_(model.nodes.size()), parts_(model.meshes.size()) {
        // Each scene's name, then its nodes depth first, as they are asked for; a node asked for again is the same one
        std::vector<bool> seen(model.nodes.size(), false);
        std::vector<std::size_t> order;
        // A model made here may have none
        std::vector<Scene> all = model.scenes;
        if (all.empty())
            all.emplace_back().nodes = model.roots;
        for (const Scene& scene : all) {
            if (!scene.name.empty())
                scenes_.push_back(claim(scene.name));
            else
                scenes_.emplace_back();
            std::vector<std::size_t> stack(scene.nodes.rbegin(), scene.nodes.rend());
            while (!stack.empty()) {
                const std::size_t n = stack.back();
                stack.pop_back();
                if (seen[n])
                    continue;
                seen[n] = true;
                order.push_back(n);
                if (!model.nodes[n].name.empty())
                    nodes_[n] = claim(model.nodes[n].name);
                const auto& children = model.nodes[n].children;
                stack.insert(stack.end(), children.rbegin(), children.rend());
            }
        }
        // The meshes are named once they are loaded, after every node: taken here in the order the nodes ask for them,
        // a name for each part
        std::vector<bool> named(model.meshes.size(), false);
        for (const std::size_t n : order)
            if (const auto& m = model.nodes[n].mesh; m && !named[*m]) {
                named[*m] = true;
                const std::string& name = model.meshes[*m].name;
                for (std::size_t p = 0; p < model.meshes[*m].parts.size(); p++)
                    parts_[*m].push_back(claim(name.empty() ? "mesh_" + std::to_string(*m) : name));
            }
        // A mesh that more than one node draws is copied for each, and each copy numbered in the order they were asked
        // for (`_getNodeRef`); every node of the file counts
        users_.assign(model.meshes.size(), 0);
        for (const Node& node : model.nodes)
            if (node.mesh)
                users_[*node.mesh]++;
        uses_.assign(model.meshes.size(), 0);
        copy_.assign(model.nodes.size(), std::nullopt);
        for (const std::size_t n : order)
            if (const auto& m = model.nodes[n].mesh; m && users_[*m] > 1)
                copy_[n] = uses_[*m]++;
    }

    const std::string& scene(std::size_t s) const { return scenes_[s]; }

    /// The name of the node's own object
    std::string node(std::size_t n) const {
        const Node& node = model_.nodes[n];
        if (nodes_[n])
            return *nodes_[n];
        if (!node.mesh)
            return {};
        // Without a name of its own, the node is its mesh's object, or the group of its mesh's parts, which has none
        std::string name = model_.meshes[*node.mesh].parts.size() == 1 ? parts_[*node.mesh].front() : std::string();
        if (copy_[n])
            name += "_instance_" + std::to_string(*copy_[n]);
        return name;
    }

    const std::string& part(std::size_t mesh, std::size_t part) const { return parts_[mesh][part]; }

private:
    std::string claim(const std::string& raw) {
        const std::string name = sanitizedName(raw);
        const auto [at, fresh] = used_.try_emplace(name, 0);
        return fresh ? name : name + "_" + std::to_string(++at->second);
    }

    const Model& model_;
    std::map<std::string, int> used_;
    std::vector<std::string> scenes_;
    std::vector<std::optional<std::string>> nodes_;
    std::vector<std::vector<std::string>> parts_;
    std::vector<std::size_t> users_;
    std::vector<std::size_t> uses_;
    std::vector<std::optional<std::size_t>> copy_;
};

class Builder {
public:
    Builder(const Model& model, ThreeTree& tree) : model_(model), names_(model), tree_(tree) {}

    void build(const std::string& rootName) {
        ThreeObject root;
        root.name = rootName;
        root.world = kIdentity;
        if (model_.shownScene)
            root.userData = extrasObject(model_.scenes[*model_.shownScene].extras);
        tree_.objects.push_back(std::move(root));
        // A node the scene names twice, or that is also another's child, is copied: each copy is all of it
        for (const std::size_t n : model_.roots)
            add(n, 0);
    }

private:
    std::size_t add(std::size_t n, std::size_t parent) {
        const Node& node = model_.nodes[n];
        const std::optional<std::size_t> mesh = node.mesh;
        const bool onePart = mesh && model_.meshes[*mesh].parts.size() == 1;
        // A node of one part is that part's mesh, its extras over the mesh's
        Json userData = onePart ? extrasObject(model_.meshes[*mesh].extras) : Json::object();
        userData.update(extrasObject(node.extras));
        ThreeObject own;
        own.name = names_.node(n);
        own.userData = std::move(userData);
        own.node = n;
        own.mesh = onePart ? mesh : std::nullopt;
        own.world = multiply(tree_.objects[parent].world, node.local);
        const std::size_t at = push(std::move(own), parent);
        if (mesh && !onePart)
            for (std::size_t p = 0; p < model_.meshes[*mesh].parts.size(); p++) {
                ThreeObject part;
                part.name = names_.part(*mesh, p);
                part.userData = extrasObject(model_.meshes[*mesh].extras);
                part.node = n;
                part.mesh = mesh;
                part.part = p;
                part.world = multiply(tree_.objects[at].world, kIdentity);
                push(std::move(part), at);
            }
        for (const std::size_t child : node.children)
            add(child, at);
        return at;
    }

    std::size_t push(ThreeObject object, std::size_t parent) {
        object.parent = parent;
        tree_.objects.push_back(std::move(object));
        const std::size_t at = tree_.objects.size() - 1;
        tree_.objects[parent].children.push_back(at);
        return at;
    }

    const Model& model_;
    const Names names_;
    ThreeTree& tree_;
};

} // namespace

void ThreeTree::traverse(std::size_t from, const std::function<void(std::size_t)>& visit) const {
    std::vector<std::size_t> stack{from};
    while (!stack.empty()) {
        const std::size_t at = stack.back();
        stack.pop_back();
        visit(at);
        const auto& children = objects[at].children;
        stack.insert(stack.end(), children.rbegin(), children.rend());
    }
}

ThreeTree threeTree(const Model& model, const std::string& rootName) {
    ThreeTree tree;
    Builder(model, tree).build(rootName);
    return tree;
}

std::string sanitizedName(const std::string& name) {
    // JavaScript's \s beyond ASCII, in UTF-8
    static const std::vector<std::string> kWideSpaces{
        "\u00a0", "\u1680", "\u2000", "\u2001", "\u2002", "\u2003", "\u2004", "\u2005", "\u2006", "\u2007",
        "\u2008", "\u2009", "\u200a", "\u2028", "\u2029", "\u202f", "\u205f", "\u3000", "\ufeff"};
    std::string out;
    for (std::size_t i = 0; i < name.size();) {
        const char c = name[i];
        if (c == ' ' || (c >= '\t' && c <= '\r')) {
            out += '_';
            i++;
            continue;
        }
        if (c == '[' || c == ']' || c == '.' || c == ':' || c == '/') {
            i++;
            continue;
        }
        const auto wide =
            std::ranges::find_if(kWideSpaces, [&](const std::string& w) { return name.compare(i, w.size(), w) == 0; });
        if (wide != kWideSpaces.end()) {
            out += '_';
            i += wide->size();
            continue;
        }
        out += c;
        i++;
    }
    return out;
}

bool jsTruthy(const Json& object, const char* key) {
    const auto found = object.find(key);
    if (found == object.end())
        return false;
    const Json& value = *found;
    if (value.is_boolean())
        return value.get<bool>();
    if (value.is_number())
        return value.get<double>() != 0.0 && !std::isnan(value.get<double>());
    if (value.is_string())
        return !value.get<std::string>().empty();
    return value.is_object() || value.is_array();
}

Json extrasObject(const std::string& text) {
    if (text.empty())
        return Json::object();
    Json out = Json::parse(text, nullptr, false);
    return out.is_object() ? out : Json::object();
}

} // namespace lcd
