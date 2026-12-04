#include "App.h"

#include "persistence.h"
#include <fstream>
#include <filesystem>

// periodStore and settings are loaded in the initializer list; entryStore is
// default-constructed first and replaced at the end, because which entries file
// to load depends on the (possibly corrected) active period.
App::App() : periodStore(loadPeriodStore()), settings(loadSettings()) {

    // Make sure the active period actually exists. This covers first start
    // (no files yet) and a settings.json that points to a deleted period.
    if (periodStore.getById(settings.activePeriodId) == nullptr) {
        const auto& periods = periodStore.getAllPeriods();

        if (!periods.empty()) {
            // Fall back to the last (most recently added) period.
            settings.activePeriodId = periods.back().id;
        } else {
            // No periods at all: create a default one so the app always has
            // an active period and getActivePeriod() never dereferences nullptr.
            settings.activePeriodId = periodStore.addPeriod(Period{ .name = "Default", .subjects = {} });
            savePeriodStore();
        }
        saveSettings();
    }

    // Now that the active period is valid, load its entries.
    entryStore = EntryStore(loadEntryStore());
}

// Each load/save opens the file, delegates (de)serialization to the
// persistence module and closes it again. A missing file is handled by
// persistence (returns empty data), so the first start works without files.
std::vector<Entry> App::loadEntryStore() const{
    std::ifstream input(entriesPathFor(settings.activePeriodId));
    std::vector<Entry> vec = persistence::loadEntries(input);
    input.close();
    return vec;
}

void App::saveEntryStore() const {
    // Always writes the entries of the ACTIVE period, so call this before
    // switching settings.activePeriodId.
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

// ---------------------------------------------------------------------------
// Timer
//
// The timer does not tick; it only stores time points. Elapsed times are
// computed on demand from system_clock::now(), so the UI can poll them every
// frame and the values stay correct even if the app is not redrawn for a while.
// ---------------------------------------------------------------------------

bool App::startEntry() {
    if (openEntry) return false;          // only one running timer at a time
    openEntry.emplace();
    openEntry->start = std::chrono::system_clock::now();
    // Reset pause state from any previous entry.
    pauseStart.reset();
    pausedTotal = {};
    return true;
}

bool App::pauseEntry() {
    if (!openEntry || pauseStart) return false;   // not running or already paused
    pauseStart = std::chrono::system_clock::now();
    return true;
}

bool App::resumeEntry() {
    if (!openEntry || !pauseStart) return false;  // not running or not paused
    // Close the current pause and add it to the total.
    pausedTotal += std::chrono::system_clock::now() - *pauseStart;
    pauseStart.reset();
    return true;
}

bool App::isTimerPaused() const { return pauseStart.has_value(); }

std::chrono::system_clock::duration App::breakElapsed() const {
    if (!openEntry) return {};
    // Finished pauses plus the currently running pause (if any).
    auto total = pausedTotal;
    if (pauseStart) total += std::chrono::system_clock::now() - *pauseStart;
    return total;
}

std::chrono::system_clock::duration App::studyElapsed() const {
    if (!openEntry) return {};
    // Study time = wall-clock time since start minus all break time.
    // While paused this value therefore stays constant.
    return std::chrono::system_clock::now() - openEntry->start - breakElapsed();
}

bool App::endEntry(const std::string &note, const std::string &subject) {
    if (!openEntry) return false;
    // If the user ends while paused, close the pause first so pausedTotal
    // is complete (resumeEntry() is a no-op if not paused).
    resumeEntry();
    // Store durations in whole minutes (rounded down); seconds are not tracked.
    openEntry->duration      = std::chrono::floor<std::chrono::minutes>(studyElapsed());
    openEntry->breakDuration = std::chrono::floor<std::chrono::minutes>(pausedTotal);
    openEntry->note = note;
    openEntry->subject = subject;
    entryStore.addEntry(*openEntry);      // store assigns the ID
    openEntry.reset();
    pausedTotal = {};
    saveEntryStore();
    return true;
}

bool App::isTimerRunning() const{
    return openEntry.has_value();
}

// Entry modifications are written to disk right away.
void App::deleteEntry(const int id) {
    entryStore.deleteEntry(id);
    saveEntryStore();
}
void App::editEntry(const EditEntry& editEntry) {
    entryStore.editEntry(editEntry);
    saveEntryStore();
}

// ---------------------------------------------------------------------------
// Periods and subjects
// ---------------------------------------------------------------------------

void App::addPeriod(const std::string &name){
    // The period store assigns the ID; a new period starts without subjects
    // and without an entries file (created on first save).
    Period p{.name = name, .subjects = {}};
    periodStore.addPeriod(p);
    savePeriodStore();
}
void App::addSubject(const int id, const std::string &subject) {
    periodStore.addSubject(id, subject);
    savePeriodStore();
}

void App::deleteSubject(const int id,  const std::string& subject) {
    // Only removes the subject from the period's list; existing entries
    // with this subject are kept unchanged.
    periodStore.deleteSubject(id, subject);
    savePeriodStore();
}

bool App::swapActivePeriod(const int id) {
    if (id == settings.activePeriodId) return false;     // nothing to do
    if (periodStore.getById(id) == nullptr) return false; // unknown period
    // Switching while timing would attach the running entry to the wrong
    // period, so it is not allowed.
    if (openEntry) return false;

    // Order matters: save the current entries while activePeriodId still
    // points to the old period, then switch, then load the new period's file.
    saveEntryStore();

    settings.activePeriodId = id;
    saveSettings();

    entryStore = EntryStore(loadEntryStore());
    return true;
}

bool App::deletePeriod(const int id) {
    if (periodStore.getById(id) == nullptr) return false;
    // Keep at least one period so there is always an active one.
    if (periodStore.getAllPeriods().size() <= 1) return false;
    // Can't delete the period the running timer belongs to.
    if (openEntry && id == settings.activePeriodId) return false;

    // Deleting the active period: first switch to another one, preferring
    // the most recently added (search from the back).
    if (id == settings.activePeriodId) {
        const auto& periods = periodStore.getAllPeriods();
        for (auto it = periods.rbegin(); it != periods.rend(); ++it)
            if (it->id != id) { swapActivePeriod(it->id); break; }
    }

    periodStore.deletePeriod(id);
    savePeriodStore();

    // Remove the period's entries file as well. The error_code overload is
    // used so a missing file (period never had entries) is not an error.
    std::error_code ec;
    std::filesystem::remove(entriesPathFor(id), ec);
    return true;
}

[[nodiscard]] std::string App::entriesPathFor(const int id) const {
    // One file per period, e.g. "entries3.json".
    return "entries" + std::to_string(id) + ".json";
}

[[nodiscard]] const std::vector<Period>& App::getPeriods() const {
    return periodStore.getAllPeriods();
}

[[nodiscard]] int App::getActivePeriodId() const {
    return settings.activePeriodId;
}

const Period& App::getActivePeriod() const {
    // Safe to dereference: the constructor and deletePeriod() guarantee that
    // the active period always exists.
    return *periodStore.getById(settings.activePeriodId);
}

[[nodiscard]] const Period* App::getPeriodById(const int id) const {
    return periodStore.getById(id);
}