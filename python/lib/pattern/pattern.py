#  Copyright (c) 2023-2025, Michał Zmyślony, mlz22@cam.ac.uk.
#
#  Please cite Michał Zmyślony and Dr John Biggins if you use any part of this code in work you publish or distribute.
#
#  This file is part of Vector Slicer.
#
#  Vector Slicer is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
#  License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
#  later version.
#
#  Vector Slicer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
#  implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General
#  Public License for more details.
#
#  You should have received a copy of the GNU General Public License along with Vector Slicer.
#  If not, see <https://www.gnu.org/licenses/>.

"""
Base class defining pattern operations and input file generation together with plotting the input files.
"""

from copy import copy
import math
import numpy as np
import time
import os
import matplotlib.pyplot as plt
import matplotlib.colors as colors
import matplotlib as mpl
from mpl_toolkits.axes_grid1 import make_axes_locatable

from lib.director.director import Director
from lib.director.basic import uniaxial_alignment
from lib.project_paths import get_plot_output_directory
from lib.shape.shape import Shape
from lib.shape.basic import regular_hexagon, square, regular_triangle
from lib import project_paths


def refine_low_magnitude_splay(shape_grid, theta_grid, splay):
    splay_magnitude = np.linalg.norm(splay, axis=2)
    x_vector = np.where(shape_grid, np.cos(theta_grid), 0)
    y_vector = np.where(shape_grid, np.sin(theta_grid), 0)
    director = np.stack([x_vector, y_vector], axis=2)

    return np.where(
        np.logical_and(splay_magnitude[..., None] < 0.001, shape_grid[..., None]),
        director * (splay_magnitude[..., None] + 0.001),
        splay)


def plot_pattern(shape_grid, mesh, theta_grid, shape: Shape, splay, filename=None,
                 is_splay_shown=False, is_labels_shown=False, is_director_shown=True):
    mpl.rcParams.update({'font.size': 8})
    refine_low_magnitude_splay(shape_grid, theta_grid, splay)
    fig = plt.figure(figsize=[4, 3], dpi=450)

    x_min = mesh[:, :, 0].min()
    x_max = mesh[:, :, 0].max()
    y_min = mesh[:, :, 1].min()
    y_max = mesh[:, :, 1].max()

    x_len = x_max - x_min
    y_len = y_max - y_min

    if x_len > y_len:
        streamplot_density = [1, float(y_len) / float(x_len)]
    else:
        streamplot_density = [float(x_len) / float(y_len), 1]

    discrete_colormap = mpl.colors.ListedColormap(["white", "lightgray"])
    colormap_bounds = mpl.colors.BoundaryNorm([0, 0.5], discrete_colormap.N)

    local_shape_grid = copy(shape_grid)
    ax = plt.gca()
    ax.imshow(np.transpose(local_shape_grid),
              extent=[shape.x_min, shape.x_max, shape.y_min, shape.y_max],
              origin="lower", cmap=discrete_colormap, norm=colormap_bounds, rasterized=True,
              zorder=0)

    ax.set_aspect('equal')
    divider = make_axes_locatable(ax)
    # cax = divider.append_axes("right", size="5%", pad=0.05)
    # plt.colorbar(ticks=np.arange(2), label="", cax=cax)
    dx = (x_max - x_min) * 0.02
    dy = (y_max - y_min) * 0.02
    ax.set_xlim(x_min - dx, x_max + dx)
    ax.set_ylim(y_min - dy, y_max + dy)

    x_mesh = np.linspace(x_min, x_max, shape_grid.shape[0], endpoint=True)
    y_mesh = np.linspace(y_min, y_max, shape_grid.shape[1], endpoint=True)
    x_vector = np.where(shape_grid, np.cos(theta_grid), 0)
    y_vector = np.where(shape_grid, np.sin(theta_grid), 0)

    refined_splay = refine_low_magnitude_splay(shape_grid, theta_grid, splay)
    splay_norm = np.linalg.norm(refined_splay, axis=2)

    if is_director_shown:
        ax.streamplot(x_mesh,
                      y_mesh,
                      x_vector.transpose(),
                      y_vector.transpose(),
                      density=streamplot_density,
                      arrowsize=0,
                      integration_direction="both",
                      zorder=1)

    if is_splay_shown:
        resolution = 15
        x_size = splay.shape[0]
        y_size = splay.shape[1]
        if x_size > resolution and x_size >= y_size:
            scale = int(x_size / resolution)
        elif y_size > resolution and y_size > x_size:
            scale = int(y_size / resolution)
        else:
            scale = 1
        index_offset = int(scale / 2)

        ax.quiver(x_mesh[index_offset::scale],
                  y_mesh[index_offset::scale],
                  refined_splay[index_offset::scale, index_offset::scale, 0].transpose(),
                  refined_splay[index_offset::scale, index_offset::scale, 1].transpose(),
                  color="tab:orange",
                  zorder=2,
                  width=0.008
                  )

    if is_labels_shown:
        ax.set_xlabel("x [mm]")
        ax.set_ylabel("y [mm]")
    else:
        ax.set_yticklabels([])
        ax.set_xticklabels([])
        ax.axis('off')

    plt.tight_layout()
    if filename is None:
        plt.show()
    else:
        plt.savefig(filename, format='png', transparent=True)
        plt.close()


def domain_director(domain, inside_director: Director, outside_director: Director = uniaxial_alignment(0)):
    def local_director(mesh):
        return np.where(domain.shape_function(mesh), inside_director.director(mesh), outside_director.director(mesh))

    def local_splay(mesh):
        return np.where(domain.shape_function(mesh)[:, :, None], inside_director.splay(mesh),
                        outside_director.splay(mesh))

    return Director(local_director, splay_function=local_splay)


def rotate_function(function, angle: float):
    """ Rotates a scalar function of the mesh [x_dim, y_dim, 2] by angle in radians. """
    if function is None:
        return None
    rotation = np.array([[np.cos(angle), np.sin(angle)],
                         [-np.sin(angle), np.cos(angle)]])

    def rotated_function(v):
        return function((v.reshape(-1, 2) @ rotation.T).reshape(v.shape))

    return rotated_function


def density_gradient_numeric(density_function, mesh, derivative_delta=1e-6):
    """ Central-difference gradient of the density: mesh [x_dim, y_dim, 2] -> gradient [x_dim, y_dim, 2]. """
    x_offset = np.array([derivative_delta / 2, 0])
    y_offset = np.array([0, derivative_delta / 2])
    return np.stack([density_function(mesh + x_offset) - density_function(mesh - x_offset),
                     density_function(mesh + y_offset) - density_function(mesh - y_offset)],
                    axis=-1) / derivative_delta


def density_weighted_splay(splay, theta, density, density_gradient):
    """
    Splay of the density-weighted director: n Div(rho n) = rho n Div(n) + n (n . Grad rho), where splay = n Div(n).
    """
    n = np.stack([np.cos(theta), np.sin(theta)], axis=-1)
    n_dot_gradient = np.sum(n * density_gradient, axis=-1)
    return density[..., None] * splay + n * n_dot_gradient[..., None]


def evaluate_layers(layers, mesh):
    """
    Evaluates the director, splay and densities of the (shape, director, path_density_function,
    disagreement_density_function) layers, where later layers overwrite earlier ones and the first layer covers the
    whole mesh. Shapes are evaluated only at the points not yet assigned to a later layer, and the remaining functions
    only where their layer is visible. Both densities are 1 where a layer does not define them. The splay is that of
    the path-density-weighted director, and the disagreement density does not enter it.
    :return: director [x_dim, y_dim], splay [x_dim, y_dim, 2], path density [x_dim, y_dim] and disagreement density
    [x_dim, y_dim]. A density is None if no layer defines it.
    """
    # Functions expect a [x_dim, y_dim, 2] mesh, so the points are passed as a [n, 1, 2] column.
    points = mesh.reshape(-1, 1, 2)
    point_count = points.shape[0]
    director_flat = np.zeros(point_count)
    splay_flat = np.zeros((point_count, 2))
    path_density_flat = np.ones(point_count)
    disagreement_density_flat = np.ones(point_count)
    unassigned = np.arange(point_count)

    for i in reversed(range(len(layers))):
        if unassigned.size == 0:
            break
        shape, director, path_density_function, disagreement_density_function = layers[i]
        if i == 0:
            is_inside = np.ones(unassigned.size, dtype=bool)
        else:
            is_inside = shape.shape_function(points[unassigned])[:, 0].astype(bool)
        visible = unassigned[is_inside]
        unassigned = unassigned[~is_inside]
        if visible.size == 0:
            continue

        visible_points = points[visible]
        theta = director.director(visible_points)
        splay = director.splay(visible_points)
        if path_density_function is not None:
            path_density = path_density_function(visible_points)
            splay = density_weighted_splay(splay, theta, path_density,
                                           density_gradient_numeric(path_density_function, visible_points))
            path_density_flat[visible] = path_density[:, 0]
        if disagreement_density_function is not None:
            disagreement_density_flat[visible] = disagreement_density_function(visible_points)[:, 0]
        director_flat[visible] = theta[:, 0]
        splay_flat[visible] = splay[:, 0]

    path_density_grid = path_density_flat.reshape(mesh.shape[:2])
    if all(layer[2] is None for layer in layers):
        path_density_grid = None
    disagreement_density_grid = disagreement_density_flat.reshape(mesh.shape[:2])
    if all(layer[3] is None for layer in layers):
        disagreement_density_grid = None
    return director_flat.reshape(mesh.shape[:2]), splay_flat.reshape(mesh.shape), path_density_grid, \
        disagreement_density_grid


def export_pattern_files(pattern_directory, shape_grid, director_grid, splay_grid, path_density_grid,
                         disagreement_density_grid, is_binary=True):
    """
    Exports the fields for slicing, either as binary .npy files (uint8 shape and float32 fields) or as .csv text files.
    Files of the other format and stale local density files are removed, as the slicer prefers .npy over .csv files.
    The optional local_path_density and local_disagreement_density are written only if they are defined, and the
    obsolete local_density file (the former name of the path density) is always removed.
    """
    fields = {"shape": shape_grid.astype(np.uint8),
              "theta_field": director_grid,
              "splay": splay_grid,
              "local_path_density": path_density_grid,
              "local_disagreement_density": disagreement_density_grid}
    for stem in [*fields, "local_density"]:
        for extension in [".npy", ".csv"]:
            (pattern_directory / (stem + extension)).unlink(missing_ok=True)

    for stem, field in fields.items():
        if field is None:
            continue
        if is_binary:
            dtype = np.uint8 if stem == "shape" else np.float32
            np.save(pattern_directory / (stem + ".npy"), np.ascontiguousarray(field, dtype=dtype))
        else:
            # Splay vectors are stored as [x, 2 * y] tables of interleaved components.
            table = field.reshape(field.shape[0], -1)
            fmt = "%d" if stem == "shape" else "%.10f"
            np.savetxt(pattern_directory / (stem + ".csv"), table, delimiter=',', fmt=fmt)


def generate_shape_matrix(shape: Shape, pixel_size: float, x_excess: float = 0, y_excess: float = 0):
    shape.x_max += x_excess
    shape.y_max += y_excess

    x_grid = np.arange(shape.x_min - pixel_size, shape.x_max + pixel_size * 3 / 2, pixel_size, dtype=np.double)
    y_grid = np.arange(shape.y_min - pixel_size, shape.y_max + pixel_size * 3 / 2, pixel_size, dtype=np.double)

    x_mesh, y_mesh = np.meshgrid(x_grid, y_grid, indexing='ij')
    mesh = np.transpose([x_mesh, y_mesh], [1, 2, 0])
    shape_grid = shape.shape_function(mesh)
    return mesh, shape_grid


def tile_basic(shape: Shape, mesh, x_spacing: float, y_spacing: float, x_count: int, y_count: int):
    compound_mesh = mesh
    compound_shape = shape.shape_function(mesh)
    for i in range(x_count):
        for j in range(y_count):
            current_mesh = mesh - [i * x_spacing, j * y_spacing]
            current_shape = shape.shape_function(current_mesh)
            compound_shape = np.logical_or(compound_shape, current_shape)
            compound_mesh = np.where(current_shape[:, :, None], current_mesh, compound_mesh)

    return compound_mesh, compound_shape


def generate_director_field(mesh, director_function, splay_function):
    director = director_function(mesh)
    splay = splay_function(mesh)
    return director, splay


def is_filling_method_valid(filling_method):
    if not isinstance(filling_method, str):
        return False
    return filling_method.lower() in ["splay", "perimeter", "dual"]


class Tiling:
    def __init__(self, tiling_type, side_length: float, x_count: int, y_count: int):
        """
        Tiling defines the shape and repetition
        :param tiling_type: 'triangular', 'square' or 'hexagonal'.
        :param side_length:
        :param x_count: number of tiles in the x-direction
        :param y_count: number of tiles in the y-direction.
        """
        if tiling_type in {"triangular", "square", "hexagonal"}:
            self.tiling_type = tiling_type
        else:
            raise RuntimeError(f"Unrecognised tiling type '{tiling_type}'.")
        self.side_length = side_length
        self.x_count = x_count
        self.y_count = y_count

    def generate_shape_matrix(self, pixel_size: float):
        if self.tiling_type == "triangular":
            x_spacing = self.side_length * np.sqrt(3) / 2
            y_spacing = self.side_length

            triangle_vertical_left = regular_triangle(self.side_length, orientation=0)
            triangle_vertical_right = regular_triangle(self.side_length, orientation=np.pi)

            mesh, _ = generate_shape_matrix(triangle_vertical_right, pixel_size,
                                            x_excess=x_spacing * (self.x_count - 1),
                                            y_excess=y_spacing * (self.y_count - 1) / 2)

            x_count_first = math.ceil(self.x_count / 2)
            x_count_second = math.floor(self.x_count / 2)

            y_count_first = math.ceil(self.y_count / 2)
            y_count_second = math.floor(self.y_count / 2)

            offset = [0, 0]
            mesh_one, shape_one = tile_basic(triangle_vertical_right, mesh,
                                             x_spacing * 2, y_spacing,
                                             x_count_first, y_count_first)

            offset = [-x_spacing / 3, 0.5 * y_spacing]
            mesh_two, shape_two = tile_basic(triangle_vertical_left, mesh - offset,
                                             x_spacing * 2, y_spacing,
                                             x_count_first, y_count_second)

            offset = [x_spacing * 2 / 3, 0]
            mesh_three, shape_three = tile_basic(triangle_vertical_left, mesh - offset,
                                                 x_spacing * 2, y_spacing,
                                                 x_count_second, y_count_first)

            offset = [x_spacing, 0.5 * y_spacing]
            mesh_four, shape_four = tile_basic(triangle_vertical_right, mesh - offset,
                                               x_spacing * 2, y_spacing,
                                               x_count_second, y_count_second)

            compound_shape = shape_one + shape_two + shape_three + shape_four
            compound_mesh = np.where(shape_two[:, :, None], mesh_two, mesh_one)
            compound_mesh = np.where(shape_three[:, :, None], mesh_three, compound_mesh)
            compound_mesh = np.where(shape_four[:, :, None], mesh_four, compound_mesh)

            return compound_mesh, compound_shape

        elif self.tiling_type == "square":
            triangle_vertical_left = square(self.side_length)

            mesh, _ = generate_shape_matrix(triangle_vertical_left, pixel_size,
                                            x_excess=self.side_length * (self.x_count - 1),
                                            y_excess=self.side_length * (self.y_count - 1))

            return tile_basic(triangle_vertical_left, mesh,
                              self.side_length, self.side_length,
                              self.x_count, self.y_count)

        elif self.tiling_type == "hexagonal":
            # Hexagon with its bottom side being horizontal
            triangle_vertical_left = regular_hexagon(self.side_length, orientation=- np.pi / 6)

            x_spacing = np.sqrt(3) * self.side_length
            y_spacing = 3 * self.side_length

            mesh, _ = generate_shape_matrix(triangle_vertical_left, pixel_size,
                                            x_excess=x_spacing * (self.x_count - 1 + 0.5),
                                            y_excess=y_spacing / 2 * (self.y_count - 1))

            mesh_one, shape_one = tile_basic(triangle_vertical_left, mesh,
                                             x_spacing, y_spacing,
                                             self.x_count, math.ceil(self.y_count / 2))
            tile_offset = [0.5 * x_spacing, 0.5 * y_spacing]
            mesh_two, shape_two = tile_basic(triangle_vertical_left, mesh - tile_offset,
                                             x_spacing, y_spacing,
                                             self.x_count, math.floor(self.y_count / 2))
            compound_shape = np.logical_or(shape_one, shape_two)
            compound_mesh = np.where(shape_two[:, :, None], mesh_two, mesh_one)

            return compound_mesh, compound_shape
        else:
            raise RuntimeError("Unknown tiling type.")


class Pattern:
    def __init__(self, shape: Shape, director: Director, name=None, path_density_function=None,
                 disagreement_density_function=None):
        """
        Combination of the Director and Shape, where the director is defined over the domain.
        :param shape:
        :param director:
        :param path_density_function: optional local path density (number of paths per unit length transverse to the
            director, which scales the print width, collision radius and path spacing by its inverse):
            mesh [x_dim, y_dim, 2] -> float [x_dim, y_dim]. The splay is calculated for the density-weighted director.
        :param disagreement_density_function: optional local weight of the disagreement in the quantification of the
            pattern, independent of the path density, 1 where not provided: mesh [x_dim, y_dim, 2] -> float [x_dim, y_dim].
            Uniform for variable width printing, proportional to the area distortion for conformal patterns, or
            increased where a higher quality is required.
        :param name:
        """
        self.name = name
        self.shape = shape
        # (shape, director, path_density_function, disagreement_density_function) layers, where later layers overwrite
        # earlier ones in the common domain.
        self.layers = [(shape, director, path_density_function, disagreement_density_function)]

    def __add__(self, other):
        """
        WARNING: Addition is non-commutative as the second pattern overwrites the first in common domain.
        :param other:
        :return:
        """
        combined = copy(self)
        combined.shape = self.shape + other.shape
        combined.layers = self.layers + other.layers
        return combined

    def rotate(self, angle):
        rotated = copy(self)
        rotated.shape = self.shape.rotate(angle)
        rotated.layers = [(shape.rotate(angle), director.rotate(angle), rotate_function(path_density_function, angle),
                           rotate_function(disagreement_density_function, angle))
                          for shape, director, path_density_function, disagreement_density_function in self.layers]
        return rotated

    def generateInputFiles(self, line_width_millimetre: float, pattern_name: str = None, line_width_pixel: int = 9,
                           filling_method=None, is_displayed=False, tiling: Tiling = None, is_splay_shown=False,
                           is_director_shown=True, is_binary=True) -> str:
        """
        Generates shape, theta, splay, (optionally) local path density, local disagreement density and config files for the
        pattern.
        :param line_width_millimetre: printing line width used for meshing.
        :param pattern_name: directory name, if is None, the self.name is used. If it is also None, the pattern is not saved for slicing.
        :param line_width_pixel: width of the line in pixels - higher values result in better slicing quality at the cost of runtime.
        :param filling_method: Splay, Perimeter or Dual.
        :param is_displayed: Is the pattern displayed after the generation.
        :param tiling: Tiling overwrites the default shape and tiles using
        :param is_splay_shown: Bool to change whether a quiver plot should be superimposed on the director.
        :param is_binary: export the fields as 32-bit binary .npy files instead of .csv text files.
        :return: pattern_name
        """
        if pattern_name is None:
            pattern_name = self.name

        stage_count = 4
        if pattern_name is not None: stage_count += 1

        begin_time = time.time()
        print(f"\n{time.time() - begin_time:.3f}s: [1/{stage_count:d}] Generating input files for {pattern_name}.")
        if tiling is None:
            mesh, shape_grid = generate_shape_matrix(self.shape, line_width_millimetre / line_width_pixel)
        else:
            mesh, shape_grid = tiling.generate_shape_matrix(line_width_millimetre / line_width_pixel)
            # Domain boundaries have to be updated for later plots
            self.shape.x_min = mesh[:, :, 0].min()
            self.shape.y_min = mesh[:, :, 1].min()
            self.shape.x_max = mesh[:, :, 0].max()
            self.shape.y_max = mesh[:, :, 1].max()

        print(f"{time.time() - begin_time:.3f}s: [2/{stage_count:d}] Meshing complete.")
        director_grid, splay_grid, path_density_grid, disagreement_density_grid = evaluate_layers(self.layers, mesh)
        print(f"{time.time() - begin_time:.3f}s: [3/{stage_count:d}] Director and splay calculation complete.")

        current_stage = 3
        if pattern_name is not None:
            pattern_directory = project_paths.get_patterns_directory() / pattern_name
            if not pattern_directory.exists():
                if not project_paths.get_patterns_directory().exists():
                    os.mkdir(project_paths.get_patterns_directory())
                os.mkdir(pattern_directory)

            export_pattern_files(pattern_directory, shape_grid, director_grid, splay_grid, path_density_grid,
                                 disagreement_density_grid, is_binary)

            if not is_filling_method_valid(filling_method):
                print("\tUndefined filling method. Defaulting to Splay")
                filling_method = "Splay"
            config_file = open(pattern_directory / "config.txt", "w")
            config_file.write("PrintRadius " + str(line_width_pixel / 2) + "\n")
            config_file.write("InitialSeedingMethod " + filling_method.capitalize() + "\n")
            config_file.write("SeedSpacing " + str(line_width_pixel) + "\n")
            config_file.close()
            current_stage += 1
            print(f"{time.time() - begin_time:.3f}s: [{current_stage:d}/{stage_count:d}] Input files exported.")

        if is_displayed:
            director_filename = None
        else:
            director_filename = get_plot_output_directory() / f"{pattern_name}_design.png"

        plot_pattern(shape_grid, mesh, director_grid, self.shape, splay_grid, filename=director_filename,
                     is_splay_shown=is_splay_shown, is_director_shown=is_director_shown)
        current_stage += 1

        print(f"{time.time() - begin_time:.3f}s: [{current_stage:d}/{stage_count:d}]  Plotting complete.")

        return pattern_name

    def symmetrise(self, arm_number: int, begin_angle: float = None):
        if arm_number < 1:
            raise RuntimeError("Symmetrisation requires a positive number of arms")
        elif arm_number == 1:
            return self

        sector_angular_size = 2 * np.pi / arm_number
        if begin_angle is None:
            begin_angle = -1 / 2 * sector_angular_size
        end_angle = begin_angle + sector_angular_size

        base_pattern = copy(self)
        base_pattern.shape = self.shape.angular_slice(begin_angle, end_angle)
        base_pattern.layers = [(shape.angular_slice(begin_angle, end_angle), director, path_density_function,
                                disagreement_density_function)
                               for shape, director, path_density_function, disagreement_density_function in self.layers]
        symmetrised_pattern = base_pattern
        for i in range(1, arm_number):
            symmetrised_pattern += base_pattern.rotate(sector_angular_size * i)
        return symmetrised_pattern


def SymmetricPattern(shape: Shape, director: Director, arm_number: int, begin_angle: float = None,
                     path_density_function=None, disagreement_density_function=None):
    """
    Creates a symmetric pattern with a selected number of arms, where each arm is copy of the initial one.
    E.g. 4-armed symmetrisation of a rectangle is a cross.
    :param shape:
    :param director:
    :param arm_number:
    :param begin_angle: defines initial arm which will range between begin_angle and begin_angle + 2 pi / arm_number
    :param path_density_function: optional local path density, rotated together with each arm.
    :param disagreement_density_function: optional local disagreement density, rotated together with each arm.
    :return:
    """
    pattern = Pattern(shape, director, path_density_function=path_density_function,
                      disagreement_density_function=disagreement_density_function)
    if arm_number <= 1:
        return pattern
    return pattern.symmetrise(arm_number, begin_angle)
