// Copyright (c) 2022-2025, Michał Zmyślony, mlz22@cam.ac.uk.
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
// Created by Michał Zmyślony on 21/11/2022.
//

#include <boost/filesystem/path.hpp>
#include <utility>
#include <chrono>
#include <omp.h>
#include <iostream>
#include <string>
#include <iomanip>
#include <chrono>

#include "bayesian_optimisation.h"
#include "vector_slicer_config.h"
#include "pattern/path_sorting/nearest_neighbour.h"
#include "pattern/path_sorting/seed_line.h"
#include "pattern/importing_and_exporting/open_files.h"
#include "pattern/importing_and_exporting/exporting.h"
#include "pattern/auxiliary/progress_bar.h"
#include "pattern/simulation/configuration_reading.h"
#include "dataset.hpp"

namespace fs = boost::filesystem;

using vecd = std::vector<double>;
using veci = std::vector<int>;

using pattern = std::vector<std::vector<coord_d>>;


BayesianOptimisation::BayesianOptimisation(QuantifiedConfig problem, bayesopt::Parameters parameters, int dims) :
        ContinuousModel(dims, std::move(parameters)),
        dims(dims),
        problem(std::move(problem)),
        threads(problem.getThreads()),
        seeds(problem.getOptimisationSeeds()),
        begin(std::chrono::steady_clock::now()),
        is_disagreement_details_printed(problem.isDisagreementDetailsPrinted()),
        disagreement_percentile(problem.getAgreementPercentile()),
        is_collision_radius_optimised(problem.isCollisionRadiusOptimised()),
        is_repulsion_angle_optimised(problem.isRepulsionAngleOptimised()),
        is_repulsion_magnitude_optimised(problem.isRepulsionMagnitudeOptimised()),
        is_starting_point_separation_optimised(problem.isStartingPointSeparationOptimised()) {
    relearning_iteration_limit = this->problem.getRelearningIterationLimit();
}


double BayesianOptimisation::evaluateSample(const vectord &x_in) {
    if (x_in.size() != dims) {
        std::cerr << "ERROR: This only works for " << dims << "D inputs." << std::endl
                  << "ERROR: Using only first " << dims << " components." << std::endl;
    }

    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    problem = QuantifiedConfig(problem, x_in);
    double disagreement = problem.getDisagreement(seeds, threads, is_disagreement_details_printed,
                                                  disagreement_percentile);
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    evaluation_time_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count();
    return disagreement;
}

void
BayesianOptimisation::showProgress(int current_step, int max_step, int steps_from_improvement, int steps_threshold,
                                   int step_offset) {
    double min_value = getValueAtMinimum();
    vectord best_configuration = bayesopt::ContinuousModel::remapPoint(getData()->getPointAtMinimum());
    vecd vector_configuration(best_configuration.begin(), best_configuration.end());

    std::stringstream suffix_stream;
    suffix_stream << std::setprecision(3) << "Minimal disagreement: " << min_value << ", at:";
    if (is_collision_radius_optimised) {
        suffix_stream << " ColRad " << vector_configuration.back() << ";";
        vector_configuration.pop_back();
    }
    if (is_starting_point_separation_optimised) {
        suffix_stream << " Sep " << vector_configuration.back() << ";";
        vector_configuration.pop_back();
    }
    if (is_repulsion_magnitude_optimised) {
        suffix_stream << " Rep " << vector_configuration.back() << ";";
        vector_configuration.pop_back();
    }
    if (is_repulsion_angle_optimised) {
        suffix_stream << " RepAng " << vector_configuration.back() << ";";
        vector_configuration.pop_back();
    }
    suffix_stream << ". Steps since improvement: " << steps_from_improvement;
    if (steps_threshold > 0) {
        suffix_stream << "/" << steps_threshold;
    }

    std::string suffix = suffix_stream.str();
    current_step += step_offset;
    if (max_step > 0) {
        max_step += step_offset;
    }
    showProgressBase(current_step, max_step, steps_from_improvement, steps_threshold, begin,
                     std::chrono::steady_clock::now(), suffix);
}

std::vector<std::vector<double>>
stack(const std::vector<std::vector<double>> &target, const std::vector<double> &values) {
    std::vector<std::vector<double>> result;
    if (target.empty()) {
        for (double value: values) {
            result.emplace_back(std::vector<double>{value});
        }
    } else {
        for (const std::vector<double> &base: target) {
            for (double value: values) {
                std::vector<double> new_value = base;
                new_value.emplace_back(value);
                result.emplace_back(new_value);
            }
        }
    }
    return result;
}


void BayesianOptimisation::evaluateGuesses(const std::vector<std::vector<double>> &fixed_guesses) {
    for (const std::vector<double> &guess: fixed_guesses) {
        vectord x_sample(guess.size());
        for (int i = 0; i < guess.size(); i++) {
            x_sample[i] = guess[i];
        }
        stepOptimization(x_sample);
    }
}

void BayesianOptimisation::optimizeControlled(vectord &x_out, int max_steps, int max_constant_steps,
                                              const std::vector<std::vector<double>> &fixed_guesses) {
    std::cout << "Evaluating the pattern for initial samples." << std::endl;
    initializeOptimization();
    evaluateGuesses(fixed_guesses);
    if (max_steps <= 0 && max_constant_steps <= 0) {
        throw std::runtime_error(
                "Optimisation incorrectly set up. At least one of number_of_iterations or "
                "number_of_improvement_iterations needs to be greater than zero.");
    }
    int steps_since_improvement = 0;
    int i = 0;
    while (true) {
        double minimal_disagreement = getValueAtMinimum();
        // Relearning is by far the most expensive part of a step and grows with the number of samples, so it can be
        // switched off once enough iterations have been done.
        if (relearning_iteration_limit > 0 && static_cast<int>(mCurrentIter) >= relearning_iteration_limit) {
            mParameters.n_iter_relearn = 0;
        }
        stepOptimization();
        vectord best_configuration = bayesopt::ContinuousModel::remapPoint(getData()->getPointAtMinimum());
        double current_disagreement = getData()->getLastSampleY();
        if (current_disagreement < minimal_disagreement) {
            steps_since_improvement = 0;
        }
        showProgress(i, max_steps, steps_since_improvement,
                     max_constant_steps, (int) mParameters.n_init_samples);
        x_out = bayesopt::ContinuousModel::remapPoint(getData()->getPointAtMinimum());
        steps_since_improvement++;

        if (max_constant_steps > 0 && steps_since_improvement > max_constant_steps) {
            std::cout
                    << "\rSteps since last improvement of the disagreement exceeded after " << mCurrentIter
                    << " steps. Finishing optimisation."
                    << std::endl;
            break;
        } else if (current_disagreement == 0) {
            std::cout << "\rIdeal filling found after " << mCurrentIter << " steps. Finishing optimisation."
                      << std::endl;
            break;
        }
        i++;
        if (max_steps > 0 && i >= max_steps) {
            break;
        }
    }
    x_out = getFinalResult();
}

long BayesianOptimisation::getEvaluationTimeNs() const {
    return evaluation_time_ns;
}


void createDirectory(const fs::path &path) {
    if (!fs::exists(path)) {
        fs::create_directory(path);
    }
}

void exportConfigList(const std::vector<QuantifiedConfig> &configs, const fs::path &path, int number_of_configs) {
    std::vector<FillingConfig> filling_configs;

    for (int i = 0; i < number_of_configs; i++) {
        filling_configs.push_back(configs[i].getConfig());
    }
    exportConfigList(filling_configs, path);
}

fs::path
createPathWithExtension(const std::string &directory, const std::string &filename, const std::string &extension) {
    fs::path directory_path = directory;
    createDirectory(directory_path);
    fs::path joined_path = directory_path / filename;
    joined_path += extension;
    return joined_path;
}

fs::path createTxtPath(const std::string &directory, const std::string &filename) {
    return createPathWithExtension(directory, filename, ".txt");
}

fs::path createCsvPath(const std::string &directory, const std::string &filename) {
    return createPathWithExtension(directory, filename, ".csv");
}

/**
 * Sorts paths from a pattern, using either vector or director sorting using either nearest neighbour or seed-line
 * ordering.
 * @param pattern
 * @param start coordinates where from the sorting should start from. Is overwritten by last position of the last path in sequence.
 * @return
 */
std::vector<Path> sort_paths(const FilledPattern &pattern, coord &start) {
    int sorting_method = pattern.desired_pattern.get().getSortingMethod();
    std::vector<Path> sorted_paths;
    switch (sorting_method) {
        case SORT_NEAREST_NEIGHBOUR:
            sorted_paths = nearestNeighbourSort(pattern, start);
            break;
        case SORT_SEED_LINE:
            sorted_paths = seedLineSort(pattern, start);
            break;
        default:
            throw std::runtime_error("ERROR: Unrecognised path sorting method.");
    }

    // Update for use in next layer.
    // TODO Fix the use of coord_d in both sorting methods.
    start = coord(sorted_paths.back().endPoint());
    return sorted_paths;
}

/// Extracts position sequences from path sequence. The positions are the exact (non-integer) positions the paths were
/// propagated through, in the printing direction.
std::vector<std::vector<coord_d>> extract_coordinates(const std::vector<Path> &paths) {
    std::vector<std::vector<coord_d>> position_sequences;
    position_sequences.reserve(paths.size());
    for (auto &path: paths) {
        position_sequences.emplace_back(path.getPositionSequence());
    }
    return position_sequences;
}

/// Extracts local print diameter sequences from path sequence.
std::vector<std::vector<double>> extract_widths(const std::vector<Path> &paths) {
    std::vector<std::vector<double>> width_sequence;
    width_sequence.reserve(paths.size());
    for (auto &path: paths) {
        width_sequence.emplace_back(path.getWidthSequence());
    }
    return width_sequence;
}

/// Extracts overlap sequence from path sequence.
std::vector<std::vector<double>> extract_overlap(const std::vector<Path> &paths) {
    std::vector<std::vector<double>> overlap_sequence;
    overlap_sequence.reserve(paths.size());
    for (auto &path: paths) {
        overlap_sequence.emplace_back(path.getOverlap());
    }
    return overlap_sequence;
}


void exportPatterns(const std::vector<QuantifiedConfig> &patterns, const fs::path &pattern_path,
                    const Simulation &simulation) {
    fs::path results_directory = pattern_path / "results";

    fs::path output_directory = OUTPUT_PATH;
    createDirectory(output_directory);
    std::string pattern_name = pattern_path.filename().string();

    fs::path generated_paths_directory = createCsvPath(PATHS_EXPORT_PATH, pattern_name);
    fs::path matrices_directory = createCsvPath(FILLED_MATRIX_EXPORT_PATH, pattern_name);
    fs::path best_config_directory = createTxtPath(CONFIG_EXPORT_PATH, pattern_name);
    fs::path overlap_directory = createCsvPath(OVERLAP_EXPORT_PATH, pattern_name);
    fs::path seed_directory = createCsvPath(SEED_EXPORT_PATH, pattern_name);
    fs::path bucketed_disagreement = createCsvPath(DISAGREEMENT_BUCKETS_PATH, pattern_name);
//    fs::path sampled_densities = createCsvPath(SAMPLED_DENSITY, pattern_name);

    std::vector<pattern> sorted_patterns;
    std::vector<std::vector<std::vector<double>>> sorted_overlaps;
    std::vector<std::vector<std::vector<double>>> sorted_widths;
    const bool export_widths = patterns[0].getFilledPattern().desired_pattern.get().isLocalPathDensityProvided();
    double print_diameter = patterns[0].getFilledPattern().getPrintRadius() * 2;
    int number_of_layers = patterns[0].getNumberOfLayers();

    coord starting_coordinates = {0, 0};
    for (int i = 0; i < number_of_layers; i++) {
        FilledPattern pattern = patterns[i].getFilledPattern();
        pattern.updatePathsOverlap();
        std::vector<Path> sorted_paths = sort_paths(pattern, starting_coordinates);

        sorted_patterns.emplace_back(extract_coordinates(sorted_paths));
        sorted_overlaps.emplace_back(extract_overlap(sorted_paths));
        if (export_widths) { sorted_widths.emplace_back(extract_widths(sorted_paths)); }
    }

    exportConfigList(patterns, best_config_directory, number_of_layers);
    patterns[0].getFilledPattern().exportFilledMatrix(matrices_directory);
    std::vector<coord> seeds = patterns[0].getFilledPattern().getSeedCoordinates();
    exportCoordVector(seeds, seed_directory);
    exportPathSequence(sorted_patterns, generated_paths_directory, pattern_name, print_diameter, simulation);
    exportOverlap(sorted_overlaps, overlap_directory, pattern_name, print_diameter, simulation);
    if (export_widths) {
        fs::path widths_directory = createCsvPath(WIDTHS_EXPORT_PATH, pattern_name);
        exportWidths(sorted_widths, widths_directory, pattern_name, print_diameter, simulation);
    }
    exportRowToFile(patterns[0].getDirectorDisagreementDistribution(), bucketed_disagreement);
}

QuantifiedConfig
bayesianOptimisationCore(const DesiredPattern &desired_pattern, FillingConfig filling_config,
                         const Simulation &simulation,
                         bayesopt::Parameters optimisation_parameters, int dims, double &filling_duration_ns) {

    QuantifiedConfig pattern(desired_pattern, filling_config, simulation);
    BayesianOptimisation pattern_optimisation(pattern, std::move(optimisation_parameters), dims);

    double print_radius = filling_config.getPrintRadius();
    vecd lower_bound_vector;
    vecd upper_bound_vector;
    vecd best_config_vector;

    // Vector of vectors of normalised optimisation parameters.
    std::vector<std::vector<double>> fixed_guesses;

    if (pattern.isCollisionRadiusOptimised()) {
        lower_bound_vector.emplace_back(0);
        best_config_vector.emplace_back(filling_config.getTerminationRadius());
        upper_bound_vector.emplace_back(print_radius + 1);
        fixed_guesses = stack(fixed_guesses, {0, 1 - 1 / print_radius});
    }
    if (pattern.isStartingPointSeparationOptimised()) {
        double min_separation = print_radius * 1.6;
        double max_separation = print_radius * 3;
        lower_bound_vector.emplace_back(min_separation);
        best_config_vector.emplace_back(filling_config.getSeedSpacing());
        upper_bound_vector.emplace_back(max_separation);
        double normalised_double_spacing = (print_radius * 2 - min_separation) / (max_separation - min_separation);
        double normalised_double_one_spacing =
                (print_radius * 2 + 1 - min_separation) / (max_separation - min_separation);
        fixed_guesses = stack(fixed_guesses, {normalised_double_spacing, normalised_double_one_spacing});
    }
    if (pattern.isRepulsionMagnitudeOptimised()) {
        lower_bound_vector.emplace_back(0);
        best_config_vector.emplace_back(filling_config.getRepulsion());
        upper_bound_vector.emplace_back(2);
        fixed_guesses = stack(fixed_guesses, {0, 0.25});
    }
    if (pattern.isRepulsionAngleOptimised()) {
        lower_bound_vector.emplace_back(0);
        best_config_vector.emplace_back(filling_config.getRepulsionAngle());
        upper_bound_vector.emplace_back(M_PI / 2);
        fixed_guesses = stack(fixed_guesses, {0, 1});
    }

    std::reverse(lower_bound_vector.begin(), lower_bound_vector.end());
    std::reverse(upper_bound_vector.begin(), upper_bound_vector.end());
    std::reverse(best_config_vector.begin(), best_config_vector.end());
    vectord best_config(dims);
    vectord lower_bound(dims);
    vectord upper_bound(dims);
    for (int i = 0; i < dims; i++) {
        lower_bound[i] = lower_bound_vector[i];
        upper_bound[i] = upper_bound_vector[i];
        best_config[i] = best_config_vector[i];
    }

    pattern_optimisation.setBoundingBox(lower_bound, upper_bound);
    int max_iterations = pattern.getTotalIterations();
    int max_iterations_without_improvement = pattern.getImprovementIterations();
    const auto optimisation_start = std::chrono::steady_clock::now();
    // Splits the wall time of the optimisation into evaluating samples (parallel) and the optimiser's own work (serial).
    const auto print_timing = [&]() {
        const double total_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - optimisation_start).count();
        const double evaluation_s = static_cast<double>(pattern_optimisation.getEvaluationTimeNs()) * 1e-9;
        const double overhead_s = total_s - evaluation_s;
        const double percent = total_s > 0 ? 100 * overhead_s / total_s : 0;
        std::cout << std::endl << std::fixed << std::setprecision(3)
                  << "Optimisation time " << total_s << " s: evaluating samples " << evaluation_s
                  << " s, optimiser overhead " << overhead_s << " s (" << std::setprecision(1) << percent << "%)"
                  << std::defaultfloat << std::endl;
    };
    try {
        pattern_optimisation.optimizeControlled(best_config, max_iterations, max_iterations_without_improvement,
                                                fixed_guesses);
    } catch (std::runtime_error &error) {
        if (error.what() == std::string("nlopt failure")) {
            std::cout << std::endl;
            std::cout << "WARNING: NLOPT failure during bayesian optimisation. Returned solution may not be optimal."
                      << std::endl;
            print_timing();
            return {pattern, best_config};
        } else {
            throw error;
        }
    }
    print_timing();
    filling_duration_ns = (double) pattern_optimisation.getEvaluationTimeNs();
    return {pattern, best_config};
}

QuantifiedConfig bayesianOptimisation(
        const DesiredPattern &desired_pattern, FillingConfig filling_config,
        const Simulation &simulation, std::string pattern_name) {

    QuantifiedConfig best_pattern(desired_pattern, filling_config, simulation);

    fs::path optimisation_log_path = createTxtPath(LOGS_EXPORT_PATH, pattern_name);
    fs::path optimisation_save_path = createTxtPath(OPTIMISATION_EXPORT_PATH, pattern_name);

    bayesopt::Parameters parameters;
    parameters.random_seed = 0;
    parameters.n_init_samples = 20;
    const std::string &learning_method = best_pattern.getLearningMethod();
    parameters.l_type = learning_method == "empirical" ? L_EMPIRICAL : learning_method == "fixed" ? L_FIXED : L_MCMC;
    parameters.force_jump = best_pattern.getRelearningIterations();
    parameters.n_iter_relearn = best_pattern.getRelearningIterations();
    parameters.noise = best_pattern.getNoise();
    parameters.n_inner_iterations = 100;
    std::cout << "Model learning: " << learning_method << ", every " << best_pattern.getRelearningIterations()
              << " iterations";
    if (best_pattern.getRelearningIterationLimit() > 0) {
        std::cout << ", stopping after " << best_pattern.getRelearningIterationLimit() << " iterations";
    }
    std::cout << "." << std::endl;

    parameters.load_save_flag = 2;
    parameters.save_filename = optimisation_save_path.string();

    parameters.verbose_level = best_pattern.getPrintVerbose();
    parameters.log_filename = optimisation_log_path.string();

    int dims = (int) best_pattern.isRepulsionAngleOptimised() +
               (int) best_pattern.isRepulsionMagnitudeOptimised() +
               (int) best_pattern.isCollisionRadiusOptimised() +
               (int) best_pattern.isStartingPointSeparationOptimised();

    double filling_duration_ns = 0;
    if (dims == 0) {
        std::cout << "No parameter was chosen for optimisation. Optimising only over seeds. \n"
                     "You can enable optimisation_parameters in bayesian_configuration.cfg" << std::endl;
    } else {
        best_pattern = bayesianOptimisationCore(desired_pattern, filling_config, simulation,
                                                parameters, dims, filling_duration_ns);
    }

    return best_pattern;
}

std::vector<QuantifiedConfig> optimisation(
        const DesiredPattern &desired_pattern, FillingConfig filling_config,
        const Simulation &simulation, const fs::path &pattern_path, bool is_bayesian_optimisation_enabled
        ) {
    std::cout << "\n\nCurrent directory: " << pattern_path << std::endl;
    std::string pattern_name = pattern_path.filename().string();

    QuantifiedConfig best_pattern(desired_pattern, filling_config, simulation);
    if (is_bayesian_optimisation_enabled) {
        best_pattern = bayesianOptimisation(desired_pattern, filling_config, simulation, pattern_name);
    }

    std::vector<QuantifiedConfig> best_fills = best_pattern.findBestSeeds(best_pattern.getFinalSeeds(),
                                                                          best_pattern.getThreads());

    exportPatterns(best_fills, pattern_path, simulation);

    best_fills[0].getConfig().printConfig();
    best_fills[0].printDisagreement();
    return best_fills;
}

void setupDirectories(const fs::path &pattern_path) {
    createDirectory(pattern_path.parent_path().parent_path() / "output");
    createDirectory(LOGS_EXPORT_PATH);
    createDirectory(OPTIMISATION_EXPORT_PATH);
}


void optimisePattern(const fs::path &pattern_path, bool is_default_used, bool is_bayesian_optimisation_enabled) {
    setupDirectories(pattern_path);
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    Simulation simulation(pattern_path, is_default_used);
    fs::path initial_config_path = pattern_path / "config.txt";
    FillingConfig initial_config(initial_config_path);

    DesiredPattern desired_pattern = openPatternFromDirectory(pattern_path,
                                                              simulation.getThreads(), simulation);

    optimisation(desired_pattern, initial_config, simulation, pattern_path, is_bayesian_optimisation_enabled);
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    double total_time = static_cast<double>(std::chrono::duration_cast<std::chrono::milliseconds>(end - begin).count());

    std::cout << std::fixed;
    std::cout << std::setprecision(3);
    std::cout << "Execution time " << total_time / 1000 << " s" << std::endl;
}

void optimisePattern(const fs::path &pattern_path, bool is_default_used) {
    optimisePattern(pattern_path, is_default_used, true);
}


void fillPattern(const fs::path &pattern_path, const fs::path &config_path) {
    std::cout << "\n\nCurrent directory: " << pattern_path << std::endl;

    Simulation simulation(pattern_path, true);
    std::vector<FillingConfig> optimised_configs = readMultiSeedConfig(config_path);
    DesiredPattern desired_pattern = openPatternFromDirectory(pattern_path,
                                                              simulation.getThreads(), simulation);
    std::vector<QuantifiedConfig> filled_configs;
    for (int i = 0; i < 10; i++) {
        filled_configs.emplace_back(desired_pattern, optimised_configs[i], simulation);
    }

    int threads = simulation.getThreads();
    omp_set_num_threads(threads);
#pragma omp parallel for schedule(dynamic, 1)
    for (int i = 0; i < filled_configs.size(); i++) {
        filled_configs[i].evaluate();
    }
    filled_configs[0].getConfig().printConfig();
    filled_configs[0].printDisagreement();
    exportPatterns(filled_configs, pattern_path, simulation);
    std::cout << "Pattern filled." << std::endl;
}

void optimisePatternSeeds(const fs::path &pattern_path, const fs::path &config_path, int seeds) {
    std::cout << "\n\nCurrent directory: " << pattern_path << std::endl;

    Simulation simulation(pattern_path, true);
    FillingConfig optimised_config = readMultiSeedConfig(config_path)[0];
    DesiredPattern desired_pattern = openPatternFromDirectory(pattern_path, simulation.getThreads(), simulation);
    QuantifiedConfig best_pattern(desired_pattern, optimised_config, simulation);

    std::vector<QuantifiedConfig> best_fills = best_pattern.findBestSeeds(seeds, best_pattern.getThreads());

    exportPatterns(best_fills, pattern_path, simulation);
    best_fills[0].getConfig().printConfig();
    best_fills[0].printDisagreement();
    std::cout << "Pattern filled." << std::endl;
}

void variableWidthOptimisation(const fs::path &pattern_path, int seeds) {
    std::cout << "\n\nCurrent directory: " << pattern_path << std::endl;

    Simulation simulation(pattern_path, true);
    simulation.setOverlapWeight(simulation.getEmptySpotWeight() / 1000);
    fs::path config_path = pattern_path / "config.txt";
    FillingConfig optimised_config(config_path);
    optimised_config.convertToVariableWidth();

    DesiredPattern desired_pattern = openPatternFromDirectory(pattern_path, simulation.getThreads(), simulation);
    QuantifiedConfig best_pattern(desired_pattern, optimised_config, simulation);

    std::vector<QuantifiedConfig> best_fills = best_pattern.findBestSeeds(seeds, best_pattern.getThreads());

    exportPatterns(best_fills, pattern_path, simulation);
    best_fills[0].getConfig().printConfig();
    best_fills[0].printDisagreement();
    std::cout << "Pattern filled." << std::endl;
}


void recalculateBestConfig(const fs::path &pattern_path) {
    std::string pattern_name = pattern_path.filename().string();
    fs::path config_path =
            pattern_path.parent_path().parent_path() / "output" / "best_configs" / (pattern_name + ".txt");
    fillPattern(pattern_path, config_path);
}