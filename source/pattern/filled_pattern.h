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
#ifndef VECTOR_SLICER_FILLED_PATTERN_H
#define VECTOR_SLICER_FILLED_PATTERN_H

#include <string>
#include <cstdint>
#include <random>

#include "desired_pattern.h"
#include "path.h"
#include "filling_config.h"
#include "auxiliary/valarray_operations.h"
#include "seed_point.h"
#include "auxiliary/displacement_tables.h"

using vecd = std::vector<double>;

enum rootPointSearchStage {
    SplayFilling, PerimeterFilling, RemainingFilling
};

/// Object used to fill the DesiredPattern based on selected FillingConfig
class FilledPattern : public FillingConfig {
    rootPointSearchStage search_stage = PerimeterFilling;
    std::mt19937 random_engine;
    /// State of a small xorshift generator used only to pick root points, where very many cheap draws are needed.
    std::uint64_t root_point_random_state = 0x9E3779B97F4A7C15ULL;

    std::vector<Path> sequence_of_paths;
    std::vector<coord> print_circle;
    std::vector<coord> repulsion_circle;
    std::vector<coord> list_of_points;
    std::vector<coord> collision_list;
    /// Print disks and collision rings for locally scaled radii. Only set when the pattern has a local density field,
    /// otherwise print_circle and collision_list are used directly.
    std::shared_ptr<const DisplacementTables> print_disk_tables;
    std::shared_ptr<const DisplacementTables> collision_ring_tables;

    /// Print radius at the position, scaled by the local density field (the plain print radius without one).
    [[nodiscard]] double localPrintRadius(const coord_d &position) const {
        return getPrintRadius() * desired_pattern.get().getLocalScale(position);
    }

    /// Seed spacing at the position, scaled by the local density field (the plain seed spacing without one).
    [[nodiscard]] double localSeedSpacing(const coord_d &position) const {
        return getSeedSpacing() * desired_pattern.get().getLocalScale(position);
    }

    /// Print disk around the point, taking the local density into account.
    [[nodiscard]] const std::vector<coord> &printDiskAt(const coord &point) const;

    /// Collision ring around the point, taking the local density into account.
    [[nodiscard]] const std::vector<coord> &collisionRingAt(const coord &point) const;
    /// Shuffled seed points from the current seed line.
    std::vector<SeedPoint> seed_points;
    /// List of seed lines obtained from the DesiredPattern
    std::vector<std::vector<coord>> seed_lines;
    /// Keeps track of which seed line are we using currently.
    int current_seed_line_index = 0;
    /// All seed points from all suitable splay lines, line order is shuffled and point order within a line is also shuffled.
    std::vector<std::vector<SeedPoint>> zero_splay_seeds;
    /// All seed points from all suitable perimeters, line order is shuffled and point order within a line is also shuffled.
    std::vector<std::vector<SeedPoint>> perimeter_seeds;
    /// All possible points where a path can start, binned based on their splay.
    std::vector<std::vector<coord>> binned_root_points;
    /// Parameter allowing for controlling whether dual seeding based reseeding occurs. Default: true
    bool is_reseeding_enabled = true;
    /// Switches whether seeds from seed line are taken at random or consecutively. Default: true
    bool is_random_filling_enabled = true;

    void fillPoint(const coord &point, const coord_d &normalized_direction, int value);

    /// fillPoint(point, normalized_direction, value) for every point (x, y) with y_begin <= y <= y_end, in the order of
    /// increasing y. The run is clipped to the grid once, and the cells are then visited consecutively in memory.
    template<int value>
    void fillSpan(int x, int y_begin, int y_end, const coord_d &normalized_direction);


    coord_d getNewStep(const coord_d &real_coordinates, const coord_d &previous_move, int length) const;

    bool propagatePath(Path &current_path, coord_d &positions, coord_d &previous_step, int length);

    double distance(const coord &first_point, const coord &second_point) const;

    void updateDualLineInDirection(coord_set &line_elements, coord_vector &line, coord_d previous_dual_director) const;

    coord findRemainingRootPoint();

    coord getFillablePoint();

    /// Cheap 32-bit pseudo-random number from the root point generator.
    std::uint32_t nextRootPointRandom();

    /// Removes from the bin all root points that are filled, as they can never be root points again.
    void purgeUnfillableRootPoints(std::vector<coord> &bin) const;

    /// True if any point on the collision circle around the point is filled.
    bool isCollisionCircleOccupied(const coord &point) const;

    /// True if any point of the ring around the point is filled.
    bool isRingOccupied(const coord &point, const std::vector<coord> &ring) const;

/// Removes a selected path and removes the points which were filled while creating the path
    void removeLine(const Path &path);

    [[nodiscard]] bool isTerminable(const coord &point) const;

    [[nodiscard]] bool isFillablePointLeft() const;

    std::vector<coord> findDualLine(const coord &start) const;

    void tryAddingPointToSpacedLine(const coord &current_position, coord &previous_position,
                                    bool &is_filled_coordinate_encountered, double separation,
                                    std::vector<SeedPoint> &separated_starting_points, int line_index,
                                    int point_index) const;

    std::vector<SeedPoint> getSpacedLine(const std::vector<coord> &line, int line_index, int starting_index) const;

    /// Creates a path starting in starting_coordinates, where the first step is in the direction starting_step
    Path generateNewPathForDirection(const SeedPoint &seed_point, const coord_d &starting_step);

    void updateSeedPoints();

    void setupRootPoints();

    coord_d calculateNextPosition(const coord_d &positions, const coord_d &previous_step, int length, const Path &current_path) const;

    [[nodiscard]] bool isDirectorContinuous(const coord_d &previous_coordinates, const coord_d &new_coordinates) const;

    [[nodiscard]] bool isInRange(const coord &index) const;


    void updatePathOverlap(Path &path) const;

    [[nodiscard]] coord_d getDirector(const coord_d &coordinates) const;

    [[nodiscard]] coord_d getDirector(const coord &coordinates) const;

    [[nodiscard]] bool isFillable(const coord &coordinate) const;

    [[nodiscard]] bool isFillable(const coord_d &coordinate) const;

    bool isTerminableConstantWidth(const coord_d &coordinate, const Path &current_path) const;

    bool isTerminableVariableWidth(const coord_d &coordinate, const Path &current_path) const;

    bool isTerminable(const coord_d &coordinate, const Path &current_path) const;

    std::vector<unsigned int> findOverlappingSeedLines() const;

    std::vector<SeedPoint> getSeedsFromRandomSeedLine();

    std::vector<SeedPoint> getSeedsFromOverlappingSeedLine(const std::vector<unsigned int> &overlapping_indices);

    std::vector<SeedPoint> getSpacedLineRandom(const std::vector<coord> &line, int line_index);

    std::vector<SeedPoint> getSpacedLineOverlapping(const std::vector<coord> &line, int line_index);

    void extendSeedLines();

    coord_d
    normalisedResultant(const coord_d &primary_vector, const coord_d &secondary_vector, bool is_discontinuity_detected) const;

    [[nodiscard]] coord_d getDualDirector(const coord &coordinates) const;

    [[nodiscard]] coord_d getDualDirector(const coord_d &coordinates) const;

public:

    /// Filled director field, stored flat with x and y interleaved: {x, y} of cell (i, j) lives at 2 * cellIndex(i, j).
    std::vector<float> field_filled;

    /// Length of a column of the flat filled grids.
    int filled_y_dim = 0;
    /// Number of columns of the flat filled grids.
    int filled_x_dim = 0;

    std::reference_wrapper<const DesiredPattern> desired_pattern;

    /// How many times each cell has been filled, stored flat (see cellIndex).
    std::vector<uint8_t> number_of_times_filled;

    /// Index of the cell (x, y) in the flat filled grids.
    [[nodiscard]] size_t cellIndex(int x, int y) const {
        return static_cast<size_t>(x) * static_cast<size_t>(filled_y_dim) + static_cast<size_t>(y);
    }

    FilledPattern(const DesiredPattern &desired_pattern, int print_radius, int collision_radius, int step_length,
                  unsigned int seed);

    FilledPattern(const DesiredPattern &desired_pattern, int print_radius, int collision_radius, int step_length);

    FilledPattern(const DesiredPattern &new_desired_pattern, const FillingConfig& new_config);

    /// Sets up the objects deriving from the FillingConfig
    void setup();

    /// Rebuilds the radius tables if the radii or the local density changed. Cheap otherwise.
    void updateRadiusTables();

    /// Postprocessing: removes paths shorter than the set threshold
    void removeShortLines(double length_coefficient);

    /// Postprocessing: removes paths consisting of only single points
    void removePoints();

    /// Fills points around the coordinates in a radius of print_radius
    void fillPointsInCircle(const coord &coordinates);

    /// Looks for a suitable point where a new path can be started from. If
    SeedPoint findSeedPoint();

    /// Creates a path starting from starting_coordinates, going in both directions of the vector field
    Path generateNewPath(const SeedPoint &seed_point);

    void addNewPath(const Path &new_path);

    [[nodiscard]] std::vector<Path> getSequenceOfPaths() const;

    void exportFilledMatrix(const fs::path &path) const;

    /// Updates overlaps in Paths for postprocessing.
    void updatePathsOverlap();

    std::vector<coord> getSeedCoordinates() const;

    void fillPointsInHalfCircle(const Path &path, int value, bool is_front);

    void
    fillPointsFromDisplacementNonAligned(const coord &starting_position,
                                         const std::vector<coord> &list_of_displacements,
                                         const coord &previous_step, int value);

    void fillPointNonAligned(const coord &point, const coord_d &normalized_direction, int value);

    bool isFilled(const coord &coordinate) const;
};


#endif //VECTOR_SLICER_FILLED_PATTERN_H
