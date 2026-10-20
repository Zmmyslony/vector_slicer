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

#pragma clang diagnostic push
#pragma ide diagnostic ignored "cert-msc51-cpp"

#include <iostream>
#include <utility>
#include <cstdint>
#include "filled_pattern.h"

#include "importing_and_exporting/exporting.h"
#include "auxiliary/geometry.h"
#include "auxiliary/perimeter.h"
#include "auxiliary/repulsion.h"
#include "auxiliary/vector_operations.h"
#include "auxiliary/line_operations.h"

#define INVALID_POSITION {-1, -1}


bool isValid(const coord_d &positions) {
    return positions.x != -1 && positions.y != -1;
}

void FilledPattern::fillPoint(const coord &point, const coord_d &normalized_direction, int value) {
    // Range check against the grid dimensions kept in this object: a negative coordinate becomes a large unsigned
    // value, so each axis needs a single comparison.
    if (static_cast<unsigned>(point.x) >= static_cast<unsigned>(filled_x_dim) ||
        static_cast<unsigned>(point.y) >= static_cast<unsigned>(filled_y_dim)) { return; }
    const size_t index = cellIndex(point.x, point.y);
    uint8_t *const count = number_of_times_filled.data();
    float *const field = field_filled.data() + 2 * index;
    if (count[index] + value < 0) { return; }
    count[index] += value;

    // Both components are read before either is written.
    const double current_x = field[0];
    const double current_y = field[1];
    // The direction is flipped to agree with the director already there. The sign is selected rather than branched on,
    // as it depends on the data and a branch on it is often mispredicted.
    const double signed_value = normalized_direction.x * current_x + normalized_direction.y * current_y < 0 ? -value
                                                                                                             : value;
    field[0] = static_cast<float>(current_x + normalized_direction.x * signed_value);
    field[1] = static_cast<float>(current_y + normalized_direction.y * signed_value);
}


template<int value>
void FilledPattern::fillSpan(int x, int y_begin, int y_end, const coord_d &normalized_direction) {
    static_assert(value == 1 || value == -1, "A span is either filled or emptied.");
    if (static_cast<unsigned>(x) >= static_cast<unsigned>(filled_x_dim)) { return; }
    y_begin = std::max(y_begin, 0);
    y_end = std::min(y_end, filled_y_dim - 1);
    if (y_begin > y_end) { return; }
    const size_t first_index = cellIndex(x, y_begin);
    uint8_t *count = number_of_times_filled.data() + first_index;
    float *field = field_filled.data() + 2 * first_index;
    // Same arithmetic as fillPoint: direction * (+-value) is exactly +-(direction * value), so the two possible steps
    // are found once for the whole run.
    const double step_x = normalized_direction.x * value;
    const double step_y = normalized_direction.y * value;
    for (int y = y_begin; y <= y_end; y++, count++, field += 2) {
        // Only emptying can take the count below zero.
        if (value < 0 && *count == 0) { continue; }
        *count += value;
        const double current_x = field[0];
        const double current_y = field[1];
        const bool is_flipped = normalized_direction.x * current_x + normalized_direction.y * current_y < 0;
        field[0] = static_cast<float>(current_x + (is_flipped ? -step_x : step_x));
        field[1] = static_cast<float>(current_y + (is_flipped ? -step_y : step_y));
    }
}


coord_d FilledPattern::getNewStep(const coord_d &real_coordinates, const coord_d &previous_move, int length) const {
    const coord_d current_director = getDirector(real_coordinates);

    // If discontinuity sticking is enabled, and there was discontinuity was detected at the previous step,
    // the next step will move towards regions of the same director as the current.
    if (desired_pattern.get().getDiscontinuityBehaviour() == DISCONTINUITY_STICK &&
        !isDirectorContinuous(real_coordinates - previous_move, real_coordinates)) {

        const double print_radius = localPrintRadius(real_coordinates);
        const coord_d positive_director = getDirector(real_coordinates + print_radius * current_director);
        const coord_d negative_director = getDirector(real_coordinates - print_radius * current_director);

        if (dot(current_director, negative_director) > dot(current_director, positive_director)) {
            length *= -1;
        }

    } else if (dot(current_director, previous_move) < 0) {
        length *= -1;
    }

    return length * current_director;
}


coord FilledPattern::findRemainingRootPoint() {
    // Random probing returns a uniformly random usable point and is cheap while most points are still usable.
    // Points that are already filled never become usable again, so once this many consecutive probes hit filled
    // points the bin is mostly exhausted, and all of them are removed in one sequential pass instead of one random
    // draw at a time. Points that are merely too close to a filled point are left to the probes: testing them needs
    // a scan of the whole collision circle, which is wasteful for points that turn out to be usable.
    constexpr int probes_before_purge = 8;
    int consecutive_filled_probes = 0;
    while (isFillablePointLeft()) {
        if (consecutive_filled_probes >= probes_before_purge) {
            if (!binned_root_points.back().empty()) {
                purgeUnfillableRootPoints(binned_root_points.back());
            }
            consecutive_filled_probes = 0;
            continue;
        }
        const coord test_point = getFillablePoint();
        if (test_point.x == -1) { break; }
        // Root points are cells of the shape, so a point is fillable exactly when it is not filled yet.
        if (number_of_times_filled[cellIndex(test_point.x, test_point.y)] != 0) {
            consecutive_filled_probes++;
            continue;
        }
        if (!isCollisionCircleOccupied(test_point)) {
            return test_point;
        }
        consecutive_filled_probes = 0;
    }
    // If there are no remaining root points, return invalid position.
    return INVALID_POSITION;
}

void FilledPattern::purgeUnfillableRootPoints(std::vector<coord> &bin) const {
    size_t kept = 0;
    // Root points are cells of the shape, so only the filled count has to be checked.
    for (size_t i = 0; i < bin.size(); i++) {
        const coord point = bin[i];
        if (number_of_times_filled[cellIndex(point.x, point.y)] == 0) {
            bin[kept++] = point;
        }
    }
    bin.resize(kept);
}

std::uint32_t FilledPattern::nextRootPointRandom() {
    // xorshift64*
    root_point_random_state ^= root_point_random_state >> 12;
    root_point_random_state ^= root_point_random_state << 25;
    root_point_random_state ^= root_point_random_state >> 27;
    return static_cast<std::uint32_t>((root_point_random_state * 0x2545F4914F6CDD1DULL) >> 32);
}


void FilledPattern::updateSeedPoints() {
    if (!seed_lines.empty()) {
        const std::vector<unsigned int> overlapping_seed_lines = findOverlappingSeedLines();
        if (overlapping_seed_lines.empty()) {
            seed_points = getSeedsFromRandomSeedLine();
        } else {
            seed_points = getSeedsFromOverlappingSeedLine(overlapping_seed_lines);
        }
        if (is_random_filling_enabled) {
            std::shuffle(seed_points.begin(), seed_points.end(), random_engine);
        }
        current_seed_line_index++;
        return;
    }

    if (is_reseeding_enabled) {
        const coord root_point = findRemainingRootPoint();
        if (root_point.x == -1) {
            seed_points = {INVALID_SEED};
            return;
        }
        const std::vector<coord> dual_line = findDualLine(root_point);
        const coord_d root_position = to_coord_d(root_point);
        unsigned long first_seed_position = static_cast<int>(localPrintRadius(root_position));
        if (dual_line.size() <= static_cast<int>(localSeedSpacing(root_position))) {
            first_seed_position = dual_line.size() / 2;
        }
        std::vector<SeedPoint> spaced_dual_line = getSpacedLine(dual_line, current_seed_line_index,
                                                                static_cast<int>(first_seed_position));
        current_seed_line_index++;
        if (is_random_filling_enabled) {
            std::shuffle(spaced_dual_line.begin(), spaced_dual_line.end(), random_engine);
        }
        seed_points = spaced_dual_line;
    } else {
        seed_points = {INVALID_SEED};
    }
}


/**
 * Contains all points that can be used as seeds, sorted depending on their value of splay, as areas of low splay
 * ought to be more suitable for rooting a seed line.
 */
void FilledPattern::setupRootPoints() {
    std::vector<std::vector<coord>> root_points = desired_pattern.get().getSplaySortedEmptySpots();
    if (root_points.empty()) {
        return;
    }
    // The bins are not shuffled here: a random element is drawn from the current bin only when a point is requested
    // (see getFillablePoint), which gives the same distribution but avoids shuffling points that are never used.
    binned_root_points = std::move(root_points);
}

coord_d FilledPattern::calculateNextPosition(
    const coord_d &positions, const coord_d &previous_step, const int length, const Path &current_path) const
{

    const coord_d new_step = getNewStep(positions, previous_step, length);
    coord_d new_positions = positions + new_step;

    if (getRepulsion() > 0) {
        const coord_d repulsion = getLineBasedRepulsion(desired_pattern.get().getShapeMatrix(), number_of_times_filled, filled_y_dim,
                                                        new_step, new_positions, desired_pattern.get().getDimensions(),
                                                        localPrintRadius(new_positions), getRepulsion(), getRepulsionAngleCosine());
        new_positions += repulsion;
    }

    // Check if newly generated position is valid
    return isTerminable(new_positions, current_path) ? coord_d(INVALID_POSITION) : new_positions;

}

bool FilledPattern::isDirectorContinuous(const coord_d &previous_coordinates, const coord_d &new_coordinates) const {
    const coord_d previous_director = getDirector(previous_coordinates);
    const coord_d new_director = getDirector(new_coordinates);
    double product = dot(previous_director, new_director);

    if (!desired_pattern.get().isVectorFilled()) { product = fabs(product); }

    return product >= desired_pattern.get().getDiscontinuityThresholdCos();
}

bool FilledPattern::isInRange(const coord &index) const {
    return desired_pattern.get().isInRange(index);
}

coord_d FilledPattern::getDirector(const coord_d &coordinates) const {
    return desired_pattern.get().getDirector(coordinates);
}

coord_d FilledPattern::getDirector(const coord &coordinates) const {
    return desired_pattern.get().getDirector(coordinates);
}

/// Finds index of overlapping seed line.
std::vector<unsigned int> FilledPattern::findOverlappingSeedLines() const
{
    std::vector<unsigned int> overlapping_indices;
    // The bounds are kept in local variables: reading them through the vectors inside the loop forces the compiler
    // to reload them for every coordinate, as the filled grid could alias them.
    const std::array<int, 2> &dimensions = desired_pattern.get().getDimensions();
    const int x_size = dimensions[0];
    const int y_size = dimensions[1];
    for (unsigned int i = 0; i < seed_lines.size(); i++) {
        for (const coord &coordinate: seed_lines[i]) {
            if (coordinate.x >= 0 && coordinate.x < x_size && coordinate.y >= 0 && coordinate.y < y_size &&
                number_of_times_filled[cellIndex(coordinate.x, coordinate.y)]) {
                overlapping_indices.emplace_back(i);
                break;
            }
        }
    }
    return overlapping_indices;
}


std::vector<SeedPoint> FilledPattern::getSeedsFromRandomSeedLine() {
    std::uniform_int_distribution<> distribution(0, static_cast<int>(seed_lines.size()) - 1);
    unsigned int i = distribution(random_engine);
    std::vector<coord> current_seed_line = seed_lines[i];
    seed_lines.erase(seed_lines.begin() + i);

    return getSpacedLineRandom(current_seed_line, current_seed_line_index);
}

std::vector<SeedPoint>
FilledPattern::getSeedsFromOverlappingSeedLine(const std::vector<unsigned int> &overlapping_indices) {
    std::uniform_int_distribution<> distribution(0, static_cast<int>(overlapping_indices.size()) - 1);
    unsigned int i = overlapping_indices[distribution(random_engine)];
    const std::vector<coord> current_seed_line = seed_lines[i];
    seed_lines.erase(seed_lines.begin() + i);

    return getSpacedLineOverlapping(current_seed_line, current_seed_line_index);
}

std::vector<SeedPoint> FilledPattern::getSpacedLineRandom(const std::vector<coord> &line, int line_index) {
    std::uniform_int_distribution<> index_distribution(0, static_cast<int>(line.size()) - 1);
    const int starting_index = index_distribution(random_engine);
    return getSpacedLine(line, line_index, starting_index);
}


std::vector<SeedPoint> FilledPattern::getSpacedLineOverlapping(const std::vector<coord> &line, const int line_index) {
    std::vector<int> i_overlapping;
    for (int i = 0; i < line.size(); i++) {
        if (isFilled(line[i])) {
            i_overlapping.emplace_back(i);
        }
    }
    if (i_overlapping.empty()) {
        throw std::runtime_error(
            "No overlapping coordinates were found during spacing the path. This cannot happen.");
    }
    std::uniform_int_distribution<> index_distribution(0, static_cast<int>(i_overlapping.size()) - 1);
    const int starting_index = i_overlapping[index_distribution(random_engine)];
    return getSpacedLine(line, line_index, starting_index);
}

/// Extends the seed lines by SeedSeparation in the dual direction, so there is an overlap between different seed lines
/// which will make the inter-seed-line spacing consistent.
void FilledPattern::extendSeedLines() {
    for (std::vector<coord> &seed_line: seed_lines) {
        if (isLooped(seed_line)) { continue; }

        coord_d front_dual = perpendicular(getDirector(seed_line.front()));
        coord_d previous_displacement = to_coord_d(seed_line.front() - seed_line[3]);
        if (dot(front_dual, previous_displacement) < 0) { front_dual = front_dual * (-1); }

        const coord_d front_position = to_coord_d(seed_line.front());
        std::vector<coord> front_displacements = pixeliseLine(
                front_dual * localPrintRadius(front_position) * localSeedSpacing(front_position));
        coord front = seed_line.front();
        for (auto &displacement: front_displacements) {
            coord current = front + displacement;
            if (desired_pattern.get().isInRange(current)) {
                seed_line.insert(seed_line.begin(), current);
            }
        }

        coord_d back_dual = perpendicular(getDirector(seed_line.back()));
        previous_displacement = to_coord_d(seed_line.back() - seed_line[seed_line.size() - 4]);
        if (dot(back_dual, previous_displacement) < 0) { back_dual = back_dual * (-1); }

        const coord_d back_position = to_coord_d(seed_line.back());
        std::vector<coord> back_displacements = pixeliseLine(
                back_dual * localPrintRadius(back_position) * localSeedSpacing(back_position));
        coord back = seed_line.back();
        for (auto &displacement: back_displacements) {
            coord current = back + displacement;
            if (desired_pattern.get().isInRange(current)) {
                seed_line.emplace_back(current);
            }
        }
    }
}

coord_d FilledPattern::normalisedResultant(const coord_d &move, const coord_d &new_position,
                                           const bool is_discontinuity_detected) const
{
    coord_d resultant;
    const coord_d move_direction = normalized(move);
    const coord_d new_director = getDirector(new_position);

    if (is_discontinuity_detected) {
        const double print_radius = localPrintRadius(new_position);
        const coord_d positive_director = getDirector(new_position + print_radius * new_director);
        const coord_d negative_director = getDirector(new_position - print_radius * new_director);

        const double positive_alignment = dot(new_director, positive_director);
        const double negative_alignment = dot(new_director, negative_director);

        if (positive_alignment >= negative_alignment) {
            resultant = move_direction + new_director;
        } else if (negative_alignment > positive_alignment) {
            resultant = move_direction - new_director;
        }
    } else {
        if (dot(move, new_director) >= 0) {
            resultant = move_direction + new_director;
        } else {
            resultant = move_direction - new_director;
        }
    }
    const double projection = dot(resultant, move_direction);

    return fabs(projection) > 0.2 ? resultant / projection : normalized(resultant);
}

coord_d FilledPattern::getDualDirector(const coord &coordinates) const {
    return perpendicular(getDirector(coordinates));
}

coord_d FilledPattern::getDualDirector(const coord_d &coordinates) const {
    return perpendicular(getDirector(coordinates));
}

FilledPattern::FilledPattern(const DesiredPattern &desired_pattern, const int print_radius, const int collision_radius,
                             const int step_length, const unsigned int seed) :
    FilledPattern(desired_pattern,
                  FillingConfig(Perimeter, collision_radius, 2 * print_radius, 1.0, step_length,
                                print_radius,
                                0, seed)) {
}

FilledPattern::FilledPattern(const DesiredPattern &desired_pattern, const int print_radius, const int collision_radius,
                             const int step_length) :
    FilledPattern(desired_pattern, print_radius, collision_radius, step_length, 0) {}


FilledPattern::FilledPattern(const DesiredPattern &new_desired_pattern, const FillingConfig& new_config) :
    FillingConfig(new_config),
    desired_pattern(std::cref(new_desired_pattern)) {
    desired_pattern.get().isPatternUpdated();
    const int x_dim = desired_pattern.get().getDimensions()[0];
    const int y_dim = desired_pattern.get().getDimensions()[1];

    filled_x_dim = x_dim;
    filled_y_dim = y_dim;
    number_of_times_filled = std::vector<uint8_t>(static_cast<size_t>(x_dim) * y_dim, 0);
    field_filled = std::vector<float>(2 * static_cast<size_t>(x_dim) * y_dim, 0);
    setup();
}

void FilledPattern::updateRadiusTables() {
    const DesiredPattern &pattern = desired_pattern.get();
    if (!pattern.isLocalPathDensityProvided()) {
        print_disk_tables.reset();
        collision_ring_tables.reset();
        return;
    }
    const double maximal_scale = pattern.getMaximalLocalScale();
    if (!print_disk_tables || print_disk_tables->getBaseRadius() != getPrintRadius() ||
        print_disk_tables->getMaximalScale() != std::max(maximal_scale, 1.0)) {
        print_disk_tables = std::make_shared<const DisplacementTables>(getPrintRadius(), maximal_scale,
                                                                       &findPointsInDisk);
    }
    if (!collision_ring_tables || collision_ring_tables->getBaseRadius() != getTerminationRadius() ||
        collision_ring_tables->getMaximalScale() != std::max(maximal_scale, 1.0)) {
        collision_ring_tables = std::make_shared<const DisplacementTables>(getTerminationRadius(), maximal_scale,
                                                                           &circleDisplacements);
    }
}

const std::vector<coord> &FilledPattern::printDiskAt(const coord &point) const {
    if (!print_disk_tables) { return print_circle; }
    return print_disk_tables->get(desired_pattern.get().getLocalScale(point));
}

const std::vector<coord> &FilledPattern::collisionRingAt(const coord &point) const {
    if (!collision_ring_tables) { return collision_list; }
    return collision_ring_tables->get(desired_pattern.get().getLocalScale(point));
}

void FilledPattern::setup() {
    random_engine = std::mt19937(getSeed());
    // SplitMix64 scrambling of the seed, so that nearby seeds give unrelated xorshift streams.
    root_point_random_state = (static_cast<std::uint64_t>(getSeed()) + 0x9E3779B97F4A7C15ULL);
    root_point_random_state = (root_point_random_state ^ (root_point_random_state >> 30)) * 0xBF58476D1CE4E5B9ULL;
    root_point_random_state = (root_point_random_state ^ (root_point_random_state >> 27)) * 0x94D049BB133111EBULL;
    root_point_random_state ^= root_point_random_state >> 31;
    if (root_point_random_state == 0) { root_point_random_state = 0x9E3779B97F4A7C15ULL; }
    print_circle = findPointsInDisk(getPrintRadius());
    collision_list = circleDisplacements(getTerminationRadius());
    updateRadiusTables();

    switch (getInitialSeedingMethod()) {
    case Splay:
        if (desired_pattern.get().isSplayProvided()) {
            search_stage = SplayFilling;
            seed_lines = desired_pattern.get().getLineDensityMinima();
            extendSeedLines();
        } else {
            search_stage = RemainingFilling;
            seed_lines = desired_pattern.get().getPerimeterList();
        }
        break;
    case Perimeter:
        search_stage = PerimeterFilling;
        seed_lines = desired_pattern.get().getPerimeterList();
        break;
    case Dual:
        search_stage = RemainingFilling;
        break;
    }
    setupRootPoints();
    updateSeedPoints();
}


void FilledPattern::fillPointsFromDisplacementNonAligned(const coord &starting_position,
                                                         const std::vector<coord> &list_of_displacements,
                                                         const coord &previous_step, const int value) {
    const coord_d normalized_direction = normalized(previous_step);
    for (auto &displacement: list_of_displacements) {
        const coord point = starting_position + displacement;
        if (isInRange(point)) {
            fillPointNonAligned(point, normalized_direction, value);
        }
    }
}

void FilledPattern::fillPointNonAligned(const coord &point, const coord_d &normalized_direction, const int value) {
    if (isInRange(point) && number_of_times_filled[cellIndex(point.x, point.y)] + value >= 0) {
        number_of_times_filled[cellIndex(point.x, point.y)] += value;
        field_filled[2 * cellIndex(point.x, point.y)] += normalized_direction.x * value;
        field_filled[2 * cellIndex(point.x, point.y) + 1] += normalized_direction.y * value;
    }
}

coord_d getPositionNearDiscontinuity(const coord_d &continuous, const coord_d &discontinuous) {
    const bool is_x_different = static_cast<short>(lrint(continuous.x)) != static_cast<short>(lrint(discontinuous.x));
    const bool is_y_different = static_cast<short>(lrint(continuous.y)) != static_cast<short>(lrint(discontinuous.y));

    const double x_length = discontinuous.x - continuous.x;
    const double y_length = discontinuous.y - continuous.y;

    const double x_shortened = floor(discontinuous.x + 0.5) + (x_length >= 0 ? -0.49999 : 0.49999);
    const double y_shortened = floor(discontinuous.y + 0.5) + (y_length >= 0 ? -0.49999 : 0.49999);

    const double x_shortening = (x_shortened - continuous.x) / x_length;
    const double y_shortening = (y_shortened - continuous.y) / y_length;

    double shortening;
    if (is_x_different && !is_y_different) {
        shortening = x_shortening;
    } else if (!is_x_different && is_y_different) {
        shortening = y_shortening;
    } else if (is_x_different && is_y_different) {
        shortening = fmax(x_shortening, y_shortening);
    } else {
        throw std::runtime_error("getPositionNearDiscontinuity fail: both coordinates correspond to the same "
                                 "grid element.");
    }
    return continuous + (discontinuous - continuous) * shortening;
}


/// Returns bool depending whether propagation was successful.
bool FilledPattern::propagatePath(Path &current_path, coord_d &positions, coord_d &previous_step, int length) {
    if (!desired_pattern.get().isInShape(positions)) { return false; }

    // Try creating the longest possible step
    coord_d new_positions = INVALID_POSITION;
    /// Keeps last valid position, even if it is discontinuous.
    coord_d previous_discontinuous_position = INVALID_POSITION;
    bool is_discontinuity_detected = false;

    while (--length >= 1 && !isValid(new_positions)) {
        new_positions = calculateNextPosition(positions, previous_step, length, current_path);

        if (!desired_pattern.get().isInShape(new_positions)) { continue; }

        const bool is_director_continuous = isDirectorContinuous(positions, new_positions);
        switch (desired_pattern.get().getDiscontinuityBehaviour()) {
            case DISCONTINUITY_IGNORE:
                break;
            case DISCONTINUITY_STICK:
                if (is_director_continuous && isValid(previous_discontinuous_position)) {
                    new_positions = getPositionNearDiscontinuity(new_positions, previous_discontinuous_position);
                } else if (!is_director_continuous && isValid(new_positions)) {
                    previous_discontinuous_position = new_positions;
                    is_discontinuity_detected = true;
                    new_positions = INVALID_POSITION;
                }
                break;
            case DISCONTINUITY_TERMINATE:
                if (!is_director_continuous) { new_positions = INVALID_POSITION; }
                break;
        default:
                throw std::runtime_error("Invalid discontinuity behaviour.");
        }
    }

    if (!isValid(new_positions)) {
        if (is_discontinuity_detected) {
            new_positions = getPositionNearDiscontinuity(positions, previous_discontinuous_position);
        } else {
            return false;
        }
    }

    previous_step = new_positions - positions;

    const coord_d tangent = normalisedResultant(previous_step, new_positions, is_discontinuity_detected);
    const coord_d normal = perpendicular(tangent) * localPrintRadius(new_positions);

    current_path.addPoint(new_positions, new_positions + normal, new_positions - normal);
    // Points are filled as they are found, in the same order as filling them from a list.
    const coord_d normalized_step = normalized(previous_step);
    bool is_any_point_filled = false;
    // Points near the edges of the segment are filled one by one, and the runs certainly inside it all at once.
    current_path.forEachPointToFill(static_cast<int>(current_path.size()) - 1, isFilled(coord(positions)),
                                    [&](const coord &point) {
                                        is_any_point_filled = true;
                                        fillPoint(point, normalized_step, 1);
                                    },
                                    [&](int x, int y_begin, int y_end) {
                                        is_any_point_filled = true;
                                        fillSpan<1>(x, y_begin, y_end, normalized_step);
                                    });
    // If no points were filled in this step, it indicates that the move ``bounced'' in an unpredicted direction
    // indicating the path is no longer valid as it most likely encountered a singularity.
    if (!is_any_point_filled) { return false; }
    if (current_path.isMovedLessThan(1, 2)) { return false; }

    positions = new_positions;
    return true;
}

void FilledPattern::updatePathOverlap(Path &path) const
{
    // Mean overlap of the points of segment i, accumulated as the points are found (no intermediate point list).
    const auto segment_overlap = [&](const int i) {
        long long points_count = 0;
        int overlap = 0;
        path.forEachPointToFill(i, false, [&](const coord &point) {
            points_count++;
            if (isInRange(point)) {
                overlap += number_of_times_filled[cellIndex(point.x, point.y)] - 1;
            }
        });
        if (points_count == 0) { return 0.0; }
        return static_cast<double>(overlap) / static_cast<double>(points_count);
    };

    std::vector<double> overlap_array;
    overlap_array.reserve(path.size());

    double current_edge_overlap = segment_overlap(1);
    // Overlap is defined on edges, while paths are defined on nodes, so first and last nodes will have overlaps
    // corresponding to first and last edges, while the middle one will have n[i] = (e[i] + e[i - 1]) / 2
    overlap_array.emplace_back(current_edge_overlap);
    for (int i = 2; i < path.size(); i++) {
        const double previous_edge_overlap = current_edge_overlap;
        current_edge_overlap = segment_overlap(i);
        overlap_array.emplace_back((previous_edge_overlap + current_edge_overlap) / 2);
    }
    overlap_array.emplace_back(current_edge_overlap);
    path.setOverlap(overlap_array);
}

void FilledPattern::updatePathsOverlap() {
    for (auto &path: sequence_of_paths) {
        updatePathOverlap(path);
    }
}

Path FilledPattern::generateNewPathForDirection(const SeedPoint &seed_point, const coord_d &starting_step) {
    Path path(seed_point, localPrintRadius(to_coord_d(seed_point.getCoordinates())), starting_step);
    coord_d current_positions = to_coord_d(seed_point.getCoordinates());
    coord_d current_step = starting_step;

    bool is_previous_propagation_successful = true;
    while (is_previous_propagation_successful) {
        is_previous_propagation_successful = propagatePath(path, current_positions, current_step, getStepLength());
    }

    return path;
}


Path FilledPattern::generateNewPath(const SeedPoint &seed_point) {
    const coord_d starting_step = 2 * getDirector(seed_point.getCoordinates());
    Path forward_path = generateNewPathForDirection(seed_point, starting_step);
    Path backward_path = generateNewPathForDirection(seed_point, (-1) * starting_step);

    return {forward_path, backward_path};
}


void FilledPattern::fillPointsInCircle(const coord &coordinates) {
    fillPointsFromDisplacementNonAligned(coordinates, printDiskAt(coordinates), {1, 0}, 1);
    list_of_points.push_back(coordinates);
}


void FilledPattern::removePoints() {
    for (auto &position: list_of_points) {
        fillPointsFromDisplacementNonAligned(position, printDiskAt(position), {1, 0}, -1);
    }
    list_of_points.clear();
}


void FilledPattern::removeLine(const Path &path) {
    for (int i = 1; i < path.size(); i++) {
        const coord_d previous_coordinates = path.position(i - 1);
        const coord_d new_step = path.position(i) - previous_coordinates;
        const coord_d normalized_step = normalized(new_step);
        // Points are cleared as they are found, in the same order as clearing them from a list.
        path.forEachPointToFill(i, isFillable(previous_coordinates),
                                [&](const coord &point) { fillPoint(point, normalized_step, -1); },
                                [&](int x, int y_begin, int y_end) {
                                    fillSpan<-1>(x, y_begin, y_end, normalized_step);
                                });
    }
    fillPointsInHalfCircle(path, -1, true);
    fillPointsInHalfCircle(path, -1, false);
}


void FilledPattern::removeShortLines(const double length_coefficient) {
    const double minimal_length = length_coefficient * getPrintRadius();
    std::vector<Path> new_sequence_of_paths;

    for (auto &path: sequence_of_paths) {
        if (path.getLength() < minimal_length) {
            removeLine(path);
        } else {
            new_sequence_of_paths.push_back(path);
        }
    }
    sequence_of_paths = new_sequence_of_paths;
}


void
FilledPattern::fillPointsInHalfCircle(const Path &path, const int value, const bool is_front) {
    coord_d last_coordinate = path.last();
    coord_d previous_coordinate = path.secondToLast();
    coord_d corner_first = path.getNegativePathEdge().back();
    coord_d corner_second = path.getPositivePathEdge().back();
    double distance = 0;
    if (is_front) {
        last_coordinate = path.first();
        int i = 1;
        while (distance < 1 && i != path.size()) {
            previous_coordinate = path.orderedPosition(i++);
            distance = norm(last_coordinate - previous_coordinate);
        }
        corner_first = path.getNegativePathEdge().front();
        corner_second = path.getPositivePathEdge().front();
    } else {
        unsigned int i = path.size() - 1;
        while (distance < 1 && i != 0) {
            previous_coordinate = path.orderedPosition(--i);
            distance = norm(last_coordinate - previous_coordinate);
        }
    }

    const coord_d last_move_direction = last_coordinate - previous_coordinate;

    // Points are filled as they are found, in the same order as filling them from a list.
    const coord_d normalized_direction = normalized(last_move_direction);
    forEachPointInHalfCircle(last_coordinate, corner_first, corner_second, localPrintRadius(last_coordinate),
                             isFilled(coord(last_coordinate)), last_move_direction,
                             [&](const coord &point) { fillPoint(point, normalized_direction, value); });
}


void FilledPattern::exportFilledMatrix(const fs::path &path) const {
    // The filled counts are stored flat, the exporter expects rows.
    const int x_dim = desired_pattern.get().getDimensions()[0];
    std::vector<std::vector<uint8_t>> rows(x_dim);
    for (int x = 0; x < x_dim; x++) {
        rows[x].assign(number_of_times_filled.begin() + cellIndex(x, 0),
                       number_of_times_filled.begin() + cellIndex(x, 0) + filled_y_dim);
    }
    exportVectorTableToFile(rows, path);
}


std::vector<Path> FilledPattern::getSequenceOfPaths() const {
    return sequence_of_paths;
}


void FilledPattern::addNewPath(const Path &new_path) {
    sequence_of_paths.push_back(new_path);
}

void
FilledPattern::updateDualLineInDirection(coord_set &line_elements, coord_vector &line, coord_d previous_dual_director) const
{
    coord current_coord = line.back();
    coord_d position = to_coord_d(current_coord);

    while (
            !isTerminable(current_coord) &&
            (line_elements.find(current_coord) == line_elements.end() ||
             (line.back() == current_coord))
            ) {
        line_elements.insert(current_coord);
        // Avoid doubling the entries.
        if (line.empty() || current_coord != line.back()) {
            line.emplace_back(current_coord);
        }
        coord_d dual_director = getDualDirector(position);
        if (dot(dual_director, previous_dual_director) < 0) {
            dual_director = -1 * dual_director;
        }
        previous_dual_director = dual_director;
        position = position + dual_director;
        current_coord = coord(position);
    }
}

std::vector<coord> FilledPattern::findDualLine(const coord &start) const
{
    coord_set line_elements = {start};
    coord_vector line_sequence = {start};
    const coord_d starting_dual_director = getDualDirector(start);

    updateDualLineInDirection(line_elements, line_sequence, starting_dual_director);
    std::reverse(line_sequence.begin(), line_sequence.end());
    updateDualLineInDirection(line_elements, line_sequence, -1 * starting_dual_director);

    std::vector<coord> line_vector;
    line_vector.reserve(line_sequence.size());
    for (auto &coordinate: line_sequence) {
        line_vector.emplace_back(coordinate);
    }

    return line_vector;
}

double FilledPattern::distance(const coord &first_point, const coord &second_point) const
{
    const coord_d connecting_vector = to_coord_d(second_point - first_point);

    const coord_d dual_first = getDualDirector(first_point);
    const coord_d dual_second = getDualDirector(second_point);
    return fabs(dot(dual_first, connecting_vector / 2)) + fabs(dot(dual_second, connecting_vector / 2));
}


void FilledPattern::tryAddingPointToSpacedLine(const coord &current_position, coord &previous_position,
                                               bool &is_filled_coordinate_encountered, const double base_separation,
                                               std::vector<SeedPoint> &separated_starting_points, int line_index,
                                               int point_index) const
{
    const double current_distance = distance(current_position, previous_position);
    // The separation follows the local density: the mean of the scales at the previous and the current point.
    const DesiredPattern &pattern = desired_pattern.get();
    const double separation = pattern.isLocalPathDensityProvided()
            ? base_separation * (0.5 * (pattern.getLocalScale(previous_position) + pattern.getLocalScale(current_position)))
            : base_separation;
    if (!isFillable(current_position)) {
        is_filled_coordinate_encountered = true;
        previous_position = current_position;
    } else if (!is_filled_coordinate_encountered && current_distance >= separation ||
               is_filled_coordinate_encountered && current_distance >= separation / 2) {
        separated_starting_points.emplace_back(current_position, getDirector(current_position), line_index,
                                               point_index);
        previous_position = current_position;
        is_filled_coordinate_encountered = false;
    }
}


std::vector<SeedPoint>
FilledPattern::getSpacedLine(const std::vector<coord> &line, int line_index, int starting_index) const
{
    const double separation = getSeedSpacing();
    std::vector<SeedPoint> separated_starting_points = {{line[starting_index], getDirector(line[starting_index]),
                                                         line_index, starting_index}};
    const bool is_looped = isLooped(line);
    bool is_filled_coordinate_encountered = false;

    coord previous_position = line[starting_index];
    for (int i = starting_index + 1; i < line.size(); i++) {
        tryAddingPointToSpacedLine(line[i], previous_position, is_filled_coordinate_encountered, separation,
                                   separated_starting_points, line_index, i);
    }

    if (is_looped) {
        for (int i = 0; i < starting_index; i++) {
            tryAddingPointToSpacedLine(line[i], previous_position, is_filled_coordinate_encountered, separation,
                                       separated_starting_points, line_index, i);
        }
    } else {
        std::reverse(separated_starting_points.begin(), separated_starting_points.end());

        is_filled_coordinate_encountered = false;
        previous_position = line[starting_index];
        for (int i = starting_index - 1; i >= 0; i--) {
            tryAddingPointToSpacedLine(line[i], previous_position, is_filled_coordinate_encountered, separation,
                                       separated_starting_points, line_index, i);
        }
    }
    return separated_starting_points;
}

/// Tests if the coordinate is within the pattern and unfilled.
bool FilledPattern::isFillable(const coord &coordinate) const {
    return desired_pattern.get().isInShape(coordinate) && number_of_times_filled[cellIndex(coordinate.x, coordinate.y)] == 0;
}

/// Tests if the coordinate is within the pattern and unfilled.
bool FilledPattern::isFillable(const coord_d &coordinate) const {
    return isFillable(coord(coordinate));
}

bool FilledPattern::isFilled(const coord &coordinate) const {
    return isInRange(coordinate) && number_of_times_filled[cellIndex(coordinate.x, coordinate.y)];
}


bool FilledPattern::isTerminable(const coord &point) const {
    if (!isFillable(point)) { return true; }
    return isCollisionCircleOccupied(point);
}

bool FilledPattern::isRingOccupied(const coord &point, const std::vector<coord> &ring) const {
    // The bounds and the filled counts are kept in locals, so the loop does not reload them for every point.
    const std::array<int, 2> &dimensions = desired_pattern.get().getDimensions();
    const int x_size = dimensions[0];
    const int y_size = dimensions[1];
    const uint8_t *const counts = number_of_times_filled.data();
    const size_t row_length = static_cast<size_t>(filled_y_dim);
    const int point_x = point.x;
    const int point_y = point.y;
    for (const coord &displacement: ring) {
        const int x = point_x + displacement.x;
        const int y = point_y + displacement.y;
        if (x >= 0 && x < x_size && y >= 0 && y < y_size && counts[static_cast<size_t>(x) * row_length + y]) {
            return true;
        }
    }
    return false;
}

// Forced, because the compiler otherwise stops inlining this small check into the root point search once the
// local density branch is added, which costs several percent of the runtime.
#if defined(_MSC_VER)
#define VS_FORCE_INLINE __forceinline
#else
#define VS_FORCE_INLINE inline __attribute__((always_inline))
#endif

VS_FORCE_INLINE bool FilledPattern::isCollisionCircleOccupied(const coord &point) const {
    // Without a local density the ring is the same everywhere, and this loop is kept small enough to be inlined into
    // the root point search.
    if (!collision_ring_tables) {
        for (const coord &displacement: collision_list) {
            if (isFilled(point + displacement)) {
                return true;
            }
        }
        return false;
    }
    return isRingOccupied(point, collisionRingAt(point));
}

bool FilledPattern::isTerminable(const coord_d &coordinate, const Path &current_path) const {
    return isTerminableVariableWidth(coordinate, current_path);
}

bool
FilledPattern::isTerminableConstantWidth(const coord_d &coordinate, const Path &current_path) const {
    if (!isFillable(coordinate)) { return true; }

    const auto point = coord(coordinate);
    for (auto &displacement: collisionRingAt(point)) {
        if (
                !isLeftOfEdge(point + displacement, current_path.getNegativePathEdge().back(),
                              current_path.getPositivePathEdge().back(),
                              false) &&
                isFilled(point + displacement)
                ) {
            return true;
        }
    }
    return false;
}

bool
FilledPattern::isTerminableVariableWidth(const coord_d &coordinate, const Path &current_path) const {
    if (!isFillable(coordinate)) { return true; }
    const coord_d tangent = normalized(coordinate - current_path.endPoint()) *
                            (getTerminationRadius() * desired_pattern.get().getLocalScale(coordinate));

    const coord_d local_collision_list[5] = {
        tangent,
        {tangent.y, -tangent.x},
        {-tangent.y, tangent.x},
        {M_SQRT1_2 * tangent.x - M_SQRT1_2 * tangent.y, M_SQRT1_2 * tangent.x + M_SQRT1_2 * tangent.y},
        {M_SQRT1_2 * tangent.x + M_SQRT1_2 * tangent.y, -M_SQRT1_2 * tangent.x + M_SQRT1_2 * tangent.y},
    };
    for (auto &displacement: local_collision_list) {
        auto point = coord(coordinate + displacement);
        if (
                !isLeftOfEdge(point, current_path.getNegativePathEdge().back(),
                              current_path.getPositivePathEdge().back(),
                              false) &&
                isFilled(point)
                ) {
            return true;
                }
    }
    return false;
}


coord FilledPattern::getFillablePoint() {
    while (!binned_root_points.empty() && binned_root_points.back().empty()) {
        binned_root_points.pop_back();
    }
    if (binned_root_points.empty()) {
        return INVALID_POSITION;
    }
    // Draw a uniformly random point from the current bin by swapping it to the back and removing it.
    std::vector<coord> &bin = binned_root_points.back();
    // A single cheap 32-bit draw mapped by multiply-shift; the bias is below bin.size() / 2^32 and irrelevant here.
    const size_t index = static_cast<size_t>((static_cast<std::uint64_t>(nextRootPointRandom()) * bin.size()) >> 32);
    std::swap(bin[index], bin.back());
    const coord random_coord = bin.back();
    bin.pop_back();
    return random_coord;
}


bool FilledPattern::isFillablePointLeft() const {
    return !binned_root_points.empty();
}


SeedPoint FilledPattern::findSeedPoint() {
    if (seed_points.empty()) {
        updateSeedPoints();
    }
    const SeedPoint last_element = seed_points.back();
    seed_points.pop_back();

    return last_element;
}

std::vector<coord> FilledPattern::getSeedCoordinates() const
{
    std::vector<coord> seed_coordinates;
    seed_coordinates.reserve(sequence_of_paths.size());
    for (auto &path: sequence_of_paths) {
        coord coordinates = path.getSeedPoint().getCoordinates();
        seed_coordinates.emplace_back(coordinates);
    }
    return seed_coordinates;
}

#pragma clang diagnostic pop
