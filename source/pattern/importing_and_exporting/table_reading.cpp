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

#include "table_reading.h"

#include <cstdint>
#include <iostream>
#include <fstream>
#include <sstream>
#include <stdexcept>


namespace {
    bool isNpyFile(const std::string &filename) {
        const std::string extension = ".npy";
        return filename.size() >= extension.size() &&
               filename.compare(filename.size() - extension.size(), extension.size(), extension) == 0;
    }


    /// Returns the text following the key in a .npy header, e.g. "'<f4', 'fortran_order': False, ..." for 'descr'.
    std::string npyHeaderValue(const std::string &header, const std::string &key, const std::string &filename) {
        size_t key_position = header.find("'" + key + "'");
        if (key_position == std::string::npos) {
            throw std::runtime_error("Key " + key + " not found in the header of " + filename + ".");
        }
        size_t value_position = header.find(':', key_position);
        return header.substr(value_position + 1);
    }


    template<typename T>
    std::vector<double> readNpyValues(std::ifstream &file, size_t count) {
        std::vector<T> raw_values(count);
        file.read(reinterpret_cast<char *>(raw_values.data()), static_cast<std::streamsize>(count * sizeof(T)));
        return {raw_values.begin(), raw_values.end()};
    }


    /// Reads a little-endian, C-ordered .npy array. The first dimension forms the rows and the remaining dimensions are
    /// flattened into the columns, so a [x, y, 2] splay array has the same layout as the flattened .csv splay table.
    std::vector<std::vector<double>> readNpyToTableDouble(const std::string &filename) {
        std::ifstream file(filename, std::ios::binary);
        if (file.fail()) {
            throw std::runtime_error("File \"" + filename + "\" does not exist!");
        }

        char magic[6];
        file.read(magic, 6);
        if (!file || std::string(magic, 6) != "\x93NUMPY") {
            throw std::runtime_error(filename + " is not a valid .npy file.");
        }
        unsigned char version[2];
        file.read(reinterpret_cast<char *>(version), 2);
        // Version 1 uses a 2-byte header length, versions 2 and 3 use 4 bytes.
        const int header_length_size = version[0] == 1 ? 2 : 4;
        unsigned char header_length_bytes[4] = {0, 0, 0, 0};
        file.read(reinterpret_cast<char *>(header_length_bytes), header_length_size);
        size_t header_length = 0;
        for (int i = header_length_size - 1; i >= 0; i--) {
            header_length = (header_length << 8) | header_length_bytes[i];
        }
        std::string header(header_length, ' ');
        file.read(&header[0], static_cast<std::streamsize>(header_length));

        std::string descr = npyHeaderValue(header, "descr", filename);
        descr = descr.substr(descr.find('\'') + 1);
        descr = descr.substr(0, descr.find('\''));

        std::string fortran_order = npyHeaderValue(header, "fortran_order", filename);
        if (fortran_order.find("True") < fortran_order.find(',')) {
            throw std::runtime_error(filename + " is stored in Fortran order, only C order is supported.");
        }

        std::string shape_text = npyHeaderValue(header, "shape", filename);
        shape_text = shape_text.substr(shape_text.find('(') + 1);
        shape_text = shape_text.substr(0, shape_text.find(')'));
        std::vector<size_t> shape;
        std::stringstream shape_stream(shape_text);
        std::string dimension;
        while (std::getline(shape_stream, dimension, ',')) {
            if (dimension.find_first_not_of(' ') != std::string::npos) { shape.push_back(std::stoul(dimension)); }
        }
        if (shape.empty()) {
            throw std::runtime_error(filename + " contains a scalar instead of a table.");
        }
        const size_t row_count = shape.size() == 1 ? 1 : shape[0];
        size_t column_count = 1;
        for (size_t i = shape.size() == 1 ? 0 : 1; i < shape.size(); i++) { column_count *= shape[i]; }
        const size_t count = row_count * column_count;

        std::vector<double> values;
        if (descr == "<f4") { values = readNpyValues<float>(file, count); }
        else if (descr == "<f8") { values = readNpyValues<double>(file, count); }
        else if (descr == "|u1" || descr == "|b1") { values = readNpyValues<uint8_t>(file, count); }
        else if (descr == "<i4") { values = readNpyValues<int32_t>(file, count); }
        else if (descr == "<i8") { values = readNpyValues<int64_t>(file, count); }
        else {
            throw std::runtime_error("Unsupported data type " + descr + " in " + filename +
                                     ". Use little-endian float32, float64, uint8, bool, int32 or int64.");
        }
        if (!file) {
            throw std::runtime_error(filename + " is shorter than declared in its header.");
        }

        std::vector<std::vector<double>> table(row_count);
        for (size_t i = 0; i < row_count; i++) {
            table[i].assign(values.begin() + static_cast<std::ptrdiff_t>(i * column_count),
                            values.begin() + static_cast<std::ptrdiff_t>((i + 1) * column_count));
        }
        return table;
    }
}


/// Reads a table from a comma-separated .csv file or, if the filename ends with .npy, from a binary NumPy array.
std::vector<std::vector<double>> readFileToTableDouble(const std::string &filename) {
    if (isNpyFile(filename)) {
        return readNpyToTableDouble(filename);
    }
    std::string line;
    std::ifstream file(filename);
    if (file.fail()) {
        std::cout << "File \"" << filename << "\" does not exist!" << std::endl;
    }
    std::vector<std::vector<double>> table;

    while (std::getline(file, line)) {
        std::string element;
        std::stringstream line_stream(line);
        std::vector<double> row;

        while (std::getline(line_stream, element, ',')) {
            if (element == "#") {
                break;
            }
            try {
                row.push_back(std::stod(element));
            }
            catch (std::invalid_argument) {
                std::cout << "Invalid element in imported double table: " << element << " in " << filename << std::endl;
                throw;
            }
        }
        table.push_back(row);
    }
    return table;
}

std::vector<std::vector<coord_d>> readFileToTableDoubleVector(const std::string &filename) {

    std::vector<std::vector<double>> table = readFileToTableDouble(filename);

    std::vector<std::vector<coord_d>> vector_table;
    for (auto &row: table) {
        std::vector<coord_d> vector_row;
        for (int i = 0; i < row.size(); i += 2) {
            vector_row.emplace_back(coord_d{row[i], row[i + 1]});
        }
        vector_table.emplace_back(vector_row);
    }

    return vector_table;
}

std::vector<std::vector<uint8_t>> tableDoubleToInt(std::vector<std::vector<double>> &double_table) {
    std::vector<std::vector<uint8_t>> int_table;
    for (auto &row: double_table) {
        std::vector<uint8_t> int_row;
        int_row.reserve(row.size());
        for (auto &element: row) {
            int_row.push_back((uint8_t) element);
        }
        int_table.push_back(int_row);
    }
    return int_table;
}


std::vector<std::vector<uint8_t>> readFileToTableInt(const std::string &filename) {
    std::vector<std::vector<double>> double_table = readFileToTableDouble(filename);
    return (tableDoubleToInt(double_table));
}

//std::vector<std::vector<bool>> readFileToTableBool(std::string &filename) {
//    std::vector<std::vector<double>> doubleTable = readFileToTableDouble(filename);
//    return(tableDoubleToBool(doubleTable));
//}

//std::vector<std::vector<unsigned int>> readFileToTableUint(std::string &filename) {
//    std::vector<std::vector<double>> doubleTable = readFileToTableDouble(filename);
//    return(tableDoubleToUint(doubleTable));
//}

std::vector<int> getTableDimensions(std::string &filename) {
    std::vector<int> size = {0, 0};

    std::string line;
    std::ifstream file(filename);

    while (std::getline(file, line)) {
        std::string element;
        std::stringstream line_stream(line);
        if (size[0] == 0) {
            while (std::getline(line_stream, element, ',')) {
                size[1]++;
            }
        }
        size[0]++;
    }
    return size;
}


std::vector<int> getTableDimensions(const std::vector<std::vector<uint8_t>> &table) {
    std::vector<int> size;
    size = {(int) table.size(), (int) table[0].size()};
    return size;
}

