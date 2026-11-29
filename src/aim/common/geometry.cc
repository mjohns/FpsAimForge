#include "geometry.h"

#include "glm/geometric.hpp"
#include "glm/glm.hpp"                   // IWYU pragma: keep
#include "glm/gtc/matrix_transform.hpp"  // IWYU pragma: keep
#include "glm/trigonometric.hpp"

#define GLM_ENABLE_EXPERIMENTAL
#include "glm/gtx/intersect.hpp"

namespace aim {

glm::vec2 GetRandomPositionOnWall(const Wall& wall, Random& rand) {
  return glm::vec2(rand.GetInRange(-0.5, 0.5) * wall.width,
                   rand.GetInRange(-0.5, 0.5) * wall.height);
}

glm::vec2 GetRandomPositionInEllipse(float radius_x, float radius_y, Random& rand) {
  float r = sqrt(rand.GetInRange(0, 1));
  float rotate_radians = glm::radians(rand.GetInRange(0, 360));

  double x = r * std::cos(rotate_radians);
  double y = r * std::sin(rotate_radians);

  return glm::vec2(x * radius_x, y * radius_y);
}

glm::vec2 GetRandomPositionOnCircle(float radius, Random& rand) {
  if (radius <= 0) {
    return glm::vec2(0);
  }
  float rotate_radians = glm::radians(rand.GetInRange(0, 360));
  double x = radius * std::cos(rotate_radians);
  double y = radius * std::sin(rotate_radians);
  return glm::vec2(x, y);
}

glm::vec2 GetRandomPositionInCircle(float min_radius, float max_radius, Random& rand) {
  float min_r = std::max(0.0f, min_radius);
  float max_r = std::max(0.0f, max_radius);
  if (min_r > max_r) {
    std::swap(min_r, max_r);
  }
  float r = std::sqrt(rand.GetInRange(min_r * min_r, max_r * max_r));
  return GetRandomPositionOnCircle(r, rand);
}

glm::vec2 GetRandomPositionInRectangle(float width, float height, Random& rand) {
  return glm::vec2(rand.GetInRange(-0.5, 0.5) * width, rand.GetInRange(-0.5, 0.5) * height);
}

glm::vec2 GetRandomPositionInRectangle(
    float width, float height, float inner_width, float inner_height, Random& rand) {
  if (inner_height <= 0 && inner_width <= 0) {
    return GetRandomPositionInRectangle(width, height, rand);
  }
  if (inner_height <= 0) {
    inner_height = height;
  }
  if (inner_width <= 0) {
    inner_width = width;
  }

  inner_width = std::clamp(inner_width, 0.0f, std::max(0.0f, width));
  inner_height = std::clamp(inner_height, 0.0f, std::max(0.0f, height));

  float top_width = width;
  float top_height = height - inner_height;

  float side_width = width - inner_width;
  float side_height = inner_height;

  float top_area = top_width * top_height;
  float side_area = side_width * side_height;
  float total_area = top_area + side_area;
  if (total_area <= 0.0f) {
    return GetRandomPositionInRectangle(width, height, rand);
  }
  float top_percent = top_area / total_area;
  if (rand.FlipCoin(top_percent)) {
    // Place in top.
    glm::vec2 p = GetRandomPositionInRectangle(top_width, top_height, rand);
    if (p.y < 0) {
      p.y -= (inner_height * 0.5);
    } else {
      p.y += (inner_height * 0.5);
    }
    return p;
  } else {
    // Place on side.
    glm::vec2 p = GetRandomPositionInRectangle(side_width, side_height, rand);
    if (p.x < 0) {
      p.x -= (inner_width * 0.5);
    } else {
      p.x += (inner_width * 0.5);
    }
    return p;
  }
}

bool IsPointInEllipse(const glm::vec2& point, float x_radius, float y_radius) {
  if (x_radius <= 0 || y_radius <= 0) {
    return false;
  }
  double normalized_x = point.x / x_radius;
  double normalized_y = point.y / y_radius;

  return (normalized_x * normalized_x + normalized_y * normalized_y) <= 1.0;
}

bool IsPointInCircle(const glm::vec2& point, float radius) {
  return IsPointInEllipse(point, radius, radius);
}

bool IsPointInRectangle(const glm::vec2& point,
                        const glm::vec2& bottom_left,
                        glm::vec2& top_right) {
  return point.x >= bottom_left.x && point.x <= top_right.x && point.y >= bottom_left.y &&
         point.y <= top_right.y;
}

glm::vec2 RotateRadians(const glm::vec2& v, float radians) {
  const float cos_theta = cos(radians);
  const float sin_theta = sin(radians);
  return glm::vec2(v.x * cos_theta - v.y * sin_theta, v.x * sin_theta + v.y * cos_theta);
}

glm::vec2 RotateDegrees(const glm::vec2& v, float degrees) {
  return RotateRadians(v, glm::radians<float>(degrees));
}

glm::vec3 PointBetween(const glm::vec3& start, const glm::vec3& end, float percent_across) {
  return ((end - start) * percent_across) + start;
}

bool IntersectRayCylinder(const glm::vec3& mid_point,
                          const glm::vec3& cylinder_up,
                          float radius,
                          const glm::vec3& origin,
                          const glm::vec3& direction,
                          float* intersection_distance,
                          float* intersection_height) {
  float up_len = glm::length(cylinder_up);
  if (up_len <= 1e-6f || radius < 0.0f) {
    return false;
  }
  glm::vec3 axis = cylinder_up / up_len;
  glm::vec3 oc = origin - mid_point;

  float d_dot_a = glm::dot(direction, axis);
  float oc_dot_a = glm::dot(oc, axis);
  glm::vec3 d_perp = direction - d_dot_a * axis;
  glm::vec3 oc_perp = oc - oc_dot_a * axis;

  float a = glm::dot(d_perp, d_perp);
  if (a <= 1e-8f) {
    return false;
  }

  float hb = glm::dot(oc_perp, d_perp);
  float c = glm::dot(oc_perp, oc_perp) - radius * radius;
  float disc = hb * hb - a * c;
  if (disc < 0.0f) {
    return false;
  }

  float sqrt_disc = std::sqrt(disc);
  float t = (-hb - sqrt_disc) / a;
  if (t < 0.0f) {
    t = (-hb + sqrt_disc) / a;
    if (t < 0.0f) {
      return false;
    }
  }

  *intersection_distance = t;
  *intersection_height = oc_dot_a + t * d_dot_a;
  return true;
}

bool IntersectRayPill(const Pill& pill,
                      const glm::vec3& origin,
                      const glm::vec3& direction,
                      float* intersection_distance) {
  float full_pill_height = pill.height;
  float diameter = pill.radius * 2.0f;
  if (diameter >= full_pill_height) {
    return IntersectRaySphere(pill.position, pill.radius, origin, direction, intersection_distance);
  }

  float up_len = glm::length(pill.up);
  if (up_len <= 1e-6f) {
    return IntersectRaySphere(pill.position, pill.radius, origin, direction, intersection_distance);
  }
  glm::vec3 axis = pill.up / up_len;
  float half_cylinder_height = (full_pill_height - diameter) * 0.5f;

  bool hit = false;
  float best_distance = 0.0f;
  auto record_hit = [&](float dist) {
    if (!hit || dist < best_distance) {
      hit = true;
      best_distance = dist;
    }
  };

  float cylinder_intersection_distance = 0.0f;
  float cylinder_intersection_height = 0.0f;
  if (IntersectRayCylinder(pill.position,
                           axis,
                           pill.radius,
                           origin,
                           direction,
                           &cylinder_intersection_distance,
                           &cylinder_intersection_height)) {
    if (std::abs(cylinder_intersection_height) <= half_cylinder_height) {
      record_hit(cylinder_intersection_distance);
    }
  }

  float cap_distance = 0.0f;
  glm::vec3 top_sphere = pill.position + axis * half_cylinder_height;
  if (IntersectRaySphere(top_sphere, pill.radius, origin, direction, &cap_distance)) {
    record_hit(cap_distance);
  }
  glm::vec3 bottom_sphere = pill.position - axis * half_cylinder_height;
  if (IntersectRaySphere(bottom_sphere, pill.radius, origin, direction, &cap_distance)) {
    record_hit(cap_distance);
  }

  if (hit) {
    *intersection_distance = best_distance;
  }
  return hit;
}

bool IntersectRaySphere(const glm::vec3& position,
                        float radius,
                        const glm::vec3& origin,
                        const glm::vec3& direction,
                        float* intersection_distance) {
  glm::vec3 intersection_point;
  glm::vec3 intersection_normal;
  bool is_hit = glm::intersectRaySphere(
      origin, direction, position, radius, intersection_point, intersection_normal);
  if (is_hit) {
    *intersection_distance = glm::length(intersection_point - origin);
  }
  return is_hit;
}

// Axes must be normalized.
glm::mat4 MakeCoordinateSystemTransform(const glm::vec3& x_axis,
                                        const glm::vec3& y_axis,
                                        const glm::vec3& z_axis) {
  // clang-format off
  glm::mat4 rotation = glm::mat4(
      x_axis.x, y_axis.x, z_axis.x, 0.0f,
      x_axis.y, y_axis.y, z_axis.y, 0.0f,
      x_axis.z, y_axis.z, z_axis.z, 0.0f,
      0.0f,     0.0f,     0.0f,     1.0f
  );
  // clang-format on
  return rotation;
}

std::optional<float> GetNormalizedMissedShotDistance(const glm::vec3& camera_position,
                                                     const glm::vec3& look_at,
                                                     const glm::vec3& position) {
  glm::vec3 direction_to_point = glm::normalize(position - camera_position);
  // Find distance on a normalized plane 1 unit in front of the camera position.
  glm::vec3 plane_origin = camera_position + look_at;
  float plane_distance;
  bool has_plane_intersection = glm::intersectRayPlane(
      camera_position, direction_to_point, plane_origin, look_at, plane_distance);
  if (!has_plane_intersection) {
    return {};
  }
  glm::vec3 intersection_point = camera_position + direction_to_point * plane_distance;
  return glm::length(plane_origin - intersection_point);
}

std::optional<float> GetMissedShotDistance(const glm::vec3& camera_position,
                                           const glm::vec3& look_at,
                                           const glm::vec3& position) {
  glm::vec3 plane_origin = position;
  float plane_distance;
  bool has_plane_intersection =
      glm::intersectRayPlane(camera_position, look_at, plane_origin, look_at, plane_distance);
  if (!has_plane_intersection) {
    return {};
  }
  glm::vec3 intersection_point = camera_position + look_at * plane_distance;
  return glm::length(plane_origin - intersection_point);
}

std::optional<float> GetPillMissedShotDistance(const glm::vec3& camera_position,
                                               const glm::vec3& look_at,
                                               const glm::vec3& position,
                                               float pill_height) {
  glm::vec3 plane_origin = position;

  // The plane will be oriented vertically in z direction regardless of look_at matching the pill
  // orientation.
  glm::vec3 plane_normal = look_at;
  plane_normal.z = 0;

  float plane_distance;
  bool has_plane_intersection =
      glm::intersectRayPlane(camera_position, look_at, plane_origin, plane_normal, plane_distance);
  if (!has_plane_intersection) {
    return {};
  }

  glm::vec3 intersection_point = camera_position + look_at * plane_distance;

  // Adjust z of poisiton to be closest to hit along the pill's center line.
  float height_half = std::max(0.0f, pill_height / 2.0f);

  glm::vec3 center_position = position;
  center_position.z = intersection_point.z;

  float max_z = position.z + height_half;
  float min_z = position.z - height_half;
  if (center_position.z > max_z) {
    center_position.z = max_z;
    return GetMissedShotDistance(camera_position, look_at, center_position);
  }
  if (center_position.z < min_z) {
    center_position.z = min_z;
    return GetMissedShotDistance(camera_position, look_at, center_position);
  }

  return glm::length(center_position - intersection_point);
}

glm::vec2 MirrorVector(const glm::vec2& v, const glm::vec2& n) {
  return glm::reflect(v, RotateRadians(glm::normalize(n), glm::half_pi<float>()));
}

}  // namespace aim
