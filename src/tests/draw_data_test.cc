#include "aim/graphics/draw_data.h"

#include <cmath>
#include <vector>

#include "aim/core/camera.h"
#include "aim/core/target.h"
#include "aim/graphics/textures.h"
#include "glm/geometric.hpp"
#include "glm/mat3x3.hpp"
#include "glm/mat4x4.hpp"
#include "glm/vec3.hpp"
#include "gtest/gtest.h"

namespace aim {
namespace {

void ExpectFiniteMat4(const glm::mat4& m) {
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) {
      EXPECT_TRUE(std::isfinite(m[c][r]));
    }
  }
}

void ExpectValidBillboardModel(const glm::mat4& model,
                               const glm::vec3& expected_position,
                               float expected_width,
                               float expected_height) {
  ExpectFiniteMat4(model);

  glm::vec3 col_x(model[0]);
  glm::vec3 col_y(model[1]);
  glm::vec3 col_z(model[2]);
  glm::vec3 pos(model[3]);

  EXPECT_NEAR(pos.x, expected_position.x, 1e-4f);
  EXPECT_NEAR(pos.y, expected_position.y, 1e-4f);
  EXPECT_NEAR(pos.z, expected_position.z, 1e-4f);
  EXPECT_NEAR(model[3][3], 1.0f, 1e-5f);

  EXPECT_NEAR(glm::length(col_x), expected_width, 1e-4f);
  EXPECT_NEAR(glm::length(col_y), 1.0f, 1e-4f);
  EXPECT_NEAR(glm::length(col_z), expected_height, 1e-4f);

  glm::vec3 right = col_x / expected_width;
  glm::vec3 forward = col_y;
  glm::vec3 up = col_z / expected_height;

  EXPECT_NEAR(glm::dot(right, forward), 0.0f, 1e-4f);
  EXPECT_NEAR(glm::dot(right, up), 0.0f, 1e-4f);
  EXPECT_NEAR(glm::dot(forward, up), 0.0f, 1e-4f);

  // Right-handed basis preserves CCW front-face winding.
  EXPECT_NEAR(glm::determinant(glm::mat3(right, forward, up)), 1.0f, 1e-4f);
}

void ExpectVec3Near(const glm::vec3& actual, const glm::vec3& expected, float tol = 1e-4f) {
  EXPECT_NEAR(actual.x, expected.x, tol);
  EXPECT_NEAR(actual.y, expected.y, tol);
  EXPECT_NEAR(actual.z, expected.z, tol);
}

TEST(DrawDataTest, SphericalCircleBillboardFacesCameraFromAllDirections) {
  TextureManager texture_manager({}, nullptr);
  Room room;
  Theme theme;
  HealthBarSettings health_bar;

  Target target;
  target.position = glm::vec3(2.0f, 5.0f, -1.0f);
  target.radius = 2.5f;

  const std::vector<glm::vec3> camera_offsets = {
      glm::vec3(0.0f, -10.0f, 0.0f),  // default front
      glm::vec3(0.0f, 10.0f, 0.0f),   // directly behind (180 deg)
      glm::vec3(10.0f, 0.0f, 0.0f),   // side
      glm::vec3(0.0f, 0.0f, 10.0f),   // directly above
      glm::vec3(0.0f, 0.0f, -10.0f),  // directly below
      glm::vec3(6.0f, -8.0f, 5.0f),   // diagonal 3D
      glm::vec3(-4.0f, 7.0f, -9.0f),  // opposite diagonal 3D
  };

  for (const glm::vec3& offset : camera_offsets) {
    LookAtInfo look_at{};
    look_at.position = target.position + offset;

    DrawData draw_data;
    GetDrawDataForScenario(glm::mat4(1.0f),
                           room,
                           /*draw_center=*/false,
                           theme,
                           health_bar,
                           {target},
                           look_at,
                           texture_manager,
                           &draw_data);

    ASSERT_EQ(draw_data.solid_circles.size(), 1u);
    const glm::mat4& model = draw_data.solid_circles[0].transform;
    ExpectValidBillboardModel(model, target.position, target.radius, target.radius);

    // Local -Y is the front-face normal and must point directly at the camera.
    glm::vec3 front_normal = -glm::vec3(model[1]);
    ExpectVec3Near(front_normal, glm::normalize(offset));
  }

  // Degenerate case: camera coincides with target center.
  LookAtInfo same_pos{};
  same_pos.position = target.position;
  DrawData draw_data;
  GetDrawDataForScenario(glm::mat4(1.0f),
                         room,
                         /*draw_center=*/false,
                         theme,
                         health_bar,
                         {target},
                         same_pos,
                         texture_manager,
                         &draw_data);
  ASSERT_EQ(draw_data.solid_circles.size(), 1u);
  ExpectValidBillboardModel(
      draw_data.solid_circles[0].transform, target.position, target.radius, target.radius);
}

TEST(DrawDataTest, HealthBarBillboardIsZLockedAndSplitsSeamlessly) {
  TextureManager texture_manager({}, nullptr);
  Room room;
  Theme theme;
  HealthBarSettings health_bar;
  health_bar.set_show(true);

  Target target;
  target.position = glm::vec3(1.0f, 2.0f, 3.0f);
  target.radius = 2.0f;
  target.health_clicks = 4;
  target.click_count = 3;  // 25% health remaining.

  LookAtInfo look_at{};
  // Camera elevated and off to the right/behind so horizontal facing differs from 3D vector.
  look_at.position = target.position + glm::vec3(6.0f, 8.0f, 20.0f);

  DrawData draw_data;
  GetDrawDataForScenario(glm::mat4(1.0f),
                         room,
                         /*draw_center=*/false,
                         theme,
                         health_bar,
                         {target},
                         look_at,
                         texture_manager,
                         &draw_data);

  ASSERT_EQ(draw_data.solid_quads.size(), 2u);

  const float full_width = target.radius * 2.8f;
  const float height = full_width * 0.18f;
  const float height_above = height * 0.35f;
  const glm::vec3 center =
      target.position + glm::vec3(0.0f, 0.0f, height_above + target.radius + height * 0.5f);

  const glm::vec3 expected_front = glm::normalize(glm::vec3(6.0f, 8.0f, 0.0f));
  const glm::vec3 expected_up(0.0f, 0.0f, 1.0f);
  const glm::vec3 expected_right = glm::cross(expected_up, expected_front);

  const glm::mat4& health_model = draw_data.solid_quads[0].transform;
  const glm::mat4& bg_model = draw_data.solid_quads[1].transform;

  ExpectValidBillboardModel(health_model,
                            center + expected_right * ((0.25f - 1.0f) * 0.5f * full_width),
                            full_width * 0.25f,
                            height);
  ExpectValidBillboardModel(
      bg_model, center + expected_right * (0.25f * 0.5f * full_width), full_width * 0.75f, height);

  // Front normals face horizontally toward camera and up stays world +Z.
  ExpectVec3Near(-glm::vec3(health_model[1]), expected_front);
  ExpectVec3Near(glm::normalize(glm::vec3(health_model[2])), expected_up);
  ExpectVec3Near(-glm::vec3(bg_model[1]), expected_front);
  ExpectVec3Near(glm::normalize(glm::vec3(bg_model[2])), expected_up);

  // Right edge of health segment meets left edge of background segment exactly.
  glm::vec3 health_right_edge = glm::vec3(health_model * glm::vec4(0.5f, 0.0f, 0.0f, 1.0f));
  glm::vec3 bg_left_edge = glm::vec3(bg_model * glm::vec4(-0.5f, 0.0f, 0.0f, 1.0f));
  ExpectVec3Near(health_right_edge, bg_left_edge);

  // Degenerate case: camera directly above health bar produces finite valid quad.
  target.click_count = 0;  // 100% health -> single quad.
  look_at.position = target.position + glm::vec3(0.0f, 0.0f, 15.0f);
  draw_data.Clear();
  GetDrawDataForScenario(glm::mat4(1.0f),
                         room,
                         /*draw_center=*/false,
                         theme,
                         health_bar,
                         {target},
                         look_at,
                         texture_manager,
                         &draw_data);
  ASSERT_EQ(draw_data.solid_quads.size(), 1u);
  ExpectValidBillboardModel(draw_data.solid_quads[0].transform, center, full_width, height);
}

TEST(DrawDataTest, PillCylinderBillboardWorksForVerticalAndTiltedAxes) {
  TextureManager texture_manager({}, nullptr);
  Room room;
  Theme theme;
  theme.mutable_center_target_color()->set_r(255);
  HealthBarSettings health_bar;

  Target pill;
  pill.is_pill = true;
  pill.position = glm::vec3(0.0f, 10.0f, 0.0f);
  pill.radius = 1.5f;
  pill.height = 7.0f;  // cylinder height = 7 - 3 = 4.
  pill.pill_up = glm::normalize(glm::vec3(1.0f, 0.0f, 1.0f));

  LookAtInfo look_at{};
  look_at.position = glm::vec3(0.0f, 0.0f, 2.0f);

  const float cyl_height = pill.height - pill.radius * 2.0f;
  const glm::vec3 to_cam = look_at.position - pill.position;
  const glm::vec3 expected_right = glm::normalize(glm::cross(pill.pill_up, to_cam));
  const glm::vec3 expected_front = glm::cross(expected_right, pill.pill_up);

  // Without center: billboarded cylinder quad + 2 cap circles.
  {
    DrawData draw_data;
    GetDrawDataForScenario(glm::mat4(1.0f),
                           room,
                           /*draw_center=*/false,
                           theme,
                           health_bar,
                           {pill},
                           look_at,
                           texture_manager,
                           &draw_data);

    ASSERT_EQ(draw_data.solid_quads.size(), 1u);
    ASSERT_EQ(draw_data.solid_circles.size(), 2u);
    const glm::mat4& quad_model = draw_data.solid_quads[0].transform;
    ExpectValidBillboardModel(quad_model, pill.position, pill.radius * 2.0f, cyl_height);
    ExpectVec3Near(glm::normalize(glm::vec3(quad_model[2])), pill.pill_up);
    ExpectVec3Near(-glm::vec3(quad_model[1]), expected_front);
  }

  // With center: 3D cylinder + center quad offset toward camera + 2 cap circles.
  {
    DrawData draw_data;
    GetDrawDataForScenario(glm::mat4(1.0f),
                           room,
                           /*draw_center=*/true,
                           theme,
                           health_bar,
                           {pill},
                           look_at,
                           texture_manager,
                           &draw_data);

    ASSERT_EQ(draw_data.solid_cylinders.size(), 1u);
    ASSERT_EQ(draw_data.solid_quads.size(), 1u);
    ASSERT_EQ(draw_data.solid_circles.size(), 2u);

    const glm::mat4& cyl_model = draw_data.solid_cylinders[0].transform;
    ExpectFiniteMat4(cyl_model);
    ExpectVec3Near(glm::normalize(glm::vec3(cyl_model[2])), pill.pill_up);
    EXPECT_NEAR(glm::length(glm::vec3(cyl_model[2])), cyl_height, 1e-4f);
    EXPECT_NEAR(glm::length(glm::vec3(cyl_model[0])), pill.radius, 1e-4f);
    EXPECT_NEAR(glm::length(glm::vec3(cyl_model[1])), pill.radius, 1e-4f);

    const glm::vec3 expected_front_pos = pill.position + expected_front * (pill.radius + 0.05f);
    const glm::mat4& center_quad = draw_data.solid_quads[0].transform;
    ExpectValidBillboardModel(
        center_quad, expected_front_pos, pill.radius * 2.0f * 0.2f, cyl_height);
    ExpectVec3Near(-glm::vec3(center_quad[1]), expected_front);
  }
}

TEST(DrawDataTest, PillTargetDrawsHealthBarAboveTopCap) {
  TextureManager texture_manager({}, nullptr);
  Room room;
  Theme theme;
  HealthBarSettings health_bar;
  health_bar.set_show(true);

  Target pill;
  pill.is_pill = true;
  pill.position = glm::vec3(1.0f, 10.0f, 2.0f);
  pill.radius = 2.0f;
  pill.height = 10.0f;  // top of pill is at z = 2 + 5 = 7.
  pill.pill_up = glm::vec3(0.0f, 0.0f, 1.0f);
  pill.health_clicks = 4;
  pill.click_count = 1;  // 75% health remaining.

  LookAtInfo look_at{};
  look_at.position = glm::vec3(1.0f, 0.0f, 2.0f);

  const float full_width = pill.radius * 2.8f;
  const float bar_height = full_width * 0.18f;
  const float height_above = bar_height * 0.35f;
  const glm::vec3 expected_center =
      pill.position + glm::vec3(0.0f, 0.0f, pill.height * 0.5f + height_above + bar_height * 0.5f);
  const glm::vec3 expected_right(1.0f, 0.0f, 0.0f);

  // Damaged vertical pill: renders full 3D pill (cylinder + 2 cap spheres) and 2 health bar quads.
  {
    DrawData draw_data;
    GetDrawDataForScenario(glm::mat4(1.0f),
                           room,
                           /*draw_center=*/false,
                           theme,
                           health_bar,
                           {pill},
                           look_at,
                           texture_manager,
                           &draw_data);

    ASSERT_EQ(draw_data.solid_cylinders.size(), 1u);
    ASSERT_EQ(draw_data.solid_spheres.size(), 2u);
    EXPECT_TRUE(draw_data.solid_circles.empty());
    ASSERT_EQ(draw_data.solid_quads.size(), 2u);

    ExpectValidBillboardModel(
        draw_data.solid_quads[0].transform,
        expected_center + expected_right * ((0.75f - 1.0f) * 0.5f * full_width),
        full_width * 0.75f,
        bar_height);
    ExpectValidBillboardModel(draw_data.solid_quads[1].transform,
                              expected_center + expected_right * (0.75f * 0.5f * full_width),
                              full_width * 0.25f,
                              bar_height);
  }

  // Respects only_damaged when pill is at full health.
  {
    Target undamaged_pill = pill;
    undamaged_pill.click_count = 0;
    HealthBarSettings only_damaged_settings = health_bar;
    only_damaged_settings.set_only_damaged(true);

    DrawData draw_data;
    GetDrawDataForScenario(glm::mat4(1.0f),
                           room,
                           /*draw_center=*/false,
                           theme,
                           only_damaged_settings,
                           {undamaged_pill},
                           look_at,
                           texture_manager,
                           &draw_data);

    EXPECT_TRUE(draw_data.solid_quads.empty());
  }

  // Tilted pill clears the highest vertical extent of the tilted capsule.
  {
    Target tilted_pill = pill;
    tilted_pill.click_count = 0;  // 100% health -> single quad.
    tilted_pill.pill_up = glm::normalize(glm::vec3(1.0f, 0.0f, 1.0f));
    const float cyl_height = tilted_pill.height - tilted_pill.radius * 2.0f;
    const float expected_top_offset =
        std::abs(tilted_pill.pill_up.z) * (cyl_height * 0.5f) + tilted_pill.radius;
    const glm::vec3 tilted_bar_center =
        tilted_pill.position +
        glm::vec3(0.0f, 0.0f, expected_top_offset + height_above + bar_height * 0.5f);

    DrawData draw_data;
    GetDrawDataForScenario(glm::mat4(1.0f),
                           room,
                           /*draw_center=*/false,
                           theme,
                           health_bar,
                           {tilted_pill},
                           look_at,
                           texture_manager,
                           &draw_data);

    ASSERT_EQ(draw_data.solid_quads.size(), 1u);
    ExpectValidBillboardModel(
        draw_data.solid_quads[0].transform, tilted_bar_center, full_width, bar_height);
  }
}

}  // namespace
}  // namespace aim
