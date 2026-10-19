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
// Created by Michał Zmyślony on 17/09/2021.
//
#ifndef VECTOR_SLICER_DESIRED_PATTERN_H
#define VECTOR_SLICER_DESIRED_PATTERN_H

#define _USE_MATH_DEFINES

#include <cmath>
#include <math.h>
#include <string>
#include <vector>
#include <set>
#include <algorithm>
#include "simulation/filling_method_config.h"
#include "auxiliary/line_thinning.h"

#define SORT_NEAREST_NEIGHBOUR 0
#define SORT_SEED_LINE 1
//#define SORT_TRAVELLING_SALESMAN 2

#define SPLAY_LINE_CENTRES 0
#define SPLAY_LINE_BOUNDARIES 1

using vecd = std::vector<double>;

/// \brief Contains the information about the desired vector field such as its shape and local preferred direction, together
/// with the information about its continuous edges
class DesiredPattern {
    std::array<int, 2> dimensions = {0, 0};
    /// Each element is one continuous edge of the pattern
    std::vector<std::vector<coord>> perimeter_list;
    std::vector<std::vector<uint8_t>> shape_matrix;
    /// Shape stored flat, with cell (x, y) at x * dimensions[1] + y. Built once the margins are adjusted, and used in
    /// the innermost loops; the table above is kept for setting up the pattern.
    std::vector<uint8_t> shape_flat;
    std::vector<std::vector<coord_d>> splay_vector_array;
    std::vector<std::vector<double>> x_field_preferred;
    std::vector<std::vector<double>> y_field_preferred;
    /// Preferred director stored flat with x and y interleaved: {x, y} of cell (i, j) lives at
    /// 2 * (i * dimensions[1] + j), the same layout as the filled director field. Built once the margins are adjusted,
    /// and used in the innermost loops instead of the tables above.
    std::vector<double> director_flat;
    std::vector<std::vector<double>> splay_array;
    /// Optional local scale 1 / local_density of every pixel. Print radius, collision radius and seed spacing are
    /// multiplied by it. Stored as a table while the margins are adjusted, and flat afterwards.
    std::vector<std::vector<float>> local_scale_table;
    std::vector<float> local_scale_flat;
    bool is_local_path_density_provided = false;
    double maximal_local_scale = 1.0;
    /// Optional weight of every pixel in the quantification of the disagreement. Stored as a table (with a mask of the
    /// pixels that were read from the file) while the margins are adjusted, and flat afterwards.
    std::vector<std::vector<float>> local_disagreement_density_table;
    std::vector<std::vector<uint8_t>> local_disagreement_density_assigned;
    std::vector<float> local_disagreement_density_flat;
    bool is_local_disagreement_density_provided = false;
    std::vector<std::vector<coord>> splay_sorted_empty_spots;
    std::vector<std::vector<coord>> lines_of_minimal_density;

    bool is_vector_filled = false;
    bool is_vector_sorted = false;
    bool is_splay_provided = false;
    bool is_splay_filling_enabled = false;
    bool is_pattern_updated = false;
    int threads = 1;
    int sorting_method = SORT_NEAREST_NEIGHBOUR;
    double minimal_line_length = 0;
    bool is_points_removed = true;

    /// Behaviour at discontinuities: 0 - ignoring, 1 - sticking, 2 - terminating.
    int discontinuity_behaviour = DISCONTINUITY_STICK;

    /// Maximal angle for the director to be counted as discontinuous.
    double discontinuity_threshold_cos = 0;

    int splay_line_behaviour = SPLAY_LINE_CENTRES;

    /// Splay seeding: Initialised as original shape matrix and 1's are replaced with 0's once they are considered by the algorithm.
    std::vector<std::vector<uint8_t>> is_coordinate_used;
    /// Splay seeding: 2D matrix initialised with 0's, which are replaced with 1's if used in the current integral curve.
    std::vector<std::vector<uint8_t>> is_coordinate_in_curve;
    /// Splay seeding: List of coordinates within the current integral curve.
    coord_vector integral_curve_coords;
    /// Splay seeding: List of all initial coords in the shape.
    coord_vector coord_in_shape;

    [[nodiscard]] std::vector<std::vector<coord>> binBySplay(unsigned int bins);


    coord_set findPointsOfZeroSplay(const coord &starting_coordinate);

    void adjustMargins();


    [[nodiscard]] coord_d getMove(const coord_d &position, const coord_d &displacement) const;

    void updateIntegralCurve(const coord &starting_coordinate);

    void updateIntegralCurveInDirection(coord current_coord, coord_d current_position,
                                        coord_d current_travel_direction);

    coord_d getMove(const coord &position, const coord_d &displacement) const;

    coord_d getSplayVector(const coord &coordinate);

    std::vector<double> directedSplayMagnitude(const coord_vector &integral_curve);

    void initialiseSplaySeeding();

    bool isCoordinateViable(const coord &coordinate);

    bool isBoundary(const coord &coordinate);

    double getDirectorY(short x, short y) const;

    double getDirectorX(short x, short y) const;

public:

    DesiredPattern();

    DesiredPattern(const std::string &shape_filename, const std::string &x_field_filename,
                   const std::string &y_field_filename, bool is_splay_filling_enabled, int threads,
                   const FillingMethodConfig &filling);

    DesiredPattern(const std::string &shape_filename, const std::string &theta_field_filename,
                   bool is_splay_filling_enabled, int threads, const FillingMethodConfig &filling);

    DesiredPattern(std::vector<std::vector<uint8_t>> shape_field, std::vector<std::vector<double>> x_field,
                   std::vector<std::vector<double>> y_field,
                   bool is_splay_filling_enabled, int threads, const FillingMethodConfig &filling);

    [[nodiscard]] const std::vector<std::vector<uint8_t>> &getShapeMatrix() const;

    [[nodiscard]] const std::vector<vecd> &getXFieldPreferred() const;

    [[nodiscard]] const std::vector<vecd> &getYFieldPreferred() const;

    [[nodiscard]] const std::array<int, 2> getDimensions() const;

    [[nodiscard]] const std::vector<std::vector<coord>> &getSplaySortedEmptySpots() const;

    [[nodiscard]] const std::vector<std::vector<coord>> &getPerimeterList() const;

    [[nodiscard]] double getSplay(const coord &point) const;

    [[nodiscard]] bool isVectorFilled() const;

    [[nodiscard]] bool isVectorSorted() const;

    [[nodiscard]] coord_d getDirector(const coord &positions) const;

    [[nodiscard]] coord_d getDirector(const coord_d &positions) const;

    [[nodiscard]] bool isInShape(const coord &position) const;

    [[nodiscard]] bool isSplayProvided() const;

    void setSplayVector(const std::string &path);

    /// Reads the optional local path density field (same size as the shape matrix, density limited to at most 2).
    /// Path density is the number of paths per unit length transverse to the director. Must be called before
    /// updateProperties(), which crops the margins.
    void setLocalPathDensity(const std::string &path);

    /// Reads the optional local disagreement density field (same size as the shape matrix, non-negative). It is the
    /// weight of every pixel in the quantification of the disagreement, independent of the path density. Must be
    /// called before updateProperties(), which crops the margins.
    void setLocalDisagreementDensity(const std::string &path);

    [[nodiscard]] bool isLocalDisagreementDensityProvided() const { return is_local_disagreement_density_provided; }

    /// Local disagreement density of every pixel, stored flat with cell (x, y) at x * dimensions[1] + y. Empty if no
    /// local disagreement density is provided, in which case every pixel has weight 1.
    [[nodiscard]] const std::vector<float> &getLocalDisagreementDensityTable() const {
        return local_disagreement_density_flat;
    }

    [[nodiscard]] bool isLocalPathDensityProvided() const;

    /// Largest local scale (smallest density) in the shape, 1 if no local density is provided.
    [[nodiscard]] double getMaximalLocalScale() const;

    /// Local scale 1 / density at the pixel, 1 if no local density is provided.
    [[nodiscard]] double getLocalScale(const coord &position) const;

    /// Local scale at a real position, bilinearly interpolated between pixel centres. 1 if no density is provided.
    [[nodiscard]] double getLocalScale(const coord_d &position) const;

    /// Local scale of every pixel, stored flat with cell (x, y) at x * dimensions[1] + y. Empty if no local density is
    /// provided.
    [[nodiscard]] const std::vector<float> &getLocalScaleTable() const { return local_scale_flat; }

    /// Preferred director stored flat with x and y interleaved: {x, y} of cell (x, y) is at 2 * (x * dimensions[1] + y).
    [[nodiscard]] const std::vector<double> &getDirectorTable() const { return director_flat; }

    /// Shape stored flat, with cell (x, y) at x * dimensions[1] + y.
    [[nodiscard]] const std::vector<uint8_t> &getShapeTable() const { return shape_flat; }

    [[nodiscard]] const std::vector<std::vector<coord>> &getLineDensityMinima() const;

    void updateProperties();

    void findLineDensityMinima();

    void isPatternUpdated() const;

    [[nodiscard]] int getSortingMethod() const;

    [[nodiscard]] int getDiscontinuityBehaviour() const;

    [[nodiscard]] double getDiscontinuityThresholdCos() const;

    [[nodiscard]] double getMinimalLineLength() const;

    [[nodiscard]] bool isPointsRemoved() const;

    [[nodiscard]] bool isInShape(const coord_d &coordinate) const;

    [[nodiscard]] bool isInRange(const coord &coordinate) const;
};



// Small accessors used in the innermost loops are defined here so that they can be inlined.
inline coord_d DesiredPattern::getDirector(const coord &positions) const {
    if (positions.x < 0 || positions.x >= dimensions[0] ||
        positions.y < 0 || positions.y >= dimensions[1]) {
        return {0, 0};
    }
    const double *director = director_flat.data() + 2 * (static_cast<size_t>(positions.x) * dimensions[1] + positions.y);
    return {director[0], director[1]};
}

inline double DesiredPattern::getDirectorX(short x, short y) const {
    if (x < 0 || x >= dimensions[0] ||
        y < 0 || y >= dimensions[1]) {
        return 0;
    }
    return director_flat[2 * (static_cast<size_t>(x) * dimensions[1] + y)];
}

inline double DesiredPattern::getDirectorY(short x, short y) const {
    if (x < 0 || x >= dimensions[0] ||
        y < 0 || y >= dimensions[1]) {
        return 0;
    }
    return director_flat[2 * (static_cast<size_t>(x) * dimensions[1] + y) + 1];
}

inline coord_d DesiredPattern::getDirector(const coord_d &positions) const {
    auto x_base = static_cast<short>(lrint(positions.x));
    auto y_base = static_cast<short>(lrint(positions.y));
    return {getDirectorX(x_base, y_base), getDirectorY(x_base, y_base)};
}

inline bool DesiredPattern::isLocalPathDensityProvided() const {
    return is_local_path_density_provided;
}

inline double DesiredPattern::getMaximalLocalScale() const {
    return maximal_local_scale;
}

inline double DesiredPattern::getLocalScale(const coord &position) const {
    if (!is_local_path_density_provided) { return 1.0; }
    const int x = std::min(std::max(static_cast<int>(position.x), 0), dimensions[0] - 1);
    const int y = std::min(std::max(static_cast<int>(position.y), 0), dimensions[1] - 1);
    return local_scale_flat[static_cast<size_t>(x) * dimensions[1] + y];
}

inline double DesiredPattern::getLocalScale(const coord_d &position) const {
    if (!is_local_path_density_provided) { return 1.0; }
    const double x = std::min(std::max(position.x, 0.0), static_cast<double>(dimensions[0] - 1));
    const double y = std::min(std::max(position.y, 0.0), static_cast<double>(dimensions[1] - 1));
    const int x0 = static_cast<int>(x);
    const int y0 = static_cast<int>(y);
    const int x1 = std::min(x0 + 1, dimensions[0] - 1);
    const int y1 = std::min(y0 + 1, dimensions[1] - 1);
    const double fx = x - x0;
    const double fy = y - y0;
    const size_t row_length = dimensions[1];
    const float *scale = local_scale_flat.data();
    // The a + (b - a) * t form returns exactly a when both values are equal, so a uniform field gives exactly 1.
    const double s00 = scale[x0 * row_length + y0];
    const double s01 = scale[x0 * row_length + y1];
    const double s10 = scale[x1 * row_length + y0];
    const double s11 = scale[x1 * row_length + y1];
    const double lower = s00 + (s01 - s00) * fy;
    const double upper = s10 + (s11 - s10) * fy;
    return lower + (upper - lower) * fx;
}

inline bool DesiredPattern::isInRange(const coord &coordinate) const {
    return 0 <= coordinate.x && coordinate.x < dimensions[0] &&
           0 <= coordinate.y && coordinate.y < dimensions[1];
}

inline bool DesiredPattern::isInShape(const coord &coordinate) const {
    return isInRange(coordinate) && shape_flat[static_cast<size_t>(coordinate.x) * dimensions[1] + coordinate.y];
}

inline bool DesiredPattern::isInShape(const coord_d &coordinate) const {
    return isInShape(coord(coordinate));
}

inline const std::array<int, 2> DesiredPattern::getDimensions() const {
    return dimensions;
}

inline const std::vector<std::vector<uint8_t>> &DesiredPattern::getShapeMatrix() const {
    return shape_matrix;
}

inline const std::vector<vecd> &DesiredPattern::getXFieldPreferred() const {
    return x_field_preferred;
}

inline const std::vector<vecd> &DesiredPattern::getYFieldPreferred() const {
    return y_field_preferred;
}

#endif //VECTOR_SLICER_DESIRED_PATTERN_H
