#include "../../runtime/ps4/frame_rate_ps4.h"
#include <cassert>
#include <cmath>

static void Equal(double actual, double expected)
{
    assert(std::abs(actual - expected) < 0.000001);
}

int main()
{
    ps4perf::Rate rate;
    assert(!rate.Sample(0, 100));
    assert(!rate.Sample(999999, 159));
    assert(rate.Sample(1000000, 160));
    Equal(rate.fps, 60);
    Equal(rate.average, 60);
    Equal(rate.minimum, 60);
    Equal(rate.maximum, 60);
    assert(rate.Sample(3000000, 220));
    Equal(rate.fps, 30);
    Equal(rate.average, 40); // elapsed-time weighted, not mean of samples
    Equal(rate.minimum, 30);
    Equal(rate.maximum, 60);
    assert(rate.Sample(4000000, 220));
    Equal(rate.fps, 0);
    Equal(rate.minimum, 0);
    Equal(rate.average, 30);
    assert(!rate.Sample(5000000, 0)); // renderer count reset
    assert(!rate.measured);
    assert(rate.Sample(6000000, 60));
    Equal(rate.fps, 60);
    assert(!rate.Sample(100, 60)); // clock reset
    assert(!rate.measured);
    assert(!rate.Sample(100, 60)); // no division by zero
    assert(rate.Sample(1000100, 60));
    Equal(rate.fps, 0);
    Equal(rate.maximum, 0);
}
