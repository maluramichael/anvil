// SPDX-License-Identifier: Apache-2.0
#include "re/frustum.h"
#include "re/test.h"

RE_TEST(frustum_clip_depth_and_bounds) {
    using re::ClipDepth;
    using re::Frustum;
    using re::FrustumPoint;
    using re::test::check;

    // Row-vector perspective: clip = (2(x-1), 2y, 2z-2, z), with near 1 and far 2.
    const float matrix[4][4] = {{2, 0, 0, 0}, {0, 2, 0, 0}, {0, 0, 2, 1}, {-2, 0, -2, 0}};
    const Frustum d3d = Frustum::from_row_vectors(matrix, ClipDepth::ZeroToOne);
    const FrustumPoint outside[] = {{-1, 0, 1.5f}, {3, 0, 1.5f}, {1, -2, 1.5f}, {1, 2, 1.5f},
                                    {1, 0, 0.75f}, {1, 0, 3},    {1, 0, -1}};
    for (const FrustumPoint point : outside) {
        check(!d3d.intersects_box(point, point), "outside box is rejected");
        check(!d3d.intersects_sphere(point, 0.125f), "outside sphere is rejected");
    }
    check(d3d.intersects_box({0, -1, 0}, {1, 1, 3}), "box crosses the view");
    check(d3d.intersects_box({1, 0, 1.5f}, {3, 2, 1.75f}), "box crosses right and top planes");
    check(d3d.intersects_box({1, 0, 0.5f}, {1, 0, 1}), "box touches the near plane");
    check(d3d.intersects_sphere({1, 0, 0.75f}, 0.25f), "sphere touches the scaled near plane");
    check(d3d.intersects_sphere({1, 0, 1.5f}, 0.125f), "sphere is inside");

    const float transpose[4][4] = {{2, 0, 0, -2}, {0, 2, 0, 0}, {0, 0, 2, -2}, {0, 0, 1, 0}};
    const Frustum gl = Frustum::from_column_vectors(transpose, ClipDepth::MinusOneToOne);
    check(gl.intersects_box({1, 0, 0.75f}, {1, 0, 0.75f}), "OpenGL accepts negative clip z");
    check(!gl.intersects_sphere({1, 0, 0.5f}, 0.125f), "OpenGL near plane still rejects outside spheres");
    check(gl.intersects_sphere({1, 0, 1.5f}, 0.125f), "column-vector matrix uses translation from the last column");

    using re::PlaneSide;
    check(re::classify_plane_extent(-2, 2) == PlaneSide::Intersect, "outer tangency keeps the plane");
    check(re::classify_plane_extent(2, 2) == PlaneSide::Intersect, "inner tangency keeps the plane");
    check(re::classify_plane_extent(3, 2) == PlaneSide::Inside, "interior clears the plane");
    check(re::classify_plane_extent(-3, 2) == PlaneSide::Outside, "exterior rejects the bound");
    check(re::box_plane_extent({-1, 2, -3}, {3, 2, 1}) == 10, "project half extents with absolute normal");
}
