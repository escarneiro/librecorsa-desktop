#pragma once

#include "content/converter_output.hpp"
#include "content/game_content.hpp"

#include <QObject>
#include <QProcess>
#include <QString>
#include <QVariantList>

#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace lcd {

/// Turns another game's circuits and cars into mod packages (the web's launcher/jobs.go and toolchain.go),
/// with the import tools the program carries (native/converter). They run on Python and Node.js. The player
/// needs any Python; the versions the tools are written for are fetched with it once, when asked, into a
/// folder of the program's own (native/converter/prepare.py). One thing at a time, in programs apart, while
/// the game goes on. In QML as `scene.mods.converter`.
class Converter : public QObject {
    Q_OBJECT
    /// The program carries the import tools (one built without Node.js doesn't)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    /// The tools: "looking", "missing", "ready", or "noPython" when there is none to fetch them with
    Q_PROPERTY(QString tools READ tools NOTIFY changed)
    /// The Python found, as "3.13.2"; "" for none
    Q_PROPERTY(QString python READ python NOTIFY changed)
    Q_PROPERTY(QString toolsFolder READ toolsFolder NOTIFY changed)
    /// "" for nothing, "tools" while they are fetched, "convert"
    Q_PROPERTY(QString running READ running NOTIFY changed)
    /// What is converted, which of how many (from 1)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(int index READ index NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    /// [{title, state}] with "running", "done", "failed" or "stopped"
    Q_PROPERTY(QVariantList steps READ steps NOTIFY progressed)
    /// 0 to 1, or -1 when it isn't known; and of what
    Q_PROPERTY(double progress READ progress NOTIFY progressed)
    Q_PROPERTY(QString doing READ doing NOTIFY progressed)
    Q_PROPERTY(QString log READ log NOTIFY progressed)
    /// What became of what was asked for last: [{name, state, reason, adds, credit, warnings}] with state
    /// "done", "failed" or "stopped"
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    /// How long the computer's racing lines are searched for: "quick", "good" or "best"
    Q_PROPERTY(QString lines READ lines WRITE setLines NOTIFY changed)

public:
    struct Item {
        /// A folder, or an archive
        std::filesystem::path from;
        /// Its place in the archive
        std::string inside;
        bool archive = false;
        std::string kind;
        std::string file;
        QString name;
    };

    explicit Converter(QObject* parent = nullptr);
    ~Converter() override;

    /// @param bundle the import tools as shipped (none when the program has none)
    /// @param tools where they and what they run on are kept
    void setPlaces(std::optional<std::filesystem::path> bundle, std::filesystem::path tools);
    /// The folder packages go to
    void setModFolder(std::filesystem::path folder) { mods_ = std::move(folder); }

    bool available() const { return bundle_.has_value(); }
    QString tools() const { return tools_; }
    QString python() const { return python_; }
    QString toolsFolder() const;
    QString running() const { return running_; }
    QString name() const { return name_; }
    int index() const { return index_; }
    int count() const { return static_cast<int>(items_.size()); }
    QVariantList steps() const;
    double progress() const { return output_.percent() < 0.0 ? -1.0 : output_.percent() / 100.0; }
    QString doing() const { return QString::fromStdString(output_.doing()); }
    QString log() const;
    QVariantList results() const { return results_; }
    QString lines() const { return lines_; }
    void setLines(const QString& lines);

    /// Looks whether the tools are there, and else for a Python
    Q_INVOKABLE void look();
    /// Fetches the tools, 250 MB or so: only when the player agreed
    Q_INVOKABLE void fetchTools();
    Q_INVOKABLE void stop();
    /// Puts the results away
    Q_INVOKABLE void forget();

    /// Converts them, one after the other. Without the tools, nothing: `tools` says so.
    void convert(std::vector<Item> items);

signals:
    void changed();
    void progressed();
    /// A package was written into the mods folder
    void installed();

private:
    /// What tools.json says, when what it names is there and fits the tools shipped
    struct Programs {
        QString python;
        QString node;
    };
    std::optional<Programs> programs(bool anyVersion = false) const;
    void start(const QString& program, const QStringList& arguments, const QString& folder,
               std::function<void(bool)> then);
    void prepare(std::function<void(bool)> then);
    void next();
    void convertOne(const std::filesystem::path& from);
    void install();
    void finish(const QString& state, const QString& reason);
    void endProgram();
    QProcessEnvironment environment() const;
    std::filesystem::path work() const { return folder_ / "work"; }
    /// On a thread of its own, then on this one with what it gave
    void away(std::function<std::function<void()>()> work);

    std::optional<std::filesystem::path> bundle_;
    std::filesystem::path folder_;
    std::filesystem::path mods_;
    QString tools_ = "looking";
    QString python_;
    QString pythonProgram_;
    QString running_;
    QString name_;
    QString lines_ = "good";
    std::vector<Item> items_;
    int index_ = 0;
    bool stopping_ = false;
    ConverterOutput output_;
    QVariantList results_;
    std::unique_ptr<QProcess> process_;
    std::function<void(bool)> then_;
    std::jthread worker_;
    /// Whose answers haven't come yet
    int working_ = 0;
#ifdef Q_OS_WIN
    void* job_ = nullptr;
#endif
};

} // namespace lcd
