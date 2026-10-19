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
// Created by Michał Zmyślony on 29/09/2021.
//

#include "quantified_config.h"
#include "filling_patterns.h"
#include "auxiliary/vector_operations.h"
#include "auxiliary/valarray_operations.h"
#include "auxiliary/simple_math_operations.h"
#include "vector_slicer_config.h"

#include <utility>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <omp.h>
#include <iomanip>
#include <algorithm>
#include <vector>
#include <random>
#include <iostream>
#include <thread>

QuantifiedConfig::QuantifiedConfig(const FilledPattern &pattern,
                                   const Simulation &simulation) :
        FilledPattern(pattern),
        Simulation(simulation) {
}

QuantifiedConfig::QuantifiedConfig(const DesiredPattern &desired_pattern, const FillingConfig &filling_config,
                                   const Simulation &simulation) :
        FilledPattern(desired_pattern, filling_config),
        Simulation(simulation) {
}

QuantifiedConfig::QuantifiedConfig(QuantifiedConfig &template_config, vectord parameters) :
        QuantifiedConfig(template_config) {
    vecd vector_parameters(parameters.begin(), parameters.end());
    if (isCollisionRadiusOptimised()) {
        setConfigOption(TerminationRadius, std::to_string(vector_parameters.back()));
        vector_parameters.pop_back();
    }
    if (isStartingPointSeparationOptimised()) {
        setConfigOption(SeedSpacing, std::to_string(vector_parameters.back()));
        vector_parameters.pop_back();
    }
    if (isRepulsionMagnitudeOptimised()) {
        setConfigOption(Repulsion, std::to_string(vector_parameters.back()));
        vector_parameters.pop_back();
    }
    if (isRepulsionAngleOptimised()) {
        setConfigOption(RepulsionAngle, std::to_string(vector_parameters.back()));
        vector_parameters.pop_back();
    }
    // The radius tables are shared with the copies made for every seed, so they are built once here.
    updateRadiusTables();
}

QuantifiedConfig::QuantifiedConfig(QuantifiedConfig &template_config, int seed) :
        QuantifiedConfig(template_config) {
    setSeed(seed);
}


double QuantifiedConfig::calculateEmptySpots() {
    int number_of_empty_spots = 0;
    int x_size = desired_pattern.get().getDimensions()[0];
    int y_size = desired_pattern.get().getDimensions()[1];
    int number_of_elements = 0;

    for (int i = 0; i < x_size; i++) {
        for (int j = 0; j < y_size; j++) {
            if (desired_pattern.get().getShapeMatrix()[i][j] == 1) {
                number_of_elements++;
                if (number_of_times_filled[cellIndex(i, j)] == 0) {
                    number_of_empty_spots++;
                }
            }
        }
    }
    if (number_of_elements > 0) {
        return (double) number_of_empty_spots / (double) number_of_elements;
    } else {
        return 1;
    }
}


double QuantifiedConfig::calculateAverageOverlap() {
    int total_overlap = 0;
    int x_size = desired_pattern.get().getDimensions()[0];
    int y_size = desired_pattern.get().getDimensions()[1];
    int total_filled_elements = 0;

    for (int i = 0; i < x_size; i++) {
        for (int j = 0; j < y_size; j++) {
            if (number_of_times_filled[cellIndex(i, j)] > 0) {
                total_overlap += number_of_times_filled[cellIndex(i, j)] - 1;
                total_filled_elements++;
            }
        }
    }
    if (total_filled_elements > 0) {
        return (double) total_overlap / (double) total_filled_elements;
    } else {
        return 1;
    }
}


namespace {
/// Reciprocal square root of a positive double. A bit-level initial guess (relative error ~3%) is refined with three
/// Newton iterations, giving a relative error of about 3e-11, which is far below the precision that matters for
/// the director disagreement.
inline double inverseSqrt(double value) {
    const double half_value = 0.5 * value;
    std::uint64_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    bits = 0x5FE6EB50C7B537A9ULL - (bits >> 1);
    double estimate;
    std::memcpy(&estimate, &bits, sizeof(estimate));
    for (int iteration = 0; iteration < 3; iteration++) {
        estimate *= 1.5 - half_value * estimate * estimate;
    }
    return estimate;
}
}

// Forced inlining keeps this per-pixel function inside the scoring loops. Without it the compiler stops inlining it once
// the loop exists in a plain and in a weighted variant, which costs several percent of the scoring time.
#ifdef _MSC_VER
#define VS_FORCE_INLINE __forceinline
#else
#define VS_FORCE_INLINE inline __attribute__((always_inline))
#endif

/// Director agreement |f.d| / |f| of a pixel that is known to lie inside the shape, so neither the shape nor the
/// range need to be checked. Uses an approximate reciprocal square root instead of a sqrt and two divisions.
VS_FORCE_INLINE double QuantifiedConfig::directorAgreementInShape(int i, int j) {
    const double filled_x = field_filled[2 * cellIndex(i, j)];
    const double filled_y = field_filled[2 * cellIndex(i, j) + 1];
    const double norm_squared = filled_x * filled_x + filled_y * filled_y;

    // An empty filled director has zero agreement.
    double director_agreement = 0;
    if (norm_squared != 0) {
        const DesiredPattern &pattern = desired_pattern.get();
        const double projection = filled_x * pattern.getXFieldPreferred()[i][j] +
                                  filled_y * pattern.getYFieldPreferred()[i][j];
        // The approximation can overshoot 1 by ~1e-11; clamp so that the disagreement 1 - agreement is never negative.
        director_agreement = std::min(1.0, std::fabs(projection) * inverseSqrt(norm_squared));
    }
    if (std::isnan(director_agreement)) {
        return 0;
    }
#ifdef DISAGREEMENT_ANGULAR
        insertIntoBucket(director_agreement);
#endif
    return director_agreement;
}

double QuantifiedConfig::localDirectorAgreement(int i, int j) {
    if (!desired_pattern.get().getShapeMatrix()[i][j]) {
        return 1;
    }
    return directorAgreementInShape(i, j);
}

void QuantifiedConfig::insertIntoBucket(double local_director_agreement) {
    double disagreement_angle = acos(local_director_agreement);
    if (local_director_agreement >= 1) {
        disagreement_angle = 0;
    }
    unsigned int bucket = int(disagreement_angle / bucket_size);
    director_disagreement_distribution[bucket]++;
    total_angular_director_disagreement += disagreement_angle;
}


double QuantifiedConfig::calculateDirectorDisagreement() {
    double director_agreement = 0;
    int x_size = desired_pattern.get().getDimensions()[0];
    int y_size = desired_pattern.get().getDimensions()[1];
    int number_of_filled_elements = 0;

    const auto &shape_matrix = desired_pattern.get().getShapeMatrix();
    for (int i = 0; i < x_size; i++) {
        const uint8_t *filled_row = number_of_times_filled.data() + cellIndex(i, 0);
        const auto &shape_row = shape_matrix[i];
        for (int j = 0; j < y_size; j++) {
            if (filled_row[j] > 0 && shape_row[j]) {
                director_agreement += directorAgreementInShape(i, j);
                number_of_filled_elements++;
            }
        }
    }
    if (number_of_filled_elements > 0) {
#ifdef DISAGREEMENT_ANGULAR
        average_angular_director_disagreement =
                total_angular_director_disagreement / (double) number_of_filled_elements;
#endif

        return 1 - (double) director_agreement / (double) number_of_filled_elements;
    } else {
        return 1;
    }
}

/// Empty spots, average overlap and director disagreement for a pattern with a local disagreement density, where each of
/// them is the mean weighted by the density. All three are calculated in one pass over the grid, as pixels that are
/// neither in the shape nor filled (the majority outside of it) are skipped immediately.
void QuantifiedConfig::calculateWeightedDisagreementTerms() {
    const DesiredPattern &pattern = desired_pattern.get();
    const int x_size = pattern.getDimensions()[0];
    const int y_size = pattern.getDimensions()[1];
    const auto &shape_matrix = pattern.getShapeMatrix();
    const std::vector<float> &density = pattern.getLocalDisagreementDensityTable();

    double shape_weight = 0, empty_weight = 0;              // in-shape pixels, and the unfilled ones among them
    double filled_weight = 0, weighted_overlap = 0;          // filled pixels, and their overlap
    double filled_in_shape_weight = 0, weighted_disagreement = 0;
    int filled_count = 0, filled_in_shape_count = 0;

    for (int i = 0; i < x_size; i++) {
        const uint8_t *filled_row = number_of_times_filled.data() + cellIndex(i, 0);
        const uint8_t *shape_row = shape_matrix[i].data();
        const float *density_row = density.data() + cellIndex(i, 0);
        for (int j = 0; j < y_size; j++) {
            const int times_filled = filled_row[j];
            const bool is_in_shape = shape_row[j] != 0;
            if (times_filled == 0 && !is_in_shape) { continue; }

            const double weight = density_row[j];
            if (is_in_shape) {
                shape_weight += weight;
                if (times_filled == 0) {
                    empty_weight += weight;
                    continue;
                }
            }
            filled_count++;
            filled_weight += weight;
            weighted_overlap += (times_filled - 1) * weight;
            if (is_in_shape) {
                filled_in_shape_count++;
                filled_in_shape_weight += weight;
                weighted_disagreement += (1 - directorAgreementInShape(i, j)) * weight;
            }
        }
    }

    empty_spots = shape_weight > 0 ? empty_weight / shape_weight : 1;
    // Filled pixels that all have zero weight are not penalised at all.
    average_overlap = filled_count == 0 ? 1 : (filled_weight > 0 ? weighted_overlap / filled_weight : 0);
    if (filled_in_shape_count > 0) {
#ifdef DISAGREEMENT_ANGULAR
        average_angular_director_disagreement = total_angular_director_disagreement / (double) filled_in_shape_count;
#endif
        average_director_disagreement =
                filled_in_shape_weight > 0 ? weighted_disagreement / filled_in_shape_weight : 0;
    } else {
        average_director_disagreement = 1;
    }
}

void QuantifiedConfig::evaluate() {
#ifdef TIMING
    auto t1 = std::chrono::high_resolution_clock::now();
#endif
    setup();
    fillWithPaths(*this);
    if (desired_pattern.get().isLocalDisagreementDensityProvided()) {
        calculateWeightedDisagreementTerms();
    } else {
        empty_spots = calculateEmptySpots();
        average_overlap = calculateAverageOverlap();
        average_director_disagreement = calculateDirectorDisagreement();
    }

    paths_number = (double) getSequenceOfPaths().size();
    path_multiplier = fmax(pow(paths_number, getPathsPower()), 1);

    disagreement_norm = getEmptySpotWeight() + getOverlapWeight() + getDirectorWeight();
    if (disagreement_norm <= 0) {
        throw std::runtime_error("Sum of disagreement weights must be positive.");
    }

    empty_spot_disagreement = getEmptySpotWeight() * pow(empty_spots, getEmptySpotPower()) / disagreement_norm;
    overlap_disagreement = getOverlapWeight() * pow(average_overlap, getOverlapPower()) / disagreement_norm;
    director_disagreement =
            getDirectorWeight() * pow(average_director_disagreement, getDirectorPower()) / disagreement_norm;

    disagreement = empty_spot_disagreement + overlap_disagreement + director_disagreement;

    total_disagreement = disagreement * path_multiplier;
#ifdef TIMING
    time_t end_time;
    time(&end_time);
    auto t2 = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double, std::milli> ms = t2 - t1;
    double ns_per_pix =
            1000000 * ms.count() / (desired_pattern.get().getDimensions()[0] * desired_pattern.get().getDimensions()[1]);
    std::cout << "Iteration duration: " << ms.count() << " ms (" << ns_per_pix << " ns/pix)" << std::endl;
    throw std::runtime_error("Timing finished.");
#endif
}

void QuantifiedConfig::printDisagreement() const {
    std::stringstream stream;

    double empty_spot_ratio = empty_spot_disagreement / disagreement * 100;
    double overlap_ratio = overlap_disagreement / disagreement * 100;
    double director_ratio = director_disagreement / disagreement * 100;

    stream << std::setprecision(3);

    stream << std::endl;
    stream << "Disagreement " << disagreement * path_multiplier << std::endl;
    stream << "\tType \t\tValue \tDisagreement \tPercentage" << std::endl;
    stream << "\tCoverage\t" << (1 - empty_spots) * 100 << "%\t" << empty_spot_disagreement << "\t"
           << empty_spot_ratio << std::endl;
    stream << "\tOverlap\t\t" << average_overlap * 100 << "%\t" << overlap_disagreement << "\t"
           << overlap_ratio << std::endl;
    stream << "\tDirector\t" << average_director_disagreement << "\t" << director_disagreement
           << "\t" << director_ratio << std::endl;
#ifdef DISAGREEMENT_ANGULAR
    stream << "\tAngle disagreement\t" << average_angular_director_disagreement * 180 / M_PI << "°" << std::endl;
#endif
    stream << "\n\tPaths\t" << paths_number << std::endl;
    stream << "\tPaths multiplier\t" << path_multiplier << std::endl;

    std::cout << stream.str() << std::endl;
}

FillingConfig QuantifiedConfig::getConfig() const {
    return *this;
}

double QuantifiedConfig::getDisagreement() const {
    if (total_disagreement == DBL_MAX) {
        throw std::runtime_error("Disagreement of a pattern is equal to DBL_MAX. Most likely the pattern has"
                                 "not been evaluated before retrieving disagreement.");
    }
    return total_disagreement;
}

DesiredPattern QuantifiedConfig::getDesiredPattern() const {
    return desired_pattern;
}


FilledPattern QuantifiedConfig::getFilledPattern() const {
    return *this;
}

double QuantifiedConfig::getDisagreement(int seeds, int threads, bool is_disagreement_details_printed,
                                         double disagreement_percentile) {
    std::vector<double> disagreements(seeds);
    omp_set_num_threads(threads);
#pragma omp parallel for schedule(dynamic, 1)
    for (int i = 0; i < seeds; i++) {
        QuantifiedConfig current_config(*this, i);
        current_config.evaluate();
        disagreements[i] = current_config.getDisagreement();
    }

    if (is_disagreement_details_printed) {
        std::cout << "Mean " << mean(disagreements) << ", standard deviation " << standardDeviation(disagreements)
                  << ", noise " << standardDeviation(disagreements) / mean(disagreements) << std::endl;
    }
    std::sort(disagreements.begin(), disagreements.end());
    int return_index = disagreements.size() * (1 - disagreement_percentile);
    return disagreements[return_index];
}

double QuantifiedConfig::averagedFillDensity(const veci &position, int averaging_radius) const {
    int x_size = desired_pattern.get().getDimensions()[0];
    int y_size = desired_pattern.get().getDimensions()[1];

    int target_count = 0;
    int filling_count = 0;
    int tracked_pixels = 0;
    for (int x = position[0] - averaging_radius; x <= position[0] + averaging_radius; x++) {
        if (x < 0 || x >= x_size) {
            continue;
        }
        for (int y = position[1] - averaging_radius; y <= position[1] + averaging_radius; y++) {
            if (y < 0 || y >= y_size) {
                continue;
            }
            target_count += desired_pattern.get().getShapeMatrix()[x][y];
            filling_count += number_of_times_filled[cellIndex(x, y)];
            tracked_pixels++;
        }
    }
    return (double) (filling_count - target_count) / (double) tracked_pixels;
}

std::vector<double> QuantifiedConfig::sampleFillDensities(uint16_t sample_count, int averaging_radius) const {
    int x_size = desired_pattern.get().getDimensions()[0];
    int y_size = desired_pattern.get().getDimensions()[1];

    std::mt19937 random_engine(getSeed());
    std::uniform_int_distribution x_distribution(0, x_size - 1);
    std::uniform_int_distribution y_distribution(0, y_size - 1);

    std::vector<double> sampled_fill_densities;
    sampled_fill_densities.reserve(sample_count);
    for (int i = 0; i < sample_count; i++) {
        veci position = {x_distribution(random_engine), y_distribution(random_engine)};
//        if (!desired_pattern.get().isInShape(position)) {
//            i--;
//            continue;
//        }
        double fill_density = averagedFillDensity(position, averaging_radius);
        sampled_fill_densities.emplace_back(fill_density);
    }
    return sampled_fill_densities;
}


std::vector<QuantifiedConfig> QuantifiedConfig::findBestSeeds(int seeds, int threads) {
    std::vector<QuantifiedConfig> configs_with_various_seeds;
    std::vector<std::pair<double, unsigned int>> disagreements(seeds);

    omp_set_num_threads(threads);
#pragma omp parallel for schedule(dynamic, 1)
    for (int i = 0; i < seeds; i++) {
        QuantifiedConfig current_config(*this, i);
        current_config.evaluate();
        disagreements[i] = {current_config.getDisagreement(), i};
    }

    std::sort(disagreements.begin(), disagreements.end(), [](auto &left, auto &right) {
        return (left.first < right.first);
    });
    int number_of_layers = getNumberOfLayers();

    std::vector<QuantifiedConfig> configs_to_export;
    configs_to_export.reserve(number_of_layers);
    for (int i = 0; i < number_of_layers; i++) {
        configs_to_export.emplace_back(*this, disagreements[i].second);
    }
#pragma omp parallel for schedule(dynamic, 1)
    for (int i = 0; i < number_of_layers; i++) {
        configs_to_export[i].evaluate();
    }
    return configs_to_export;
}

std::vector<std::vector<double>> QuantifiedConfig::localDisagreementGrid() {
    int x_size = desired_pattern.get().getDimensions()[0];
    int y_size = desired_pattern.get().getDimensions()[1];

    std::vector<std::vector<double>> disagreement_grid;
    for (int i = 0; i < x_size; i++) {
        std::vector<double> disagreement_row;
        for (int j = 0; j < y_size; j++) {
            double local_disagreement = 0;
            if (desired_pattern.get().getShapeMatrix()[i][j] == 1 && number_of_times_filled[cellIndex(i, j)] == 0) {
                local_disagreement +=
                        getEmptySpotWeight() * getEmptySpotPower() * pow(empty_spots, getEmptySpotPower() - 1);
            }
            if (number_of_times_filled[cellIndex(i, j)] > 1) {
                int local_overlap = number_of_times_filled[cellIndex(i, j)] - 1;
                local_disagreement +=
                        getOverlapWeight() * getOverlapPower() * pow(average_overlap, getOverlapPower() - 1) *
                        local_overlap;
            }
            if (number_of_times_filled[cellIndex(i, j)] > 0) {
                double local_director_disagreement = 1 - localDirectorAgreement(i, j);
                local_disagreement +=
                        getDirectorWeight() * getDirectorPower() *
                        pow(average_director_disagreement, getDirectorPower() - 1) *
                        local_director_disagreement;
            }

            local_disagreement *= path_multiplier;
            disagreement_row.emplace_back(local_disagreement);
        }
        disagreement_grid.emplace_back(disagreement_row);
    }
    return disagreement_grid;
}

const std::vector<unsigned int> &QuantifiedConfig::getDirectorDisagreementDistribution() const {
    return director_disagreement_distribution;
}


