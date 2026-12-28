#include "pmcs_query.h"

using pmcs::VisibilityQuery;

// The same 640x360 visibility pass at each internal resolution.
static_assert(VisibilityQuery{0, 1, 1}.guest_samples(640 * 360) == 230400);
static_assert(VisibilityQuery{0, 1.5f, 1.5f}.guest_samples(960 * 540) == 230400);
static_assert(VisibilityQuery{0, 2, 2}.guest_samples(1280 * 720) == 230400);
static_assert(VisibilityQuery{0, 3, 3}.guest_samples(1920 * 1080) == 230400);

// Partial coverage, different axis scales and non-precise visibility results.
static_assert(VisibilityQuery{0, 3, 3}.guest_samples(1424227) == 158247);
static_assert(VisibilityQuery{0, 2, 1.5f}.guest_samples(17) == 6);
static_assert(VisibilityQuery{0, 3, 3}.guest_samples(0) == 0);
static_assert(VisibilityQuery{0, 3, 3}.guest_samples(1) == 1);

int main() {}
