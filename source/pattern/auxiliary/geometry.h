// Copyright (c) 2021-2025, Michał Zmyślony, mlz22@cam.ac.uk.
//
// Please cite following publication if you use any part of this code in work you publish or distribute:
// [1] Michał Zmyślony M., Klaudia Dradrach, John S. Biggins,
//    Slicing vector fields into tool paths for additive manufacturing of nematic elastomers,
//    Additive Manufacturing, Volume 97, 2025, 104604, ISSN 2214-8604, https://doi.org/10.1016/j.addma.2024.104604.
//
// This file is part of Vector Slicer.
//
// Vector Slicer is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
// License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
// later version.
//
// Vector Slicer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
// implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General
// Public License for more details.
//
// You should have received a copy of the GNU General Public License along with Vector Slicer.
// If not, see <https://www.gnu.org/licenses/>.

//
// Created by Michał Zmyślony on 27/09/2021.
//

#ifndef VECTOR_SLICER_GEOMETRY_H
#define VECTOR_SLICER_GEOMETRY_H

#include <utility>
#include <vector>
#include <cstdint>
#include <cmath>
#include <algorithm>

#include "../coord.h"
#include "vector_operations.h"

using vecd = std::vector<double>;
using veci = std::vector<int>;

std::vector<coord> findPointsToFill(coord_d corner_first, coord_d corner_second, coord_d corner_third,
                                   coord_d corner_fourth, bool is_exclusive);

/// Quadrilateral whose integer points are to be visited. The corners are already corrected for flipped edges and
/// the bounding box is that of the original corners.
struct FillRegion {
    coord_d corners[4];
    int x_min = 0;
    int x_max = 0;
    int y_min = 0;
    int y_max = 0;
    bool is_exclusive = false;
};

/// Corrects the corners of the quadrilateral and finds its bounding box.
FillRegion prepareFillRegion(coord_d corner_first, coord_d corner_second, coord_d corner_third,
                             coord_d corner_fourth, bool is_exclusive);

namespace geometry_detail {
/// Smallest integer not below value, for values that fit in an int (the caller clamps them). Exact, and cheaper than
/// std::ceil on targets without SSE4.1: the truncation toward zero is corrected upwards for positive fractions.
inline int ceilToInt(double value) {
    const int truncated = static_cast<int>(value);
    return truncated + (static_cast<double>(truncated) < value);
}

/// Largest integer not above value, for values that fit in an int (the caller clamps them).
inline int floorToInt(double value) {
    const int truncated = static_cast<int>(value);
    return truncated - (static_cast<double>(truncated) > value);
}

/// Same arithmetic as isLeftOfEdge(coord, coord_d, coord_d, bool), but inlined with an explicit threshold.
inline bool isLeftOfEdge(int x, int y, const coord_d &first, const coord_d &second, double threshold) {
    return (second.x - first.x) * (y - first.y) - (second.y - first.y) * (x - first.x) > threshold;
}
}

/// Calls action(coord) for every integer point of the region, in the order of increasing x and then increasing y.
/// For each column the half-plane conditions give a range of y that is certainly inside (accepted without testing),
/// and a wider range that may be inside (tested exactly). Everything outside the wider range is certainly outside.
/// The certainly inside range of a column is passed as a whole to span_action(x, y_begin, y_end) (inclusive, never
/// empty), so that it can be processed without handling every point separately; the visiting order is unchanged.
template<typename Action, typename SpanAction>
void forEachPointInRegion(const FillRegion &region, Action &&action, SpanAction &&span_action) {
    using geometry_detail::isLeftOfEdge;
    using geometry_detail::ceilToInt;
    using geometry_detail::floorToInt;
    const coord_d *corners = region.corners;
    const double first_threshold = region.is_exclusive ? 0 : -1e-6;
    const double thresholds[4] = {first_threshold, -1e-6, -1e-6, -1e-6};
    constexpr double guard = 1e-3;

    // Every edge bounds y linearly in x, y = offset + slope * x. The offsets and slopes are found once per region
    // rather than once per column, which replaces two divisions per edge and column by a multiplication. The bounds
    // only decide which points are tested exactly and which are certainly inside or outside; they include a safety
    // margin (guard) far larger than the rounding differences this rearrangement introduces, so the points visited
    // are the same.
    double low_offsets[4], low_slopes[4], high_offsets[4], high_slopes[4];
    double inside_low_offsets[4], inside_low_slopes[4], inside_high_offsets[4], inside_high_slopes[4];
    int low_count = 0, high_count = 0, inside_low_count = 0, inside_high_count = 0;
    bool is_interior_known = true;
    for (int edge = 0; edge < 4; edge++) {
        const coord_d &start = corners[edge];
        const coord_d &end = corners[(edge + 1) % 4];
        const double edge_x = end.x - start.x;
        const double edge_y = end.y - start.y;
        if (std::fabs(edge_x) < 1e-9) {
            is_interior_known = false;
            continue;
        }
        const double slope = edge_y / edge_x;
        const double offset = start.y - slope * start.x;
        // Loosest possible boundary (threshold -1e-6), widened by a safety margin.
        const double loose_offset = offset - 1e-6 / edge_x;
        const double margin = guard + 1e-6 / std::fabs(edge_x);
        if (edge_x > 0) {
            low_offsets[low_count] = loose_offset - margin;
            low_slopes[low_count++] = slope;
        } else {
            high_offsets[high_count] = loose_offset + margin;
            high_slopes[high_count++] = slope;
        }

        // Strict boundary for this edge's actual threshold; only trusted for edges that are not nearly vertical,
        // so that the guard distance corresponds to a cross product far above rounding error.
        if (std::fabs(edge_x) < guard) {
            is_interior_known = false;
            continue;
        }
        const double strict_offset = offset + thresholds[edge] / edge_x;
        if (edge_x > 0) {
            inside_low_offsets[inside_low_count] = strict_offset + guard;
            inside_low_slopes[inside_low_count++] = slope;
        } else {
            inside_high_offsets[inside_high_count] = strict_offset - guard;
            inside_high_slopes[inside_high_count++] = slope;
        }
    }

    for (int x = region.x_min; x <= region.x_max; x++) {
        double y_low = region.y_min;
        double y_high = region.y_max;
        double y_inside_low = region.y_min;
        double y_inside_high = region.y_max;
        for (int k = 0; k < low_count; k++) { y_low = std::max(y_low, low_offsets[k] + low_slopes[k] * x); }
        for (int k = 0; k < high_count; k++) { y_high = std::min(y_high, high_offsets[k] + high_slopes[k] * x); }
        for (int k = 0; k < inside_low_count; k++) {
            y_inside_low = std::max(y_inside_low, inside_low_offsets[k] + inside_low_slopes[k] * x);
        }
        for (int k = 0; k < inside_high_count; k++) {
            y_inside_high = std::min(y_inside_high, inside_high_offsets[k] + inside_high_slopes[k] * x);
        }

        // The bounds are clamped to one row beyond the bounding box before rounding, so that they fit in an int even
        // for nearly vertical edges. Clamping does not change any range, as the bounding box already limits them.
        const double row_below = region.y_min - 1;
        const double row_above = region.y_max + 1;
        const int y_start = ceilToInt(std::min(y_low, row_above));
        const int y_end = floorToInt(std::max(y_high, row_below));
        int inside_start = y_end + 1;
        int inside_end = y_end;
        if (is_interior_known) {
            inside_start = std::max(y_start, ceilToInt(std::min(y_inside_low, row_above)));
            inside_end = std::min(y_end, floorToInt(std::max(y_inside_high, row_below)));
            if (inside_start > inside_end) {
                inside_start = y_end + 1;
                inside_end = y_end;
            }
        }

        auto is_inside = [&](int y) {
            return isLeftOfEdge(x, y, corners[0], corners[1], thresholds[0]) &&
                   isLeftOfEdge(x, y, corners[1], corners[2], thresholds[1]) &&
                   isLeftOfEdge(x, y, corners[2], corners[3], thresholds[2]) &&
                   isLeftOfEdge(x, y, corners[3], corners[0], thresholds[3]);
        };
        for (int y = y_start; y < inside_start; y++) {
            if (is_inside(y)) { action(coord(x, y)); }
        }
        if (inside_start <= inside_end) {
            span_action(x, inside_start, inside_end);
        }
        for (int y = inside_end + 1; y <= y_end; y++) {
            if (is_inside(y)) { action(coord(x, y)); }
        }
    }
}

/// Calls action(coord) for every integer point of the region, in the order of increasing x and then increasing y.
template<typename Action>
void forEachPointInRegion(const FillRegion &region, Action &&action) {
    forEachPointInRegion(region, action, [&](int x, int y_begin, int y_end) {
        for (int y = y_begin; y <= y_end; y++) {
            action(coord(x, y));
        }
    });
}

/// Calls action(coord) for every integer point of the half circle of the given radius around centre_position that
/// lies on the side of the line through corner_one and corner_two towards which the path moves (the line is exclusive
/// if is_exclusive is set), in the order of increasing x and then increasing y. Equivalent to going through the
/// vector returned by findHalfCircleEdges, without allocating it.
template<typename Action>
void forEachPointInHalfCircle(const coord_d &centre_position, coord_d corner_one, coord_d corner_two, double radius,
                              bool is_exclusive, const coord_d &last_move_direction, Action &&action) {
    // Corners are ordered so that the point one move ahead lies on the inner side of the line.
    const coord_d ahead = centre_position + last_move_direction;
    const double ahead_cross = (corner_two.x - corner_one.x) * (ahead.y - corner_one.y) -
                               (corner_two.y - corner_one.y) * (ahead.x - corner_one.x);
    if (!(ahead_cross > -1e-6)) { std::swap(corner_one, corner_two); }

    const int range = static_cast<int>(radius) + 1;
    const coord centre(centre_position);
    const double radius_squared = radius * radius;
    const double threshold = is_exclusive ? 0 : -1e-6;
    for (int x_displacement = -range; x_displacement <= range; x_displacement++) {
        for (int y_displacement = -range; y_displacement <= range; y_displacement++) {
            // The cheap integer test goes first, the decision is the same as testing the line first.
            if (x_displacement * x_displacement + y_displacement * y_displacement > radius_squared) { continue; }
            const int x = centre.x + x_displacement;
            const int y = centre.y + y_displacement;
            if (geometry_detail::isLeftOfEdge(x, y, corner_one, corner_two, threshold)) {
                action(coord(x, y));
            }
        }
    }
}

coord_d normalisedResultant(const coord_d &primary_vector, const coord_d &secondary_vector);

std::vector<coord> findPointsInDisk(double radius);

bool isLeftOfEdge(const coord &point, const coord_d &edge_point_first, const coord_d &edge_point_second, bool is_exclusive);

bool isLeftOfEdge(const coord_d &point, const vecd &edge_point_first, const vecd &edge_point_second, bool is_exclusive);

std::vector<coord>
findHalfCircleCentres(const coord &last_point, const coord &previous_point, double radius, bool is_last_point_filled,
                      const coord_d &last_director);

/// Finds coordinates in half-circle based on position of the centre-point and two edges of previous path segment.
std::vector<coord>
findHalfCircleEdges(const coord_d &centre_position, coord_d corner_one, coord_d corner_two, double radius,
                    bool is_last_point_filled, const coord_d &last_move_direction);

std::vector<coord> generateLineDisplacements(const coord_d &tangent, double radius);

#endif //VECTOR_SLICER_GEOMETRY_H
