#include "aim/common/geometry.h"

#include <cmath>

#include "glm/geometric.hpp"
#include "glm/vec2.hpp"
#include "glm/vec3.hpp"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

using namespace aim;

TEST(GeometryTest, TestIsPointInCircle) {
  EXPECT_TRUE(IsPointInCircle(glm::vec2(0), 1));
  EXPECT_TRUE(IsPointInCircle(glm::vec2(1, 0), 1));
  EXPECT_TRUE(IsPointInCircle(glm::vec2(0, 1), 1));
  EXPECT_FALSE(IsPointInCircle(glm::vec2(0, 1), 0.9));

  EXPECT_TRUE(IsPointInCircle(glm::vec2(0.8, 0.57), 1));
  EXPECT_FALSE(IsPointInCircle(glm::vec2(0.99, 0.57), 1));
}

TEST(GeometryTest, IntersectRayCylinder_BasicHitAndMiss) {
  glm::vec3 mid(0.0f, 10.0f, 0.0f);
  glm::vec3 up(0.0f, 0.0f, 1.0f);
  float radius = 2.0f;
  float dist = 0.0f;
  float height = 0.0f;

  // Head-on hit at midpoint.
  ASSERT_TRUE(
      IntersectRayCylinder(mid, up, radius, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist, &height));
  EXPECT_NEAR(dist, 8.0f, 1e-4f);
  EXPECT_NEAR(height, 0.0f, 1e-4f);

  // Off-center horizontal hit (x = 1.2, r = 2.0 -> dy = sqrt(4 - 1.44) = 1.6).
  ASSERT_TRUE(IntersectRayCylinder(
      mid, up, radius, glm::vec3(1.2f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist, &height));
  EXPECT_NEAR(dist, 8.4f, 1e-4f);
  EXPECT_NEAR(height, 0.0f, 1e-4f);

  // Grazing miss just outside radius.
  EXPECT_FALSE(IntersectRayCylinder(
      mid, up, radius, glm::vec3(2.01f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist, &height));

  // Cylinder behind the ray origin.
  EXPECT_FALSE(IntersectRayCylinder(
      mid, up, radius, glm::vec3(0.0f), glm::vec3(0.0f, -1.0f, 0.0f), &dist, &height));

  // Angled ray hitting above midpoint: direction (0, 0.8, 0.6), hits front surface at y = 8 -> t = 10, z = 6.
  glm::vec3 angled_dir = glm::normalize(glm::vec3(0.0f, 4.0f, 3.0f));
  ASSERT_TRUE(IntersectRayCylinder(mid, up, radius, glm::vec3(0.0f), angled_dir, &dist, &height));
  EXPECT_NEAR(dist, 10.0f, 1e-4f);
  EXPECT_NEAR(height, 6.0f, 1e-4f);
}

TEST(GeometryTest, IntersectRayCylinder_EdgeCases) {
  float dist = 0.0f;
  float height = 0.0f;

  // Ray parallel to cylinder axis (outside and inside).
  EXPECT_FALSE(IntersectRayCylinder(glm::vec3(0.0f, 5.0f, 0.0f),
                                    glm::vec3(0.0f, 0.0f, 1.0f),
                                    1.0f,
                                    glm::vec3(0.0f, 0.0f, 0.0f),
                                    glm::vec3(0.0f, 0.0f, 1.0f),
                                    &dist,
                                    &height));
  EXPECT_FALSE(IntersectRayCylinder(glm::vec3(0.0f, 0.0f, 10.0f),
                                    glm::vec3(0.0f, 0.0f, 1.0f),
                                    2.0f,
                                    glm::vec3(0.5f, 0.0f, 0.0f),
                                    glm::vec3(0.0f, 0.0f, 1.0f),
                                    &dist,
                                    &height));

  // Ray starting inside cylinder pointing outward hits exit surface at t = radius.
  ASSERT_TRUE(IntersectRayCylinder(glm::vec3(0.0f),
                                   glm::vec3(0.0f, 0.0f, 1.0f),
                                   3.0f,
                                   glm::vec3(0.0f),
                                   glm::vec3(1.0f, 0.0f, 0.0f),
                                   &dist,
                                   &height));
  EXPECT_NEAR(dist, 3.0f, 1e-4f);
  EXPECT_NEAR(height, 0.0f, 1e-4f);

  // Non-unit tilted up vector.
  ASSERT_TRUE(IntersectRayCylinder(glm::vec3(0.0f, 10.0f, 0.0f),
                                   glm::vec3(3.0f, 0.0f, 0.0f),
                                   2.0f,
                                   glm::vec3(4.0f, 0.0f, 0.0f),
                                   glm::vec3(0.0f, 1.0f, 0.0f),
                                   &dist,
                                   &height));
  EXPECT_NEAR(dist, 8.0f, 1e-4f);
  EXPECT_NEAR(height, 4.0f, 1e-4f);

  // Zero up vector and negative radius return false without NaN.
  EXPECT_FALSE(IntersectRayCylinder(glm::vec3(0.0f, 10.0f, 0.0f),
                                    glm::vec3(0.0f),
                                    1.0f,
                                    glm::vec3(0.0f),
                                    glm::vec3(0.0f, 1.0f, 0.0f),
                                    &dist,
                                    &height));
  EXPECT_FALSE(IntersectRayCylinder(glm::vec3(0.0f, 10.0f, 0.0f),
                                    glm::vec3(0.0f, 0.0f, 1.0f),
                                    -1.0f,
                                    glm::vec3(0.0f),
                                    glm::vec3(0.0f, 1.0f, 0.0f),
                                    &dist,
                                    &height));
}

TEST(GeometryTest, IntersectRayPill_BodyCapsAndBoundaries) {
  // Pill centered at (0, 10, 0), radius = 1, height = 6 -> half_cylinder_height = 2,
  // top cap center at z = +2 (tip at +3), bottom cap center at z = -2 (tip at -3).
  Pill pill;
  pill.position = glm::vec3(0.0f, 10.0f, 0.0f);
  pill.up = glm::vec3(0.0f, 0.0f, 1.0f);
  pill.radius = 1.0f;
  pill.height = 6.0f;

  float dist = 0.0f;

  // Body hit at center and near cylinder/cap seam (z = 2).
  ASSERT_TRUE(
      IntersectRayPill(pill, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));
  EXPECT_NEAR(dist, 9.0f, 1e-4f);

  ASSERT_TRUE(
      IntersectRayPill(pill, glm::vec3(0.0f, 0.0f, 2.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));
  EXPECT_NEAR(dist, 9.0f, 1e-4f);

  // Top cap hit at z = 2.6 (sphere at z=2, r=1 -> dy = sqrt(1 - 0.36) = 0.8 -> dist = 9.2).
  ASSERT_TRUE(
      IntersectRayPill(pill, glm::vec3(0.0f, 0.0f, 2.6f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));
  EXPECT_NEAR(dist, 9.2f, 1e-4f);

  // Bottom cap hit at z = -2.6.
  ASSERT_TRUE(
      IntersectRayPill(pill, glm::vec3(0.0f, 0.0f, -2.6f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));
  EXPECT_NEAR(dist, 9.2f, 1e-4f);

  // Miss just beyond top and bottom tips (z = ±3.01).
  EXPECT_FALSE(
      IntersectRayPill(pill, glm::vec3(0.0f, 0.0f, 3.01f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));
  EXPECT_FALSE(
      IntersectRayPill(pill, glm::vec3(0.0f, 0.0f, -3.01f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));

  // Miss when pill is behind ray origin.
  EXPECT_FALSE(
      IntersectRayPill(pill, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), &dist));
}

TEST(GeometryTest, IntersectRayPill_CloseRangePerspectiveAndSteepAngle) {
  // Close-range grazing ray: pill at (0, 3, 0), radius = 2, height = 8.
  // Ray crosses y=3 at x = 2.57 > radius, yet closest distance to axis is 3 * 0.65 = 1.95 < 2.0.
  Pill close_pill;
  close_pill.position = glm::vec3(0.0f, 3.0f, 0.0f);
  close_pill.up = glm::vec3(0.0f, 0.0f, 1.0f);
  close_pill.radius = 2.0f;
  close_pill.height = 8.0f;

  float dist = 0.0f;
  glm::vec3 grazing_hit_dir(0.65f, std::sqrt(1.0f - 0.65f * 0.65f), 0.0f);
  ASSERT_TRUE(IntersectRayPill(close_pill, glm::vec3(0.0f), grazing_hit_dir, &dist));
  EXPECT_GT(dist, 0.0f);
  EXPECT_LT(dist, 3.0f);

  // Slightly wider ray has perpendicular distance 3 * 0.68 = 2.04 > 2.0 -> must miss.
  glm::vec3 grazing_miss_dir(0.68f, std::sqrt(1.0f - 0.68f * 0.68f), 0.0f);
  EXPECT_FALSE(IntersectRayPill(close_pill, glm::vec3(0.0f), grazing_miss_dir, &dist));

  // Steep pitch grazing the front of the bottom cap of a high pill (previously failed +5 cutoff).
  Pill steep_pill;
  steep_pill.position = glm::vec3(0.0f, 2.0f, 20.0f);
  steep_pill.up = glm::vec3(0.0f, 0.0f, 1.0f);
  steep_pill.radius = 1.0f;
  steep_pill.height = 4.0f;  // bottom cap center at (0, 2, 19)

  // Aim at front point of bottom cap (0, 1.1, 19).
  glm::vec3 cap_dir = glm::normalize(glm::vec3(0.0f, 1.1f, 19.0f));
  ASSERT_TRUE(IntersectRayPill(steep_pill, glm::vec3(0.0f), cap_dir, &dist));
  EXPECT_TRUE(std::isfinite(dist));
  EXPECT_GT(dist, 0.0f);
}

TEST(GeometryTest, IntersectRayPill_TiltedAndDegenerateUp) {
  // Horizontal pill along X axis at (0, 10, 0), radius = 1, height = 6 (caps at x = ±2).
  Pill horiz_pill;
  horiz_pill.position = glm::vec3(0.0f, 10.0f, 0.0f);
  horiz_pill.up = glm::vec3(2.0f, 0.0f, 0.0f);  // intentionally non-unit
  horiz_pill.radius = 1.0f;
  horiz_pill.height = 6.0f;

  float dist = 0.0f;
  // Hit right cap at x = 2.6 -> dist = 9.2.
  ASSERT_TRUE(IntersectRayPill(
      horiz_pill, glm::vec3(2.6f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));
  EXPECT_NEAR(dist, 9.2f, 1e-4f);

  // Miss just past right cap tip (x = 3.01).
  EXPECT_FALSE(IntersectRayPill(
      horiz_pill, glm::vec3(3.01f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));

  // Miss just above horizontal cylinder (z = 1.01).
  EXPECT_FALSE(IntersectRayPill(
      horiz_pill, glm::vec3(0.0f, 0.0f, 1.01f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));

  // Ray passing through cap into cylinder returns the nearer cap hit, not the farther cylinder exit.
  ASSERT_TRUE(IntersectRayPill(
      horiz_pill, glm::vec3(-10.0f, 10.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), &dist));
  EXPECT_NEAR(dist, 7.0f, 1e-4f);

  // Degenerate zero up vector falls back to sphere intersection cleanly.
  Pill degenerate_pill;
  degenerate_pill.position = glm::vec3(0.0f, 10.0f, 0.0f);
  degenerate_pill.up = glm::vec3(0.0f);
  degenerate_pill.radius = 1.0f;
  degenerate_pill.height = 6.0f;
  ASSERT_TRUE(IntersectRayPill(
      degenerate_pill, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));
  EXPECT_NEAR(dist, 9.0f, 1e-4f);
}

TEST(GeometryTest, IntersectRayPillElevatedAndOverhead) {
  Pill pill;
  pill.position = glm::vec3(0.0f, 5.0f, 15.0f);
  pill.up = glm::vec3(0.0f, 0.0f, 1.0f);
  pill.radius = 1.0f;
  pill.height = 4.0f;

  // Aiming well above or below the elevated pill should miss.
  float dist = 0.0f;
  glm::vec3 miss_above_dir = glm::normalize(glm::vec3(0.0f, 5.0f, 25.0f));
  EXPECT_FALSE(IntersectRayPill(pill, glm::vec3(0.0f), miss_above_dir, &dist));

  glm::vec3 miss_below_dir = glm::normalize(glm::vec3(0.0f, 5.0f, 5.0f));
  EXPECT_FALSE(IntersectRayPill(pill, glm::vec3(0.0f), miss_below_dir, &dist));

  // Aiming directly at the elevated pill center should hit.
  glm::vec3 hit_dir = glm::normalize(pill.position);
  EXPECT_TRUE(IntersectRayPill(pill, glm::vec3(0.0f), hit_dir, &dist));
  EXPECT_TRUE(std::isfinite(dist));
  EXPECT_GT(dist, 0.0f);

  // Pill directly overhead (parallel to up vector) should hit the bottom cap without NaN.
  Pill overhead_pill;
  overhead_pill.position = glm::vec3(0.0f, 0.0f, 10.0f);
  overhead_pill.up = glm::vec3(0.0f, 0.0f, 1.0f);
  overhead_pill.radius = 1.0f;
  overhead_pill.height = 4.0f;
  EXPECT_TRUE(
      IntersectRayPill(overhead_pill, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f), &dist));
  EXPECT_NEAR(dist, 8.0f, 1e-4f);

  // Pill directly below should hit the top cap without NaN.
  Pill below_pill = overhead_pill;
  below_pill.position = glm::vec3(0.0f, 0.0f, -10.0f);
  EXPECT_TRUE(IntersectRayPill(below_pill, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f), &dist));
  EXPECT_NEAR(dist, 8.0f, 1e-4f);

  // Spherical pill (diameter >= height) directly overhead should hit.
  overhead_pill.height = 1.5f;
  EXPECT_TRUE(
      IntersectRayPill(overhead_pill, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f), &dist));
  EXPECT_NEAR(dist, 9.0f, 1e-4f);

  // Ray starting inside the pill hits the exit surface.
  Pill inside_pill;
  inside_pill.position = glm::vec3(0.0f);
  inside_pill.up = glm::vec3(0.0f, 0.0f, 1.0f);
  inside_pill.radius = 2.0f;
  inside_pill.height = 8.0f;
  ASSERT_TRUE(IntersectRayPill(inside_pill, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f), &dist));
  EXPECT_NEAR(dist, 2.0f, 1e-4f);
}
