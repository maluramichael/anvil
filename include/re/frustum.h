// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cmath>

namespace re {

enum class ClipDepth { ZeroToOne, MinusOneToOne };
enum class PlaneSide { Outside = 0, Inside = 1, Intersect = -1 };

struct FrustumPoint {
    float x, y, z;
};

struct FrustumPlane {
    FrustumPoint normal;
    float offset;

    float distance(FrustumPoint point) const {
        return normal.x * point.x + normal.y * point.y + normal.z * point.z + offset;
    }
};

// The signed distance and projected radius must be in the same units.
// Tangent bounds still intersect, including when a caller tracks active plane bits.
inline PlaneSide classify_plane_extent(float distance, float extent) {
    if (distance > extent) return PlaneSide::Inside;
    if (distance < -extent) return PlaneSide::Outside;
    return PlaneSide::Intersect;
}

inline float box_plane_extent(FrustumPoint normal, FrustumPoint half) {
    return std::fabs(normal.x) * half.x + std::fabs(normal.y) * half.y + std::fabs(normal.z) * half.z;
}

class Frustum {
public:
    enum PlaneIndex { Left, Right, Bottom, Top, Near, Far };

    // Both factories take a world-to-clip matrix indexed by [row][column].
    // The function name identifies which side the position vector multiplies from.
    static Frustum from_column_vectors(const float (&matrix)[4][4], ClipDepth depth) {
        Frustum frustum;
        for (int axis = 0; axis < 3; ++axis) {
            frustum.planes_[2 * axis] = add_rows(matrix[3], matrix[axis], 1.0f);
            frustum.planes_[2 * axis + 1] = add_rows(matrix[3], matrix[axis], -1.0f);
        }
        if (depth == ClipDepth::ZeroToOne) {
            const auto& z = matrix[2];
            frustum.planes_[Near] = {{z[0], z[1], z[2]}, z[3]};
        }
        return frustum;
    }

    static Frustum from_row_vectors(const float (&matrix)[4][4], ClipDepth depth) {
        float transpose[4][4];
        for (int row = 0; row < 4; ++row)
            for (int column = 0; column < 4; ++column) transpose[row][column] = matrix[column][row];
        return from_column_vectors(transpose, depth);
    }

    const FrustumPlane& plane(PlaneIndex index) const { return planes_[index]; }

    // Pass world-space bounds with low <= high on each axis. Reject only if the farthest corner is outside.
    bool intersects_box(FrustumPoint low, FrustumPoint high) const {
        for (const FrustumPlane& plane : planes_) {
            const FrustumPoint support{plane.normal.x >= 0 ? high.x : low.x, plane.normal.y >= 0 ? high.y : low.y,
                                       plane.normal.z >= 0 ? high.z : low.z};
            if (plane.distance(support) < 0.0f) return false;
        }
        return true;
    }

    // Pass a world-space center and nonnegative radius. The stored plane normals may be unnormalized.
    bool intersects_sphere(FrustumPoint center, float radius) const {
        for (const FrustumPlane& plane : planes_) {
            const float distance = plane.distance(center);
            if (distance >= 0.0f) continue;
            const auto& n = plane.normal;
            const float extent = radius * std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (classify_plane_extent(distance, extent) == PlaneSide::Outside) return false;
        }
        return true;
    }

private:
    Frustum() = default;

    static FrustumPlane add_rows(const float (&w)[4], const float (&axis)[4], float sign) {
        return {{w[0] + sign * axis[0], w[1] + sign * axis[1], w[2] + sign * axis[2]}, w[3] + sign * axis[3]};
    }

    std::array<FrustumPlane, 6> planes_{};
};

}  // namespace re
