// The content server's catalogue and packages as the program asks for them (app/content_downloads), from a
// made-up server in the test that can break off, ignore a range or refuse
#include "app/content_downloads.hpp"
#include "tests/made_up_signer.hpp"
#include "tests/made_up_zip.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using lcd::ContentDownloads;
using lcd::test::Signer;

namespace {

/// A folder of its own, gone afterwards
struct Folder {
    fs::path path = fs::temp_directory_path() / ("lcd-downloads-" + std::to_string(std::random_device{}()));
    Folder() { fs::create_directories(path); }
    ~Folder() {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

/// What Qt needs to run, for one test at a time
struct Running {
    int argc = 1;
    char name[5] = "test";
    char* argv[1] = {name};
    QCoreApplication app{argc, argv};
};

/// Runs Qt's events until `done` or so many milliseconds have passed
template <class Done> bool until(Done done, int ms = 10'000) {
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

/// An HTTP/1.1 server of files, which can be told to misbehave
struct MadeUpServer {
    QTcpServer server;
    std::map<std::string, QByteArray> files;
    /// Answered instead, by path
    std::map<std::string, int> status;
    /// Sends no more of a body than this, then hangs up
    std::optional<qint64> cutAt;
    /// Sends all of it again, whatever range is asked for
    bool ignoreRange = false;
    std::vector<std::string> asked;
    std::vector<std::string> ranges;
    std::vector<std::string> tags;

    MadeUpServer() {
        REQUIRE(server.listen(QHostAddress::LocalHost, 0));
        QObject::connect(&server, &QTcpServer::newConnection, [this] {
            while (QTcpSocket* socket = server.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { answer(socket); });
            }
        });
    }

    QString address() const { return QString("http://127.0.0.1:%1").arg(server.serverPort()); }

    void answer(QTcpSocket* socket) {
        QByteArray& got = pending[socket];
        got += socket->readAll();
        const qsizetype end = got.indexOf("\r\n\r\n");
        if (end < 0)
            return;
        const QList<QByteArray> lines = got.left(end).split('\n');
        pending.erase(socket);
        const QList<QByteArray> first = lines[0].trimmed().split(' ');
        const std::string path = first.value(1).mid(1).toStdString();
        asked.push_back(path);
        QByteArray range;
        QByteArray tag;
        for (const QByteArray& line : lines.mid(1)) {
            const qsizetype colon = line.indexOf(':');
            const QByteArray name = line.left(colon).trimmed().toLower();
            const QByteArray value = line.mid(colon + 1).trimmed();
            if (name == "range")
                range = value;
            if (name == "if-none-match")
                tag = value;
        }
        ranges.push_back(range.toStdString());
        tags.push_back(tag.toStdString());
        const auto send = [socket](int code, const QByteArray& head, const QByteArray& body) {
            socket->write("HTTP/1.1 " + QByteArray::number(code) + " X\r\n" + head +
                          "Connection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        };
        if (const auto it = status.find(path); it != status.end())
            return send(it->second, "Content-Length: 0\r\n", {});
        const auto file = files.find(path);
        if (file == files.end())
            return send(404, "Content-Length: 0\r\n", {});
        const QByteArray etag =
            "\"" + QCryptographicHash::hash(file->second, QCryptographicHash::Md5).toHex() + "\"";
        if (!tag.isEmpty() && tag == etag)
            return send(304, "ETag: " + etag + "\r\nContent-Length: 0\r\n", {});
        qint64 from = 0;
        if (range.startsWith("bytes=") && !ignoreRange)
            from = range.mid(6, range.indexOf('-') - 6).toLongLong();
        const QByteArray body = file->second.mid(from);
        QByteArray head = "ETag: " + etag + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
        if (from > 0)
            head += "Content-Range: bytes " + QByteArray::number(from) + "-" +
                    QByteArray::number(file->second.size() - 1) + "/" +
                    QByteArray::number(file->second.size()) + "\r\n";
        send(from > 0 ? 206 : 200, head, cutAt ? body.left(*cutAt) : body);
    }

    std::map<QTcpSocket*, QByteArray> pending;
};

std::string manifest(const std::string& version) {
    return nlohmann::json{{"format", 1},
                          {"id", "test.pack"},
                          {"name", "Pack"},
                          {"version", version},
                          {"credit", {{"author", "Someone"}, {"license", "CC0 1.0"}}},
                          {"tracks",
                           {{{"id", "full"},
                             {"name", "Ring"},
                             {"layout", "Full"},
                             {"country", "Italy"},
                             {"city", "Town"},
                             {"lengthM", 1800},
                             {"turns", 7},
                             {"direction", "clockwise"},
                             {"data", "t/track_data.json"}}}}}
        .dump();
}

/// A package's zip, a few hundred kilobytes so it comes in many pieces
QByteArray packageZip(const std::string& version) {
    const std::string filler(300'000, static_cast<char>('a' + version.size()));
    return QByteArray::fromStdString(lcd::test::zipOf(
        {{"mod.json", manifest(version)}, {"t/track_data.json", "{}"}, {"t/filler.txt", filler}}));
}

/// The server's catalogue of that zip, signed; `sha` other than its own for a damaged download
void publish(MadeUpServer& server, const Signer& signer, const QByteArray& zip, int published,
             std::optional<std::string> sha = std::nullopt) {
    const std::string hash =
        sha.value_or(QCryptographicHash::hash(zip, QCryptographicHash::Sha256).toHex().toStdString());
    const std::string file = "packages/test.pack/" + hash.substr(0, 16) + ".zip";
    const nlohmann::json catalogue{{"format", 1},
                                   {"published", published},
                                   {"packages",
                                    {{{"id", "test.pack"},
                                      {"kind", "tracks"},
                                      {"name", "Pack"},
                                      {"version", "1"},
                                      {"credit", {{"author", "Someone"}, {"license", "CC0 1.0"}}},
                                      {"file", file},
                                      {"bytes", zip.size()},
                                      {"sha256", hash},
                                      {"tracks", {{{"id", "full"}, {"name", "Ring"}}}}}}}};
    const std::string text = catalogue.dump();
    server.files["catalogue.json"] = QByteArray::fromStdString(text);
    const std::vector<std::byte> signature = signer.sign(text);
    server.files["catalogue.json.sig"] =
        QByteArray(reinterpret_cast<const char*>(signature.data()), static_cast<qsizetype>(signature.size()));
    server.files[file] = zip;
}

/// A fresh downloader on that folder and server, its catalogue asked for
struct Asking {
    ContentDownloads downloads;
    int changed = 0;
    QString failed;
    std::vector<QString> installed;
    std::vector<QString> broke;
    bool answered = false;

    Asking(const Signer& signer, const fs::path& folder, const MadeUpServer& server)
        : downloads(signer.publicKey) {
        downloads.setFolder(folder);
        downloads.setServer(server.address(), true);
        QObject::connect(&downloads, &ContentDownloads::catalogueChanged, [this] { changed++; });
        QObject::connect(&downloads, &ContentDownloads::catalogueFailed,
                         [this](const QString& why) { failed = why; });
        QObject::connect(&downloads, &ContentDownloads::answered, [this] { answered = true; });
        QObject::connect(&downloads, &ContentDownloads::installed,
                         [this](const QString& id) { installed.push_back(id); });
        QObject::connect(&downloads, &ContentDownloads::failed,
                         [this](const QString&, const QString& why) { broke.push_back(why); });
    }

    bool ask() {
        answered = false;
        downloads.refresh();
        return until([this] { return answered; });
    }

    /// Downloads it and waits for the end, whichever
    bool fetch() {
        const std::size_t before = installed.size() + broke.size();
        CHECK(downloads.download("test.pack").isEmpty());
        return until([&] { return installed.size() + broke.size() > before; });
    }
};

} // namespace

TEST_CASE("content downloads: the catalogue is taken signed, kept, and asked again by its tag") {
    const Running qt;
    const Folder folder;
    const Signer signer;
    MadeUpServer server;
    publish(server, signer, packageZip("1"), 4);

    Asking first(signer, folder.path, server);
    CHECK(first.downloads.catalogue() == nullptr);
    REQUIRE(first.ask());
    CHECK(first.failed.isEmpty());
    REQUIRE(first.downloads.catalogue() != nullptr);
    CHECK(first.downloads.catalogue()->published == 4);
    CHECK(first.changed == 1);
    CHECK(server.asked == std::vector<std::string>{"catalogue.json", "catalogue.json.sig"});

    // Asked again, it says which it has, and the server has nothing new
    REQUIRE(first.ask());
    CHECK(first.changed == 1);
    CHECK_FALSE(server.tags.back().empty());
    CHECK(server.asked.size() == 3);

    // Another start finds it kept, with no server at all
    Asking later(signer, folder.path, server);
    later.downloads.setServer("http://127.0.0.1:1", true);
    REQUIRE(later.downloads.catalogue() != nullptr);
    CHECK(later.downloads.catalogue()->published == 4);
    REQUIRE(later.ask());
    CHECK(later.failed.startsWith("The content server can't be reached"));
    CHECK(later.downloads.catalogue() != nullptr);
}

TEST_CASE(
    "content downloads: a catalogue not signed by the key, or older, is refused and the kept one stays") {
    const Running qt;
    const Folder folder;
    const Signer signer;
    const Signer stranger;
    MadeUpServer server;
    publish(server, signer, packageZip("1"), 4);
    Asking asking(signer, folder.path, server);
    REQUIRE(asking.ask());
    REQUIRE(asking.downloads.catalogue() != nullptr);

    SUBCASE("another key's") {
        publish(server, stranger, packageZip("2"), 5);
    }
    SUBCASE("changed after it was signed") {
        publish(server, signer, packageZip("2"), 5);
        server.files["catalogue.json"].replace("\"Pack\"", "\"Pick\"");
    }
    SUBCASE("an older one") {
        publish(server, signer, packageZip("2"), 3);
    }
    SUBCASE("no signature") {
        publish(server, signer, packageZip("2"), 5);
        server.files.erase("catalogue.json.sig");
    }
    REQUIRE(asking.ask());
    CHECK_FALSE(asking.failed.isEmpty());
    CHECK(asking.changed == 1);
    REQUIRE(asking.downloads.catalogue() != nullptr);
    CHECK(asking.downloads.catalogue()->published == 4);
    // Nor kept for the next start
    Asking again(signer, folder.path, server);
    CHECK(again.downloads.catalogue()->published == 4);
}

TEST_CASE("content downloads: a package comes, is checked and installed") {
    const Running qt;
    const Folder folder;
    const Signer signer;
    MadeUpServer server;
    const QByteArray zip = packageZip("1");
    publish(server, signer, zip, 1);
    Asking asking(signer, folder.path, server);
    REQUIRE(asking.ask());

    std::vector<std::uint64_t> seen;
    QObject::connect(&asking.downloads, &ContentDownloads::progressed, [&](const QString& id) {
        if (const auto p = asking.downloads.progress(id);
            p && p->state == ContentDownloads::Progress::State::Downloading)
            seen.push_back(p->got);
    });
    CHECK_FALSE(asking.downloads.current("test.pack"));
    REQUIRE(asking.fetch());
    REQUIRE(asking.broke.empty());
    CHECK(asking.installed == std::vector<QString>{"test.pack"});
    CHECK(fs::is_regular_file(folder.path / "test.pack" / "mod.json"));
    CHECK(fs::is_regular_file(folder.path / "test.pack" / "t" / "filler.txt"));
    CHECK(fs::is_empty(folder.path / ".parts"));
    CHECK_FALSE(asking.downloads.progress("test.pack"));
    CHECK(asking.downloads.current("test.pack"));
    CHECK_FALSE(asking.downloads.outdated("test.pack"));
    REQUIRE(seen.size() > 1);
    CHECK(std::ranges::is_sorted(seen));
    CHECK(seen.back() == static_cast<std::uint64_t>(zip.size()));

    // Known as the catalogue's by the next start too; a newer catalogue makes it outdated
    Asking later(signer, folder.path, server);
    CHECK(later.downloads.current("test.pack"));
    publish(server, signer, packageZip("2"), 2);
    REQUIRE(later.ask());
    CHECK(later.downloads.outdated("test.pack"));
    REQUIRE(later.fetch());
    CHECK(later.broke.empty());
    CHECK(later.downloads.current("test.pack"));
    std::ifstream in(folder.path / "test.pack" / "mod.json");
    CHECK(nlohmann::json::parse(in)["version"] == "2");

    // Removed in the Mods panel: not a download of the catalogue's any more, at the next start too
    later.downloads.forget("test.pack");
    CHECK_FALSE(later.downloads.current("test.pack"));
    CHECK_FALSE(later.downloads.outdated("test.pack"));
    const Asking again(signer, folder.path, server);
    CHECK_FALSE(again.downloads.current("test.pack"));
}

TEST_CASE("content downloads: a broken download goes on from where it stopped") {
    const Running qt;
    const Folder folder;
    const Signer signer;
    MadeUpServer server;
    const QByteArray zip = packageZip("1");
    publish(server, signer, zip, 1);
    Asking asking(signer, folder.path, server);
    REQUIRE(asking.ask());

    server.cutAt = zip.size() / 3;
    REQUIRE(asking.fetch());
    REQUIRE(asking.broke.size() == 1);
    CHECK(asking.broke[0].contains("from where it stopped"));
    CHECK(asking.downloads.progress("test.pack")->state == ContentDownloads::Progress::State::Failed);
    CHECK_FALSE(fs::exists(folder.path / "test.pack"));

    server.cutAt.reset();
    SUBCASE("the rest asked for") {
        REQUIRE(asking.fetch());
        CHECK(asking.broke.size() == 1);
        CHECK(server.ranges.back() == "bytes=" + std::to_string(zip.size() / 3) + "-");
    }
    SUBCASE("a server that sends all of it again") {
        server.ignoreRange = true;
        REQUIRE(asking.fetch());
        CHECK(asking.broke.size() == 1);
    }
    CHECK(asking.installed == std::vector<QString>{"test.pack"});
    CHECK(asking.downloads.current("test.pack"));
    CHECK(fs::is_empty(folder.path / ".parts"));
}

TEST_CASE("content downloads: what isn't the catalogue's, or what the server refuses, is said and nothing is "
          "installed") {
    const Running qt;
    const Folder folder;
    const Signer signer;
    MadeUpServer server;
    const QByteArray zip = packageZip("1");
    std::string contains;

    SUBCASE("damaged: another checksum") {
        std::string other = QCryptographicHash::hash(zip, QCryptographicHash::Sha256).toHex().toStdString();
        other[20] = other[20] == '0' ? '1' : '0';
        publish(server, signer, zip, 1, other);
        contains = "damaged";
    }
    SUBCASE("taken down") {
        publish(server, signer, zip, 1);
        for (const auto& [path, body] : server.files)
            if (path.starts_with("packages/"))
                server.status[path] = 410;
        contains = "no longer handed out";
    }
    SUBCASE("too many") {
        publish(server, signer, zip, 1);
        for (const auto& [path, body] : server.files)
            if (path.starts_with("packages/"))
                server.status[path] = 429;
        contains = "try again in a minute";
    }
    SUBCASE("gone") {
        publish(server, signer, zip, 1);
        for (auto it = server.files.begin(); it != server.files.end();)
            it = it->first.starts_with("packages/") ? server.files.erase(it) : std::next(it);
        contains = "doesn't have it";
    }
    Asking asking(signer, folder.path, server);
    REQUIRE(asking.ask());
    REQUIRE(asking.fetch());
    REQUIRE(asking.broke.size() == 1);
    CAPTURE(asking.broke[0].toStdString());
    CHECK(asking.broke[0].contains(QString::fromStdString(contains)));
    CHECK(asking.installed.empty());
    CHECK_FALSE(fs::exists(folder.path / "test.pack"));
    CHECK_FALSE(asking.downloads.current("test.pack"));
    if (contains == "damaged")
        CHECK(fs::is_empty(folder.path / ".parts"));
}

TEST_CASE("content downloads: switched off, nothing is asked; a download can be called off") {
    const Running qt;
    const Folder folder;
    const Signer signer;
    MadeUpServer server;
    publish(server, signer, packageZip("1"), 1);
    Asking asking(signer, folder.path, server);
    REQUIRE(asking.ask());

    asking.downloads.setServer(server.address(), false);
    const std::size_t before = server.asked.size();
    asking.downloads.refresh();
    CHECK(asking.downloads.download("test.pack").contains("switched off"));
    QCoreApplication::processEvents();
    CHECK(server.asked.size() == before);

    asking.downloads.setServer(server.address(), true);
    CHECK(asking.downloads.download("nobody.else").contains("doesn't offer"));
    CHECK(asking.downloads.download("test.pack").isEmpty());
    REQUIRE(asking.downloads.progress("test.pack"));
    asking.downloads.cancel("test.pack");
    CHECK_FALSE(asking.downloads.progress("test.pack"));
    until([] { return false; }, 500);
    CHECK(asking.installed.empty());
    CHECK(asking.broke.empty());
}
