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
// Created by Michał Zmyślony on 21/09/2021.
//

#ifndef VECTOR_SLICER_PATH_H
#define VECTOR_SLICER_PATH_H

#include <vector>
#include "seed_point.h"
#include "coord.h"
#include "auxiliary/geometry.h"

using veci = std::vector<int>;
using vecd = std::vector<double>;

/// Contains the sequence of coordinates that form a single path
class Path {
    SeedPoint seed_point;
    std::vector<double> overlap;
    std::vector<coord_d> sequence_of_positions;
    std::vector<coord_d> positive_path_edge;
    std::vector<coord_d> negative_path_edge;

    bool is_reversed = false;
    /// Distance between the point and the start of the path.
    double vectorDistance(const coord_d &point) const;
    /// Shorter distance between the point and the start of the path, which reverses the path when needed.
    double tensorDistance(const coord_d &point);
public:

    explicit Path(SeedPoint seed, double print_radius, const coord_d &tangent_starting);

    Path(const Path& forward_path, const Path& backward_path);

    void addPoint(const coord_d &positions, double segment_overlap, const coord_d &positive_edge, const coord_d &negative_edge);

    void addPoint(const coord_d &positions, const coord_d &positive_edge, const coord_d &negative_edge);

    const std::vector<coord_d> & getPositivePathEdge() const;

    const std::vector<coord_d> & getNegativePathEdge() const;

    [[nodiscard]] coord_d first() const ;

    [[nodiscard]] coord_d last() const ;

    [[nodiscard]] unsigned int size() const;

    [[nodiscard]] coord_d secondToLast() const;

    [[nodiscard]] coord_d second() const;

    double getLength();

    const SeedPoint &getSeedPoint() const;

    /// Vector or tensor distance
    double distance(const coord_d &point, bool is_vector_filled);

    /// Last point taking into account the directionality
    [[nodiscard]] coord_d endPoint() const;

    /// Returns sequence of positions in forward or backward order depending on isReversed
    std::vector<coord_d> getPositionSequence() const;

    std::vector<coord> getCoordinateSequence() const;

    /// Position at index in the order of getPositionSequence(), i.e. taking into the account if path is reversed,
    /// without copying the sequence.
    coord_d orderedPosition(unsigned int index) const;

    /// Return position at index
    coord_d position(unsigned int index) const;

    std::vector<double> getOverlap() const;

    /// Returns the local print diameter (distance between the two path edges) at every point, in the same order as
    /// getCoordinateSequence(), i.e. taking into the account if path is reversed.
    std::vector<double> getWidthSequence() const;

    void setOverlap(const std::vector<double> &overlap);

    bool isReversed() const;

    std::vector<coord> findPointsToFill(int i, bool is_position_filled) const;

    std::vector<coord> findPointsToFill(bool is_position_filled) const;

    /// Calls action(coord) for every point of segment i, without building a vector of the points.
    template<typename Action>
    void forEachPointToFill(int i, bool is_position_filled, Action &&action) const {
        forEachPointInRegion(prepareFillRegion(positive_path_edge[i - 1], negative_path_edge[i - 1],
                                               negative_path_edge[i], positive_path_edge[i], is_position_filled),
                             std::forward<Action>(action));
    }

    /// Calls action(coord) for the points of segment i near its edges, and span_action(x, y_begin, y_end) for the runs
    /// of points that are certainly inside it, in the same order as forEachPointToFill(i, is_position_filled, action).
    template<typename Action, typename SpanAction>
    void forEachPointToFill(int i, bool is_position_filled, Action &&action, SpanAction &&span_action) const {
        forEachPointInRegion(prepareFillRegion(positive_path_edge[i - 1], negative_path_edge[i - 1],
                                               negative_path_edge[i], positive_path_edge[i], is_position_filled),
                             std::forward<Action>(action), std::forward<SpanAction>(span_action));
    }

    /// Calls action(coord) for every point of the last segment.
    template<typename Action>
    void forEachPointToFill(bool is_position_filled, Action &&action) const {
        forEachPointToFill(static_cast<int>(size()) - 1, is_position_filled, std::forward<Action>(action));
    }

    bool isMovedLessThan(double distance, int step_count) const;
};


#endif //VECTOR_SLICER_PATH_H
