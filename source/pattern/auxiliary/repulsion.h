// Copyright (c) 2023-2025, Michał Zmyślony, mlz22@cam.ac.uk.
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
// Created by Michał Zmyślony on 19/06/2023.
//

#ifndef VECTOR_SLICER_REPULSION_H
#define VECTOR_SLICER_REPULSION_H

#include <vector>
#include <tuple>
#include "geometry.h"

using vecd = std::vector<double>;
using veci = std::vector<int>;

coord_d
getLineBasedRepulsion(const std::vector<std::vector<uint8_t>> &shape_matrix,
                      const std::vector<uint8_t> &filled_table, int filled_y_dim, const coord_d &tangent,
                      const coord_d &coordinates, const std::array<int, 2>& sizes, double radius,
                      double repulsion_coefficient, double minimum_projection);


#endif //VECTOR_SLICER_REPULSION_H
