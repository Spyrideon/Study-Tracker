#ifndef STUDYTRACKER_APP_H
#define STUDYTRACKER_APP_H

#include "EntryStore.h"
#include "PeriodStore.h"
#include "Settings.h"
#include <optional>
#include "EditEntry.h"

// Central application state and the single entry point for the UI.
//
// Responsibilities:
//  - owns the stores (periods, entries of the active period) and the settings
//  - runs the study timer (start / pause / resume / end)
//  - persists every change immediately, so nothing is lost if the app is closed
//
// Data layout on disk:
//  - period.json        : all periods and their subjects
//  - settings.json      : which period is active
//  - entries<ID>.json   : entries of one period (one file per period)
// Only the entries of the ACTIVE period are kept in memory.
class App {
public:
    // Loads everything from disk and guarantees a valid active period
    // (creates a "Default" period on first start).
    App();

    // --- Persistence helpers (one load/save pair per file) ---
    [[nodiscard]] std::vector<Entry> loadEntryStore() const;
    void saveEntryStore() const;

    [[nodiscard]] std::vector<Period> loadPeriodStore() const;
    void savePeriodStore() const;

    [[nodiscard]] Settings loadSettings() const;
    void saveSettings() const;

    // Entries of the active period, newest first.
    [[nodiscard]] const std::vector<Entry>& getEntries() const;

    // --- Timer / entry lifecycle ---
    // Returns false if the action is not valid in the current state
    // (e.g. starting while already running) instead of throwing.
    bool startEntry();
    bool endEntry(const std::string &note, const std::string &subject);
    [[nodiscard]] bool isTimerRunning() const;

    // --- Editing existing entries (saved to disk immediately) ---
    void deleteEntry(int id);
    void editEntry(const EditEntry& editEntry);

    // --- Periods and subjects ---
    [[nodiscard]] const std::vector<Period>& getPeriods() const;
    [[nodiscard]] int getActivePeriodId() const;
    [[nodiscard]] const Period& getActivePeriod() const;   // always valid (see constructor)
    [[nodiscard]] const Period* getPeriodById(int) const;  // nullptr if not found
    void addPeriod(const std::string &name);
    void addSubject(int, const std::string &subject);           // (periodId, subject)
    void deleteSubject(int, const std::string&);                // (periodId, subject)
    void editSubject(int, const std::string&, const std::string&); // (periodId, old, new) - declared, not yet implemented in App.cpp
    bool swapActivePeriod(int id);
    bool deletePeriod(int id);

    // --- Pause handling for the running timer ---
    bool pauseEntry();
    bool resumeEntry();
    [[nodiscard]] bool isTimerPaused() const;
    // Live values for the UI while the timer is running (0 if not running).
    [[nodiscard]] std::chrono::system_clock::duration studyElapsed() const;
    [[nodiscard]] std::chrono::system_clock::duration breakElapsed() const;

private:
    // Declaration order matters: members are initialized in this order,
    // and the constructor needs periodStore and settings before entryStore
    // (the entry file depends on the active period).
    PeriodStore periodStore;
    Settings settings;
    EntryStore entryStore;

    // The entry currently being timed. Empty when no timer is running.
    // It only gets an ID and is stored once endEntry() is called.
    std::optional<Entry> openEntry;

    // File name of the entries file for a given period.
    [[nodiscard]] std::string entriesPathFor(int id) const;

    // Pause bookkeeping:
    //  pauseStart  - set while currently paused (moment the pause began)
    //  pausedTotal - sum of all FINISHED pauses of the current entry
    // The current pause is only added to pausedTotal on resume.
    std::optional<std::chrono::system_clock::time_point> pauseStart;
    std::chrono::system_clock::duration pausedTotal{};
};


#endif //STUDYTRACKER_APP_H