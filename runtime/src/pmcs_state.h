// CNFE01 full states. The game thread handles guest state while workers are parked.
#pragma once
#include "savestate.h"
#include <atomic>
#include <functional>

namespace pmcs::state {
void discover_slots();
void finish_writes();
using Commit = std::function<void()>;
inline std::atomic<unsigned> generation{};
inline std::atomic<bool> movie{};
inline std::atomic<bool> titleBootstrap{};
// A failed transition leaves a temporary world active until retry or restart.
inline std::atomic<bool> titleFailed{};
bool field_ready();
bool shop_active();
bool thing_active();
bool event_active();
bool files_idle(std::string& why);
Commit prepare_files(ss::Reader saved,bool identical);
void reset_controls();
void reset_things();
void reset_shop();
void save_units(ss::Writer&);
Commit prepare_units(ss::Reader);
void save_events(ss::Writer&);
Commit prepare_events(ss::Reader);
// Called on the renderer lane after DrawDone.
bool finish_queries();
void reset_presentation();
}
