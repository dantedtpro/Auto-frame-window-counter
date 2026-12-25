#pragma once
#include <gdr/gdr.hpp>

namespace afw {
struct GdrReplay : gdr::Replay<GdrReplay, gdr::Input<>> {
    GdrReplay() : Replay("Auto Frame Window", 1) {}
};
}
