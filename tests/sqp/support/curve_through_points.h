// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// curve_through_points.h -- a row of one variable by its value and slope at chosen points. For
// tests that need a solve to take a given path: a model with several ways on, or a long way, leaves
// the choice to rounding and with it to the linear algebra library.

#include <initializer_list>

namespace hven::test_support {

struct CurvePoint {
    double x, value, slope;
    double curvature = 0.0;
};

/// A function of one variable at a point, with its first two derivatives.
struct CurveValue {
    double value, slope, curvature;
};

/// The twice continuously differentiable curve through `points` (ascending in x, at least one):
/// of degree five between two of them, of degree two beyond the outer ones. At a point without
/// curvature an iterate has a linear subproblem, whatever the multipliers are. A point where a
/// solve is to end needs one: a value that is flat to the second order is least on one side at
/// most, and a rounding error of the iterate decides what is found there.
inline CurveValue curve_through(std::initializer_list<CurvePoint> points, double x) {
    const CurvePoint *b = points.begin();
    while (b != points.end() && b->x <= x) {
        ++b;
    }
    if (b == points.begin() || b == points.end()) {
        const CurvePoint &end = b == points.begin() ? *b : *(b - 1);
        const double d = x - end.x;
        return {end.value + d * (end.slope + 0.5 * d * end.curvature),
                end.slope + d * end.curvature, end.curvature};
    }
    const CurvePoint &a = *(b - 1);
    const double h = b->x - a.x;
    const double t = (x - a.x) / h;
    const double u = 1.0 - t;
    const double rise = (b->value - a.value) / h;
    const double ka = 0.5 * h * a.curvature;
    const double kb = 0.5 * h * b->curvature;
    return {a.value + h * (rise * t * t * t * (10.0 + t * (6.0 * t - 15.0)) +
                           a.slope * t * (1.0 + t * t * (t * (8.0 - 3.0 * t) - 6.0)) +
                           b->slope * t * t * t * (t * (7.0 - 3.0 * t) - 4.0) +
                           ka * t * t * u * u * u + kb * t * t * t * u * u),
            rise * 30.0 * t * t * u * u + a.slope * (1.0 + t * t * (t * (32.0 - 15.0 * t) - 18.0)) +
                b->slope * t * t * (t * (28.0 - 15.0 * t) - 12.0) +
                ka * t * u * u * (2.0 - 5.0 * t) + kb * t * t * u * (3.0 - 5.0 * t),
            (rise * 60.0 * t * u * (1.0 - 2.0 * t) + a.slope * t * (t * (96.0 - 60.0 * t) - 36.0) +
             b->slope * t * (t * (84.0 - 60.0 * t) - 24.0) +
             ka * (2.0 + t * (t * (36.0 - 20.0 * t) - 18.0)) +
             kb * t * (6.0 + t * (20.0 * t - 24.0))) /
                h};
}

} // namespace hven::test_support
