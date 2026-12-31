#include "app/converter.hpp"

#include "content/convertible.hpp"
#include "content/mod_store.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <fstream>
#include <map>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <csignal>
#include <sys/resource.h>
#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#endif
#endif

namespace lcd {

namespace {

namespace fs = std::filesystem;

/// The vehicle models a car may be put on: those this version drives (content/car_file.cpp `kOwnCars`)
constexpr const char* kBases = "vw-scirocco-gtx,nissan-r33-jgtc,nissan-r32-jtcc";
/// The mark an import leaves in its package: the folder it came from (scripts/mods/lib/manifest-file.ts)
constexpr const char* kImportedFrom = "imported-from.txt";
constexpr int kShownLog = 80;

QString textOf(const fs::path& path) {
    return QString::fromStdU16String(path.generic_u16string());
}

QJsonObject objectIn(const fs::path& file) {
    QFile in(textOf(file));
    return in.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(in.readAll()).object() : QJsonObject();
}

/// Without what would lead a Python or Node.js to other libraries and packages than its own, as an AppImage
/// may
QProcessEnvironment cleanEnvironment() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const QString& name : env.keys())
        if (name.startsWith("PYTHON") || name.startsWith("NODE_") || name.startsWith("npm_") ||
            name == "LD_LIBRARY_PATH" || name == "LD_PRELOAD" || name == "VIRTUAL_ENV")
            env.remove(name);
    return env;
}

/// The first Python that will do, as its program and version. Waits for each: on a thread of its own.
std::pair<QString, QString> findPython() {
    struct Candidate {
        const char* name;
        QStringList before;
    };
#ifdef Q_OS_WIN
    const std::vector<Candidate> candidates{{"py", {"-3"}}, {"python", {}}, {"python3", {}}};
#else
    const std::vector<Candidate> candidates{{"python3", {}},    {"python", {}},     {"python3.14", {}},
                                            {"python3.13", {}}, {"python3.12", {}}, {"python3.11", {}},
                                            {"python3.10", {}}};
#endif
    for (const Candidate& c : candidates) {
        const QString program = QStandardPaths::findExecutable(c.name);
        if (program.isEmpty())
            continue;
        QProcess ask;
        ask.setProcessEnvironment(cleanEnvironment());
        // Its own path, as Windows' `py` only starts another. The Microsoft Store's stand-in fails here.
        ask.start(program,
                  QStringList(c.before)
                      << "-I" << "-c"
                      << "import sys, ssl, zipfile, venv; print(sys.executable); "
                         "print('%d.%d.%d' % sys.version_info[:3]); sys.exit(sys.version_info < (3, 8))");
        if (!ask.waitForFinished(8000) || ask.exitStatus() != QProcess::NormalExit || ask.exitCode() != 0) {
            ask.kill();
            ask.waitForFinished(1000);
            continue;
        }
        const QStringList said = QString::fromLocal8Bit(ask.readAllStandardOutput()).split('\n');
        if (said.size() >= 2 && QFileInfo(said[0].trimmed()).isFile())
            return {said[0].trimmed(), said[1].trimmed()};
    }
    return {};
}

QString counted(std::size_t n, const char* one, const char* more) {
    return QString("%1 %2").arg(n).arg(QLatin1String(n == 1 ? one : more));
}

} // namespace

Converter::Converter(QObject* parent) : QObject(parent) {}

Converter::~Converter() {
    then_ = nullptr;
    if (process_) {
        process_->disconnect(this);
        endProgram();
        process_->waitForFinished(3000);
    }
    if (worker_.joinable())
        worker_.join();
#ifdef Q_OS_WIN
    if (job_ != nullptr)
        CloseHandle(job_);
#endif
}

void Converter::setPlaces(std::optional<fs::path> bundle, fs::path tools) {
    bundle_ = std::move(bundle);
    folder_ = std::move(tools);
    emit changed();
}

QString Converter::toolsFolder() const {
    return QDir::toNativeSeparators(textOf(folder_));
}

void Converter::setLines(const QString& lines) {
    if (lines != lines_ && (lines == "quick" || lines == "good" || lines == "best")) {
        lines_ = lines;
        emit changed();
    }
}

QVariantList Converter::steps() const {
    QVariantList out;
    for (const ConverterOutput::Named& s : output_.steps()) {
        const char* state = s.state == ConverterOutput::Step::Running  ? "running"
                            : s.state == ConverterOutput::Step::Done   ? "done"
                            : s.state == ConverterOutput::Step::Failed ? "failed"
                                                                       : "stopped";
        out.append(QVariantMap{{"title", QString::fromStdString(s.title)}, {"state", state}});
    }
    return out;
}

QString Converter::log() const {
    QStringList out;
    const std::vector<std::string>& log = output_.log();
    for (std::size_t i = log.size() - std::min<std::size_t>(log.size(), kShownLog); i < log.size(); i++)
        out << QString::fromStdString(log[i]);
    return out.join('\n');
}

std::optional<Converter::Programs> Converter::programs(bool anyVersion) const {
    if (!bundle_)
        return std::nullopt;
    const QJsonObject have = objectIn(folder_ / "tools.json");
    const QJsonObject wanted = objectIn(*bundle_ / "desktop.json");
    const char* key = anyVersion ? "packages" : "id";
    if (have.isEmpty() || have[key].toString().isEmpty() || have[key] != wanted[key])
        return std::nullopt;
    Programs out{have["python"].toString(), have["node"].toString()};
    if (!QFileInfo(out.python).isFile() || !QFileInfo(out.node).isFile())
        return std::nullopt;
    return out;
}

void Converter::look() {
    if (!bundle_ || !running_.isEmpty() || working_ > 0)
        return;
    // After an update of the program only its own files have to be copied anew, which needs no asking: as
    // ready
    if (programs(true)) {
        tools_ = "ready";
        emit changed();
        return;
    }
    if (tools_ != "missing" && tools_ != "noPython")
        tools_ = "looking";
    emit changed();
    away([this] {
        return [this, found = findPython()] {
            pythonProgram_ = found.first;
            python_ = found.second;
            tools_ = pythonProgram_.isEmpty() ? "noPython" : "missing";
            emit changed();
        };
    });
}

void Converter::away(std::function<std::function<void()>()> work) {
    working_++;
    // Waits for the one before it
    worker_ = {};
    worker_ = std::jthread([this, work = std::move(work)] {
        std::function<void()> then = work();
        QMetaObject::invokeMethod(
            this,
            [this, then = std::move(then)] {
                working_--;
                then();
            },
            Qt::QueuedConnection);
    });
}

QProcessEnvironment Converter::environment() const {
    QProcessEnvironment env = cleanEnvironment();
    env.insert("PYTHONUNBUFFERED", "1");
    env.insert("PYTHONUTF8", "1");
    env.insert("PYTHONDONTWRITEBYTECODE", "1");
    // Beside the tools: a circuit's files are gigabytes, too much for a temporary folder in memory
    const QString temporary = QDir::toNativeSeparators(textOf(work() / "tmp"));
    for (const char* name : {"TMPDIR", "TMP", "TEMP"})
        env.insert(name, temporary);
    if (const std::optional<Programs> p = programs()) {
        env.insert("LIBRECORSA_PYTHON", QDir::toNativeSeparators(p->python));
        env.insert("PATH", QDir::toNativeSeparators(QFileInfo(p->node).absolutePath()) +
                               QDir::listSeparator() + env.value("PATH"));
    }
    env.insert("LIBRECORSA_BASES", kBases);
    return env;
}

void Converter::start(const QString& program, const QStringList& arguments, const QString& folder,
                      std::function<void(bool)> then) {
    output_ = {};
    then_ = std::move(then);
    process_ = std::make_unique<QProcess>();
    process_->setProgram(program);
    process_->setArguments(arguments);
    process_->setWorkingDirectory(folder);
    process_->setProcessEnvironment(environment());
    process_->setProcessChannelMode(QProcess::MergedChannels);
    process_->setStandardInputFile(QProcess::nullDevice());
    // It takes all of the processor for minutes, and the game goes on meanwhile. It starts programs of its
    // own, which have to end with it.
#ifdef Q_OS_WIN
    process_->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
    });
    connect(process_.get(), &QProcess::started, this, [this] {
        if (job_ == nullptr) {
            job_ = CreateJobObjectW(nullptr, nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        }
        if (HANDLE child = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE,
                                       static_cast<DWORD>(process_->processId()))) {
            AssignProcessToJobObject(job_, child);
            CloseHandle(child);
        }
    });
#else
    process_->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    process_->setChildProcessModifier([] {
        setpriority(PRIO_PROCESS, 0, 10);
#ifdef Q_OS_LINUX
        // Also when the game is killed, or crashes: it would go on unseen for minutes
        prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
    });
#endif
    connect(process_.get(), &QProcess::readyRead, this, [this] {
        output_.add(process_->readAll().toStdString());
        emit progressed();
    });
    const auto ended = [this](bool well) {
        output_.add(process_->readAll().toStdString());
        output_.end(well        ? ConverterOutput::Step::Done
                    : stopping_ ? ConverterOutput::Step::Stopped
                                : ConverterOutput::Step::Failed);
        emit progressed();
        process_.release()->deleteLater();
        if (const auto next = std::exchange(then_, nullptr))
            next(well);
    };
    connect(process_.get(), &QProcess::finished, this, [ended](int code, QProcess::ExitStatus status) {
        ended(status == QProcess::NormalExit && code == 0);
    });
    connect(process_.get(), &QProcess::errorOccurred, this, [this, ended](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            output_.add("failed: " + process_->program().toStdString() + " can't be started (" +
                        process_->errorString().toStdString() + ")\n");
            ended(false);
        }
    });
    process_->start();
}

void Converter::endProgram() {
    if (!process_ || process_->processId() == 0)
        return;
#ifdef Q_OS_WIN
    if (job_ != nullptr)
        TerminateJobObject(job_, 1);
    process_->kill();
#else
    // Its whole group: it is a session of its own
    ::kill(-static_cast<pid_t>(process_->processId()), SIGKILL);
#endif
}

void Converter::stop() {
    if (running_.isEmpty() || stopping_)
        return;
    stopping_ = true;
    endProgram();
    emit changed();
}

void Converter::forget() {
    if (!running_.isEmpty())
        return;
    results_.clear();
    items_.clear();
    index_ = 0;
    output_ = {};
    emit changed();
    emit progressed();
}

void Converter::prepare(std::function<void(bool)> then) {
    std::error_code error;
    fs::create_directories(work() / "tmp", error);
    // The Python fetched before, where there is one: it needs none of the player's then
    QString python = pythonProgram_;
    if (const std::optional<Programs> before = programs(true); before && python.isEmpty())
        python = before->python;
    start(python,
          {"-I", QDir::toNativeSeparators(textOf(*bundle_ / "prepare.py")),
           QDir::toNativeSeparators(textOf(folder_))},
          textOf(folder_), std::move(then));
}

void Converter::fetchTools() {
    if (!bundle_ || !running_.isEmpty() || tools_ != "missing")
        return;
    forget();
    running_ = "tools";
    stopping_ = false;
    emit changed();
    prepare([this](bool well) {
        running_.clear();
        if (well && programs()) {
            tools_ = "ready";
        } else {
            const QString why = QString::fromStdString(output_.reason());
            results_ = {QVariantMap{{"name", "The converter's tools"},
                                    {"state", stopping_ ? "stopped" : "failed"},
                                    {"reason", stopping_ ? QString() : why},
                                    {"adds", QString()},
                                    {"credit", QString()},
                                    {"warnings", QStringList()}}};
        }
        emit changed();
    });
}

void Converter::convert(std::vector<Item> items) {
    if (!bundle_ || !running_.isEmpty() || items.empty() || !programs(true))
        return;
    forget();
    items_ = std::move(items);
    index_ = 0;
    stopping_ = false;
    running_ = "convert";
    name_ = items_.front().name;
    emit changed();
    if (programs()) {
        next();
        return;
    }
    // The program was updated since: its tools copied anew first
    prepare([this](bool well) {
        if (well && programs()) {
            next();
            return;
        }
        index_ = 1;
        finish(stopping_ ? "stopped" : "failed", QString::fromStdString(output_.reason()));
    });
}

void Converter::next() {
    if (stopping_ || index_ >= count()) {
        running_.clear();
        away([folder = work()] {
            std::error_code error;
            fs::remove_all(folder, error);
            return std::function<void()>([] {});
        });
        emit changed();
        return;
    }
    const Item& item = items_[static_cast<std::size_t>(index_++)];
    name_ = item.name;
    output_ = {};
    output_.add(item.archive ? "==> Unpacking\n" : "==> Starting\n");
    emit changed();
    emit progressed();
    away([this, item, folder = work(), tools = folder_, mods = mods_]() -> std::function<void()> {
        fs::path from = item.from;
        try {
            // What a conversion that was stopped left behind
            fs::remove_all(folder);
            fs::create_directories(folder / "tmp");
            fs::create_directories(folder / "out");
            for (const auto& built : fs::directory_iterator(tools / "converter" / "public" / "tracks"))
                if (built.is_directory())
                    fs::remove_all(built.path());
            // The importer takes a new name where another mod's package has its own: it knows them by this
            // mark
            for (const auto& [id, package] : packageFolders(mods))
                if (fs::is_regular_file(package / kImportedFrom)) {
                    fs::create_directories(folder / "out" / id);
                    fs::copy_file(package / kImportedFrom, folder / "out" / id / kImportedFrom);
                }
            if (item.archive) {
                const std::unique_ptr<PackageSource> source = archiveSource(item.from);
                Convertible what{item.inside, item.name.toStdString(), item.kind, item.file};
                from = unpackConvertible(*source, what, folder / "in");
            }
        } catch (const std::exception& why) {
            return [this, said = QString::fromUtf8(why.what())] { finish("failed", said); };
        }
        if (!item.file.empty())
            from /= fs::path(std::u8string(item.file.begin(), item.file.end()));
        return [this, from] { convertOne(from); };
    });
}

void Converter::convertOne(const fs::path& from) {
    const std::optional<Programs> use = programs();
    if (stopping_ || !use) {
        finish(stopping_ ? "stopped" : "failed", stopping_ ? "" : "The converter's tools are gone.");
        return;
    }
    const Item& item = items_[static_cast<std::size_t>(index_ - 1)];
    const fs::path tools = folder_ / "converter";
    QStringList arguments{QDir::toNativeSeparators(textOf(tools / "scripts" / "mods" / "mod-tool.mjs")),
                          "import",
                          QString::fromStdString(item.kind),
                          QDir::toNativeSeparators(textOf(from)),
                          "--out",
                          QDir::toNativeSeparators(textOf(work() / "out"))};
    if (isCircuitKind(item.kind) && lines_ != "good")
        arguments << (lines_ == "quick" ? "--no-line-opt" : "--best-lines");
    start(use->node, arguments, textOf(tools), [this](bool well) {
        if (well && !stopping_)
            install();
        else
            finish(stopping_ ? "stopped" : "failed", QString::fromStdString(output_.reason()));
    });
}

void Converter::install() {
    away([this, out = work() / "out", mods = mods_]() -> std::function<void()> {
        QStringList adds;
        QStringList credits;
        QStringList warnings;
        std::vector<std::string> errors;
        std::size_t installedOnes = 0;
        for (const auto& [id, folder] : packageFolders(out)) {
            const InstallResult result = installPackageFrom(folder, mods);
            if (!result.manifest) {
                errors.insert(errors.end(), result.errors.begin(), result.errors.end());
                continue;
            }
            installedOnes++;
            const Manifest& m = *result.manifest;
            if (m.cars && !m.cars->empty())
                adds << counted(m.cars->size(), "car", "cars");
            if (m.tracks && !m.tracks->empty())
                adds << counted(m.tracks->size(), "circuit layout", "circuit layouts");
            credits << QString("%1, licence: %2")
                           .arg(QString::fromStdString(m.credit.author),
                                QString::fromStdString(m.credit.license));
            // As the game will read it
            const GameContent game = readGameContent({.modFolders = {}, .own = mods});
            for (const ContentPackage& p : game.packages)
                if (p.id == id)
                    for (const std::string& error : p.errors)
                        warnings << QString::fromStdString(error);
            for (const ContentCar& car : game.cars)
                if (car.mod.packageId == id && car.notDrivable)
                    warnings << QString("%1 can't be driven: %2")
                                    .arg(QString::fromStdString(car.title),
                                         QString::fromStdString(*car.notDrivable));
        }
        return [this, adds, credits, warnings, errors, installedOnes] {
            if (installedOnes == 0) {
                finish("failed", errors.empty() ? QString("The converter wrote no package.")
                                                : QString::fromStdString(errors.front()));
                return;
            }
            emit installed();
            finish("done", {});
            QVariantMap last = results_.last().toMap();
            last["adds"] = adds.join(" · ");
            last["credit"] = credits.join(" · ");
            last["warnings"] = last["warnings"].toStringList() + warnings;
            results_.last() = last;
            emit changed();
        };
    });
}

void Converter::finish(const QString& state, const QString& reason) {
    QStringList warnings;
    if (state == "done")
        for (const std::string& w : output_.warnings())
            warnings << QString::fromStdString(w);
    results_.append(
        QVariantMap{{"name", name_},
                    {"state", state},
                    {"reason", state == "failed" && reason.isEmpty()
                                   ? QString("The converter stopped with an error: the log says where.")
                                   : reason},
                    {"adds", QString()},
                    {"credit", QString()},
                    {"warnings", warnings}});
    emit changed();
    next();
}

} // namespace lcd
