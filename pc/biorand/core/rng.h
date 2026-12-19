// The generator's random numbers are the route finder's (routing/rng.h): one implementation, integer only, a stream
// per decision named by its stable name (plan §3.1-3.2). Its golden values are checked by ctest biorand_routing.
#pragma once

#include "../routing/rng.h"

namespace brn
{
    using biorand::routing::HashName;
    using biorand::routing::Mix64;
    using biorand::routing::Priority;
    using biorand::routing::Rng;
    using biorand::routing::ExpRace;
    using biorand::routing::ExpRaceKey;
    using biorand::routing::ExpRaceLess;
}
