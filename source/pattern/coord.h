// Copyright (c) 2024-2025, Michał Zmyślony, mlz22@cam.ac.uk.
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
// Created by Michał Zmyślony on 18/04/2024.
//

#ifndef VECTOR_SLICER_COORD_H
#define VECTOR_SLICER_COORD_H

#include <cmath>
#include <vector>
#include <set>
#include <unordered_set>
#include <boost/functional/hash.hpp>

class coord_d {
public:
    double x;
    double y;

    coord_d();

    coord_d(double x, double y);

    coord_d operator+(const coord_d &other) const;

    coord_d operator-(const coord_d &other) const;

    void operator+=(const coord_d &other);

    void operator-=(const coord_d &other);

    coord_d operator*(double multiplier) const;

    void operator*=(double multiplier);

    coord_d operator/(double divisor) const;

    void operator/=(double divisor);

    bool operator==(const coord_d &other) const;

    [[nodiscard]] double norm() const;

    [[nodiscard]] coord_d normalized() const;

    void normalize();
};

double dot(const coord_d &lhs, const coord_d &rhs);

double cross(const coord_d &lhs, const coord_d &rhs);

coord_d perpendicular(const coord_d &point);

class coord {
public:
    short x;
    short y;

    coord();

    coord(short x, short y);

    coord(int x, int y);

    explicit coord(const coord_d &other);

    coord operator+(const coord &other) const;

    coord operator-(const coord &other) const;

    void operator+=(const coord &other);

    void operator-=(const coord &other);

    coord operator*(int multiplier) const;

    coord_d operator*(double multiplier) const;

    void operator*=(int multiplier);

    bool operator==(const coord &other) const;

    bool operator!=(const coord &other) const;

    coord_d operator+(const coord_d &other) const;

    coord_d operator-(const coord_d &other) const;

    [[nodiscard]] double norm() const;

    coord_d normalized() const;

};

double dot(const coord &lhs, const coord &rhs);

double cross(const coord &lhs, const coord &rhs);

coord perpendicular(const coord &point);

inline double norm(const coord &pt) { return pt.norm(); }

inline coord_d normalized(const coord &pt) { return pt.normalized(); }

inline double norm(const coord_d &pt) { return pt.norm(); }

inline coord_d normalized(const coord_d &pt) { return pt.normalized(); }

struct coord_hash {
public:
    unsigned int operator()(const coord &x) const {
        return static_cast<int>(x.x) * static_cast<int>(x.x) - static_cast<int>(x.y) ;
    }
};

using coord_set = std::unordered_set<coord, coord_hash>;
using coord_sequence = std::set<coord>;
using coord_vector = std::vector<coord>;

coord_d to_coord_d(const coord &other);

inline coord_d operator*(const double multiplier, const coord_d &pt) { return pt * multiplier; }

inline coord_d operator+(const coord_d &second, const coord &first) {
    return {static_cast<double>(first.x) + second.x, static_cast<double>(first.y) + second.y};
}


// Definitions live in the header so that the compiler can inline these small, hot functions.
inline coord_d::coord_d() : x(0), y(0) {}

inline coord_d::coord_d(double x, double y) : x(x), y(y) {}

inline coord_d coord_d::operator+(const coord_d &other) const {
    return {x + other.x, y + other.y};
}

inline coord_d coord_d::operator-(const coord_d &other) const {
    return {x - other.x, y - other.y};
}

inline void coord_d::operator+=(const coord_d &other) {
    x += other.x;
    y += other.y;
}

inline void coord_d::operator-=(const coord_d &other) {
    *this = *this - other;
}

inline coord_d coord_d::operator*(const double multiplier) const {
    return {x * multiplier, y * multiplier};
}

inline void coord_d::operator*=(double multiplier) {
    x *= multiplier;
    y *= multiplier;
}

inline coord_d coord_d::operator/(double divisor) const {
    return {x / divisor, y / divisor};
}

inline void coord_d::operator/=(double divisor) {
    *this = *this / divisor;
}

inline bool coord_d::operator==(const coord_d &other) const {
    return (x == other.x) && (y == other.y);
}

inline double coord_d::norm() const {
    const double norm = sqrt(x * x + y * y);
    return norm != 0 ? norm : 1e-6;
}

inline coord_d coord_d::normalized() const {
    return *this / norm();
}

inline void coord_d::normalize() {
    *this = normalized();
}

inline coord::coord() : x(-1), y(-1) {}

inline coord::coord(short x, short y) : x(x), y(y) {}

inline coord coord::operator+(const coord &other) const {
    return {static_cast<short>(x + other.x), static_cast<short>(y + other.y)};
}

inline coord coord::operator-(const coord &other) const {
    return {static_cast<short>(x - other.x), static_cast<short>(y - other.y)};
}

inline void coord::operator+=(const coord &other) {
    *this = *this + other;
}

inline void coord::operator-=(const coord &other) {
    *this = *this - other;
}

inline coord coord::operator*(const int multiplier) const {
    return {static_cast<short>(x * multiplier), static_cast<short>(y * multiplier)};
}

inline void coord::operator*=(const int multiplier) {
    *this = *this * multiplier;
}

inline double coord::norm() const {
    const double norm = sqrt(x * x + y * y);
    return norm != 0 ? norm : 1e-6;
}

inline coord_d coord::normalized() const {
    return coord_d(x, y) / norm();
}

inline bool coord::operator==(const coord &other) const {
    return (x == other.x) && (y == other.y);
}

inline coord::coord(const coord_d &other) {
    x = static_cast<short>(lrint(other.x));
    y = static_cast<short>(lrint(other.y));
}

inline coord_d coord::operator*(double multiplier) const {
    return {static_cast<double>(x) * multiplier, static_cast<double>(y) * multiplier};
}

inline coord_d coord::operator+(const coord_d &other) const {
    return {static_cast<double>(x) + other.x, static_cast<double>(y) + other.y};
}

inline coord_d coord::operator-(const coord_d &other) const {
    return {static_cast<double>(x) - other.x, static_cast<double>(y) - other.y};
}

inline coord::coord(const int x, const int y) : x(static_cast<short>(x)), y(static_cast<short>(y)) {}

inline bool coord::operator!=(const coord &other) const {
    return !(*this == other);
}

inline double dot(const coord_d &lhs, const coord_d &rhs) {
    return lhs.x * rhs.x + lhs.y * rhs.y;
}

inline double dot(const coord &lhs, const coord &rhs) {
    return lhs.x * rhs.x + lhs.y * rhs.y;
}

inline double cross(const coord_d &lhs, const coord_d &rhs) {
    return lhs.x * rhs.y - lhs.y * rhs.x;
}

inline double cross(const coord &lhs, const coord &rhs) {
    return lhs.x * rhs.y - lhs.y * rhs.x;
}

inline coord perpendicular(const coord &point) {
    return {static_cast<short>(-point.y), point.x};
}

inline coord_d perpendicular(const coord_d &point) {
    return {-point.y, point.x};
}

inline coord_d to_coord_d(const coord &other) {
    return {static_cast<double>(other.x), static_cast<double>(other.y)};
}

#endif //VECTOR_SLICER_COORD_H
