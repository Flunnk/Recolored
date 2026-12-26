// Opt-in CNFE01 diagnostics. Keep the SDK Surface layout unchanged.
#pragma once
namespace gfxvk {
struct Surface;
namespace state_trace {
#ifdef PMCS_CNFE01
void inventory(bool saving);
extern const bool enabled;
void record_first_use(Surface* s,const char* operation,bool reads);
// Keep the disabled path out of the surface lock and trace table.
inline void first_use(Surface* s,const char* operation,bool reads) {
    if (enabled) record_first_use(s,operation,reads);
}
#else
inline void inventory(bool) {}
inline void first_use(Surface*,const char*,bool) {}
#endif
}
}
