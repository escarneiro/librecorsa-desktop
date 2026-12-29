#pragma once

#include <string>
#include <vector>

namespace lcd {

/// What the converter says as it works, a line at a time (docs/importing-mods.md, "What the converter
/// prints"; the web's launcher/jobs.go `converterLines`): its steps, the running one's progress, its warnings
/// and its last word
class ConverterOutput {
public:
    enum class Step { Running, Done, Failed, Stopped };
    struct Named {
        std::string title;
        Step state = Step::Running;
    };

    /// Output as it comes, lines cut anywhere
    void add(const std::string& piece);
    /// The program is done: the last line, and how the running step ended
    void end(Step how);

    const std::vector<Named>& steps() const { return steps_; }
    /// Of the running step, 0 to 100; -1 while it says none
    double percent() const { return percent_; }
    const std::string& doing() const { return doing_; }
    const std::vector<std::string>& warnings() const { return warnings_; }
    /// Why it failed, in its own words; "" when it didn't say
    std::string reason() const;
    /// Its last lines
    const std::vector<std::string>& log() const { return log_; }

private:
    void line(std::string text);

    std::string open_;
    std::vector<Named> steps_;
    double percent_ = -1.0;
    std::string doing_;
    std::vector<std::string> warnings_;
    std::string failed_;
    std::vector<std::string> log_;
};

} // namespace lcd
