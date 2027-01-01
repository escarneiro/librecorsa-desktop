#include "content/content_catalogue.hpp"

#include "content/zip_file.hpp"

#include <nlohmann/json.hpp>
#include <openssl/evp.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <regex>
#include <set>
#include <stdexcept>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr int kFormat = 1;
constexpr std::size_t kSignatureBytes = 64;
constexpr std::size_t kMostPackages = 5'000;
constexpr std::size_t kMostOutline = 5'000;
constexpr std::size_t kMostText = 2'000;

/// Something the catalogue has wrong: all of it is then refused
struct Wrong : std::runtime_error {
    using std::runtime_error::runtime_error;
};

bool isHex(std::string_view s) {
    return std::ranges::all_of(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

const Json& field(const Json& object, const char* name, const std::string& where) {
    const auto it = object.find(name);
    if (it == object.end())
        throw Wrong(where + "." + name + " is missing");
    return *it;
}

std::string text(const Json& object, const char* name, const std::string& where, bool optional = false) {
    const auto it = object.find(name);
    if (it == object.end()) {
        if (optional)
            return {};
        throw Wrong(where + "." + name + " is missing");
    }
    if (!it->is_string() || it->get_ref<const std::string&>().size() > kMostText)
        throw Wrong(where + "." + name + " isn't text");
    return it->get<std::string>();
}

std::optional<std::string> maybeText(const Json& object, const char* name, const std::string& where) {
    if (!object.contains(name))
        return std::nullopt;
    return text(object, name, where);
}

double number(const Json& v, const std::string& where) {
    if (!v.is_number() || !std::isfinite(v.get<double>()))
        throw Wrong(where + " isn't a number");
    return v.get<double>();
}

ManifestCredit creditOf(const Json& v, const std::string& where) {
    if (!v.is_object())
        throw Wrong(where + " isn't an object");
    ManifestCredit c;
    c.author = text(v, "author", where);
    c.license = text(v, "license", where);
    if (c.author.empty() || c.license.empty())
        throw Wrong(where + " has no author or licence");
    c.url = maybeText(v, "url", where);
    c.authorUrl = maybeText(v, "authorUrl", where);
    c.licenseUrl = maybeText(v, "licenseUrl", where);
    c.note = maybeText(v, "note", where);
    return c;
}

CatalogueCar carOf(const Json& v, const std::string& where) {
    if (!v.is_object())
        throw Wrong(where + " isn't an object");
    CatalogueCar c;
    c.id = text(v, "id", where);
    if (c.id.empty() || !isSafeModPath(c.id) || c.id.find('/') != std::string::npos)
        throw Wrong(where + ".id isn't an id");
    c.title = text(v, "title", where);
    c.sub = text(v, "sub", where, true);
    c.badge = text(v, "badge", where, true);
    c.classId = text(v, "classId", where, true);
    if (const auto year = v.find("year"); year != v.end())
        c.year = static_cast<int>(number(*year, where + ".year"));
    c.preview = text(v, "preview", where, true);
    static const std::regex kPreview("previews/[0-9a-f]{16}\\.webp");
    if (!c.preview.empty() && !std::regex_match(c.preview, kPreview))
        throw Wrong(where + ".preview isn't a preview's name");
    return c;
}

CatalogueTrack trackOf(const Json& v, const std::string& where) {
    if (!v.is_object())
        throw Wrong(where + " isn't an object");
    CatalogueTrack t;
    t.id = text(v, "id", where);
    if (t.id.empty() || !isSafeModPath(t.id) || t.id.find('/') != std::string::npos)
        throw Wrong(where + ".id isn't an id");
    t.name = text(v, "name", where);
    t.layout = text(v, "layout", where, true);
    t.country = text(v, "country", where, true);
    t.city = text(v, "city", where, true);
    t.direction = text(v, "direction", where, true);
    if (const auto length = v.find("lengthM"); length != v.end())
        t.lengthM = number(*length, where + ".lengthM");
    if (const auto turns = v.find("turns"); turns != v.end())
        t.turns = static_cast<int>(number(*turns, where + ".turns"));
    if (const auto outline = v.find("outline"); outline != v.end()) {
        if (!outline->is_array() || outline->size() > kMostOutline)
            throw Wrong(where + ".outline isn't a list of points");
        for (const Json& point : *outline) {
            if (!point.is_array() || point.size() != 2)
                throw Wrong(where + ".outline isn't a list of points");
            t.outline.push_back({number(point[0], where + ".outline"), number(point[1], where + ".outline")});
        }
    }
    return t;
}

CataloguePackage packageOf(const Json& v, const std::string& where) {
    if (!v.is_object())
        throw Wrong(where + " isn't an object");
    CataloguePackage p;
    p.id = text(v, "id", where);
    // As the Worker takes them
    static const std::regex kId("[a-z0-9][a-z0-9.-]{0,99}");
    if (!std::regex_match(p.id, kId))
        throw Wrong(where + ".id isn't a package's id");
    const std::string named = where + " (" + p.id + ")";
    p.name = text(v, "name", named);
    p.version = text(v, "version", named, true);
    p.description = text(v, "description", named, true);
    p.credit = creditOf(field(v, "credit", named), named + ".credit");
    p.sha256 = text(v, "sha256", named);
    if (p.sha256.size() != 64 || !isHex(p.sha256))
        throw Wrong(named + ".sha256 isn't a SHA-256");
    p.file = text(v, "file", named);
    if (p.file != "packages/" + p.id + "/" + p.sha256.substr(0, 16) + ".zip")
        throw Wrong(named + ".file isn't its zip's name");
    const Json& bytes = field(v, "bytes", named);
    if (!bytes.is_number_unsigned() || bytes.get<std::uint64_t>() == 0 ||
        bytes.get<std::uint64_t>() > kPackageMostBytes)
        throw Wrong(named + ".bytes isn't a package's size");
    p.bytes = bytes.get<std::uint64_t>();
    const std::string kind = text(v, "kind", named);
    if (kind == "cars") {
        const Json& cars = field(v, "cars", named);
        if (!cars.is_array() || cars.empty())
            throw Wrong(named + ".cars isn't a list of cars");
        for (const Json& car : cars)
            p.cars.push_back(carOf(car, named + ".cars"));
    } else if (kind == "tracks") {
        const Json& tracks = field(v, "tracks", named);
        if (!tracks.is_array() || tracks.empty())
            throw Wrong(named + ".tracks isn't a list of circuits");
        for (const Json& track : tracks)
            p.tracks.push_back(trackOf(track, named + ".tracks"));
    } else {
        throw Wrong(named + ".kind is neither cars nor tracks");
    }
    return p;
}

/// Its package id and id in it, from `mod:<package>/<id>`
std::optional<std::pair<std::string_view, std::string_view>> partsOf(std::string_view contentId) {
    if (!contentId.starts_with("mod:"))
        return std::nullopt;
    contentId.remove_prefix(4);
    const std::size_t cut = contentId.find('/');
    if (cut == std::string_view::npos)
        return std::nullopt;
    return std::pair{contentId.substr(0, cut), contentId.substr(cut + 1)};
}

} // namespace

const CataloguePackage* Catalogue::package(std::string_view id) const {
    const auto it = std::ranges::find(packages, id, &CataloguePackage::id);
    return it == packages.end() ? nullptr : &*it;
}

const CataloguePackage* Catalogue::packageOfCar(std::string_view contentId) const {
    const auto parts = partsOf(contentId);
    const CataloguePackage* p = parts ? package(parts->first) : nullptr;
    return p && std::ranges::find(p->cars, parts->second, &CatalogueCar::id) != p->cars.end() ? p : nullptr;
}

const CataloguePackage* Catalogue::packageOfTrack(std::string_view contentId) const {
    const auto parts = partsOf(contentId);
    const CataloguePackage* p = parts ? package(parts->first) : nullptr;
    return p && std::ranges::find(p->tracks, parts->second, &CatalogueTrack::id) != p->tracks.end() ? p
                                                                                                    : nullptr;
}

std::optional<PublicKey> publicKeyOf(std::string_view hex) {
    if (hex.size() != 64 || !isHex(hex))
        return std::nullopt;
    PublicKey key{};
    for (std::size_t i = 0; i < key.size(); i++)
        key[i] = static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(i * 2, 2)), nullptr, 16));
    return key;
}

bool signedBy(std::string_view text, std::span<const std::byte> signature, const PublicKey& key) {
    if (signature.size() != kSignatureBytes)
        return false;
    const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> pkey(
        EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, key.data(), key.size()), &EVP_PKEY_free);
    const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    if (!pkey || !ctx || EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, pkey.get()) != 1)
        return false;
    return EVP_DigestVerify(ctx.get(), reinterpret_cast<const unsigned char*>(signature.data()),
                            signature.size(), reinterpret_cast<const unsigned char*>(text.data()),
                            text.size()) == 1;
}

CatalogueRead readCatalogue(std::string_view text, std::span<const std::byte> signature, const PublicKey& key,
                            std::int64_t atLeast) {
    if (!signedBy(text, signature, key))
        return {std::nullopt, "The content server's catalogue isn't signed by LibreCorsa Desktop's key"};
    const Json json = Json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object())
        return {std::nullopt, "The content server's catalogue can't be read"};
    try {
        const std::string top = "catalogue";
        const Json& format = field(json, "format", top);
        if (!format.is_number_integer() || format.get<int>() != kFormat)
            return {std::nullopt,
                    "The content server's catalogue is of a newer kind: a newer version of the game "
                    "reads it"};
        Catalogue catalogue;
        const Json& published = field(json, "published", top);
        if (!published.is_number_integer())
            throw Wrong("catalogue.published isn't a whole number");
        catalogue.published = published.get<std::int64_t>();
        if (catalogue.published < atLeast)
            return {std::nullopt, "The content server offers an older catalogue (" +
                                      std::to_string(catalogue.published) + ") than the one kept (" +
                                      std::to_string(atLeast) + ")"};
        const Json& packages = field(json, "packages", top);
        if (!packages.is_array() || packages.size() > kMostPackages)
            throw Wrong("catalogue.packages isn't a list");
        std::set<std::string> seen;
        for (const Json& p : packages) {
            CataloguePackage package = packageOf(p, "catalogue.packages");
            if (!seen.insert(package.id).second)
                throw Wrong("catalogue.packages has " + package.id + " twice");
            catalogue.packages.push_back(std::move(package));
        }
        return {std::move(catalogue), {}};
    } catch (const Wrong& why) {
        return {std::nullopt, std::string("The content server's catalogue can't be read: ") + why.what()};
    } catch (const Json::exception& why) {
        return {std::nullopt, std::string("The content server's catalogue can't be read: ") + why.what()};
    }
}

} // namespace lcd
