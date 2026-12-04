#include "../timeline.hpp"
#include <cassert>

int main() {
    Project p;
    p.v = {{10, 14, 2, 1}};     // Four source seconds occupy two timeline seconds.
    p.a = {{0.5, 20, 23}};      // A1 leaves a gap at the start and a tail after V1.
    assert(p.vend() == 2 && p.end() == 3.5);
    assert(p.audioAt(0.25) == -1 && p.videoAt(2.5) == -1);
    p.locate(1);
    assert(p.split(true));
    assert(p.v.size() == 2 && p.a.size() == 2);
    assert(p.v[0].out == 12 && p.v[1].in == 12);
    assert(p.a[0].out == 20.5 && p.a[1].in == 20.5);
    assert(!p.split(true));     // Clicking an existing boundary creates no empty clip.
    p.audioLane = true;
    p.locate(2.5);
    assert(p.split(false));
    assert(p.v.size() == 2 && p.a.size() == 3 && p.end() == 3.5);
    p.locate(100);
    assert(p.time == p.end());
}
