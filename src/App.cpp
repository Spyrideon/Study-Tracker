#include "App.h"

#include "persistence.h"
#include <fstream>
#include <filesystem>

App::App() : periodStore(loadPeriodStore()), settings(loadSettings()) {

    if (periodStore.getById(settings.activePeriodId) == nullptr) {
        const auto& periods = periodStore.getAllPeriods();

        if (!periods.empty()) {
            settings.activePeriodId = periods.back().id;
        } else {
            settings.activePeriodId = periodStore.addPeriod(Period{ .name = "Default", .subjects = {} });
            savePeriodStore();
        }
        saveSettings();
    }

    entryStore = EntryStore(loadEntryStore());
}

std::vector<Entry> App::loadEntryStore() const{
    std::ifstream input(entriesPathFor(settings.activePeriodId));
    std::vector<Entry> vec = persistence::loadEntries(input);
    input.close();
    return vec;
}

void App::saveEntryStore() const {
    std::ofstream output(entriesPathFor(settings.activePeriodId));
    persistence::saveEntries(entryStore.getAllEntries(), output);
    output.close();
}

[[nodiscard]] std::vector<Period> App::loadPeriodStore() const {
    std::ifstream input("period.json");
    std::vector<Period> vec = persistence::loadPeriods(input);
    input.close();
    return vec;
}
void App::savePeriodStore() const {
    std::ofstream output("period.json");
    persistence::savePeriods(periodStore.getAllPeriods(), output);
    output.close();
}

[[nodiscard]] Settings App::loadSettings() const{
    std::ifstream input("settings.json");
    Settings sett = persistence::loadSettings(input);
    input.close();
    return sett;
}

void App::saveSettings() const {
    std::ofstream output("settings.json");
    persistence::saveSettings(settings, output);
    output.close();
}

const std::vector<Entry>& App::getEntries() const{
    return entryStore.getAllEntries();
}

bool App::startEntry() {
    if (openEntry) return false;
    openEntry.emplace();
    openEntry->start = std::chrono::system_clock::now();
    pauseStart.reset();
    pausedTotal = {};
    return true;
}

bool App::pauseEntry() {
    if (!openEntry || pauseStart) return false;
    pauseStart = std::chrono::system_clock::now();
    return true;
}

bool App::resumeEntry() {
    if (!openEntry || !pauseStart) return false;
    pausedTotal += std::chrono::system_clock::now() - *pauseStart;
    pauseStart.reset();
    return true;
}

bool App::isTimerPaused() const { return pauseStart.has_value(); }

std::chrono::system_clock::duration App::breakElapsed() const {
    if (!openEntry) return {};
    auto total = pausedTotal;
    if (pauseStart) total += std::chrono::system_clock::now() - *pauseStart;
    return total;
}

std::chrono::system_clock::duration App::studyElapsed() const {
    if (!openEntry) return {};
    return std::chrono::system_clock::now() - openEntry->start - breakElapsed();
}

bool App::endEntry(const std::string &note, const std::string &subject) {
    if (!openEntry) return false;
    resumeEntry();
    openEntry->duration      = std::chrono::floor<std::chrono::minutes>(studyElapsed());
    openEntry->breakDuration = std::chrono::floor<std::chrono::minutes>(pausedTotal);
    openEntry->note = note;
    openEntry->subject = subject;
    entryStore.addEntry(*openEntry);
    openEntry.reset();
    pausedTotal = {};
    saveEntryStore();
    return true;
}

bool App::isTimerRunning() const{
    return openEntry.has_value();
}

void App::deleteEntry(const int id) {
    entryStore.deleteEntry(id);
    saveEntryStore();
}
void App::editEntry(const EditEntry& editEntry) {
    entryStore.editEntry(editEntry);
    saveEntryStore();
}

void App::addPeriod(const std::string &name){
    Period p{.name = name, .subjects = {}};
    periodStore.addPeriod(p);
    savePeriodStore();
}
void App::addSubject(const int id, const std::string &subject) {
    periodStore.addSubject(id, subject);
    savePeriodStore();
}

void App::deleteSubject(const int id,  const std::string& subject) {
    periodStore.deleteSubject(id, subject);
    savePeriodStore();
}

bool App::swapActivePeriod(const int id) {
    if (id == settings.activePeriodId) return false;
    if (periodStore.getById(id) == nullptr) return false;
    if (openEntry) return false;

    saveEntryStore();

    settings.activePeriodId = id;
    saveSettings();

    entryStore = EntryStore(loadEntryStore());
    return true;
}

bool App::deletePeriod(const int id) {
    if (periodStore.getById(id) == nullptr) return false;
    if (periodStore.getAllPeriods().size() <= 1) return false;
    if (openEntry && id == settings.activePeriodId) return false;

    if (id == settings.activePeriodId) {
        const auto& periods = periodStore.getAllPeriods();
        for (auto it = periods.rbegin(); it != periods.rend(); ++it)
            if (it->id != id) { swapActivePeriod(it->id); break; }
    }

    periodStore.deletePeriod(id);
    savePeriodStore();

    std::error_code ec;
    std::filesystem::remove(entriesPathFor(id), ec);
    return true;
}

[[nodiscard]] std::string App::entriesPathFor(const int id) const {
    return "entries" + std::to_string(id) + ".json";
}

[[nodiscard]] const std::vector<Period>& App::getPeriods() const {
    return periodStore.getAllPeriods();
}

[[nodiscard]] int App::getActivePeriodId() const {
    return settings.activePeriodId;
}

const Period& App::getActivePeriod() const {
    return *periodStore.getById(settings.activePeriodId);
}

[[nodiscard]] const Period* App::getPeriodById(const int id) const {
    return periodStore.getById(id);
}