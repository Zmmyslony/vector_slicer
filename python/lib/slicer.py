"""
Slicer object used for slicing the director patterns.
"""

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

import ctypes
import sys
import os

from lib import project_paths
from lib.pattern.pattern import Pattern


def configure_slicer(slicer):
    """
    Defines the types used by slicer library functions.
    :param slicer:
    :return:
    """
    slicer.slice_pattern.argtypes = [ctypes.c_char_p]
    slicer.slice_pattern_with_config.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
    slicer.re_slice_pattern.argtypes = [ctypes.c_char_p]
    slicer.slice_pattern_seeds_only.argtypes = [ctypes.c_char_p, ctypes.c_int]
    slicer.slice_pattern_variable_width.argtypes = [ctypes.c_char_p, ctypes.c_int]


def import_slicer(build_directory=None):
    """
    Imports slicer library and configures it for operation.
    :param build_directory: If None it tries to load it using the environment variable 'VECTOR_SLICER_API'
    :return:
    """
    if build_directory is None:
        vector_slicer_lib_path = os.environ.get('VECTOR_SLICER_API')
        if vector_slicer_lib_path is None:
            raise Exception("VECTOR_SLICER_API environment variable is not set to point to the built library.")

    else:
        project_directory = project_paths.get_project_directory()
        if sys.platform == "win32":
            library_name = "vector_slicer_api.dll"
        elif sys.platform == "linux":
            library_name = "libvector_slicer_api.so"
        elif sys.platform == "darwin":
            library_name = "libvector_slicer_api.dylib"
        else:
            raise Exception("Unrecognised platform " + sys.platform)

        vector_slicer_lib_path = project_directory / build_directory / library_name


    if not os.path.exists(vector_slicer_lib_path):
        print(f"Vector Slicer api does not exist in \"{vector_slicer_lib_path}\". Remember to build it and choose the "
              f"correct build directory.")
        raise Exception('api_not_found')
    else:
        print(f"Vector Slicer api found in \"{vector_slicer_lib_path}\".")

    slicer = ctypes.CDLL(str(vector_slicer_lib_path))
    return slicer


def convert_pattern_name_into_input_name(pattern: str or Pattern):
    """
    Converts string filename to binary format used by the library.
    :param pattern:
    :return: UTF-8 encoded path.
    """
    if isinstance(pattern, Pattern):
        pattern_name = pattern.name
    else :
        pattern_name = pattern
    patterns_directory = project_paths.get_patterns_directory()
    pattern_name = patterns_directory / pattern_name
    pattern_name_b = str(pattern_name).encode('utf-8')
    return pattern_name_b

class Slicer:
    def __init__(self, build_directory=None):
        self.slicer = import_slicer(build_directory)
        configure_slicer(self.slicer)

    def slice(self, pattern: str | Pattern, use_default=True):
        """
        Slices the pattern name using either default configuration or opening a prompt asking for modifications.
        :param pattern:
        :param use_default:
        :return:
        """
        input_name = convert_pattern_name_into_input_name(pattern)
        self.slicer.slice_pattern(input_name, use_default)

    def re_slice(self, pattern: str | Pattern):
        """
        Re-slices the pattern using the best config exported during prior optimisation.
        :param pattern:
        :return:
        """
        input_name = convert_pattern_name_into_input_name(pattern)
        self.slicer.re_slice_pattern(input_name)

    def slice_seeds_only(self, pattern: str | Pattern, seeds: int):
        """
        Slices the pattern using the config in the input directory for a given number of seeds.
        :param pattern:
        :param seeds:
        :return:
        """
        input_name = convert_pattern_name_into_input_name(pattern)
        self.slicer.slice_pattern_seeds_only(input_name, seeds)

    def slice_variable_width(self, pattern: str | Pattern, seeds: int):
        """
                Slices the pattern using the config in the input with a variable width preset for a given number of seeds.
                :param pattern:
                :param seeds:
                :return:
                """
        input_name = convert_pattern_name_into_input_name(pattern)
        self.slicer.slice_pattern_variable_width(input_name, seeds)