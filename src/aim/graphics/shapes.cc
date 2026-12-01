#include "shapes.h"

#include <array>
#include <cmath>

#include "aim/common/geometry.h"
#include "glm/geometric.hpp"
#include "glm/gtc/constants.hpp"
#include "glm/gtc/matrix_transform.hpp"
#include "glm/mat4x4.hpp"
#include "glm/vec3.hpp"

namespace aim {
namespace {

// Symmetric spherical linear interpolation between unit vectors a and b at fraction k / n.
// Exact symmetry under (a, b, k) <-> (b, a, n - k) keeps shared icosahedron edges watertight.
glm::vec3 SlerpUnit(const glm::vec3& a, const glm::vec3& b, int k, int n) {
  if (k <= 0) {
    return a;
  }
  if (k >= n) {
    return b;
  }
  float t = static_cast<float>(k) / static_cast<float>(n);
  float u = static_cast<float>(n - k) / static_cast<float>(n);
  float dot = glm::clamp(glm::dot(a, b), -1.0f, 1.0f);
  float omega = std::acos(dot);
  float sin_omega = std::sin(omega);
  if (sin_omega < 1e-5f) {
    return glm::normalize(u * a + t * b);
  }
  float wa = std::sin(u * omega) / sin_omega;
  float wb = std::sin(t * omega) / sin_omega;
  return glm::normalize(wa * a + wb * b);
}

// Recursively triangulates a convex CCW arc [start, end] on an N-vertex circle (wrapping end == N
// to 0). Emits the largest chord triangles first and subdivides depth-first to eliminate the
// center-hub singularity and minimize total interior edge length (2x2 pixel-quad overdraw).
void TriangulateCircleArc(int start,
                          int end,
                          const std::vector<glm::vec3>& perimeter,
                          std::vector<glm::vec3>* vertices) {
  if (end - start <= 1) {
    return;
  }
  const int num_segments = static_cast<int>(perimeter.size());
  int mid = start + (end - start) / 2;
  vertices->push_back(perimeter[start]);
  vertices->push_back(perimeter[mid]);
  vertices->push_back(perimeter[end % num_segments]);

  TriangulateCircleArc(start, mid, perimeter, vertices);
  TriangulateCircleArc(mid, end, perimeter, vertices);
}

}  // namespace

std::vector<glm::vec3> GenerateSphereVertices(int frequency) {
  std::vector<glm::vec3> vertices;
  if (frequency < 1) {
    return vertices;
  }

  const float t = (1.0f + std::sqrt(5.0f)) / 2.0f;

  // Define the 12 vertices of an icosahedron.
  const std::array<glm::vec3, 12> p = {
      glm::normalize(glm::vec3(-1.0f, t, 0.0f)),
      glm::normalize(glm::vec3(1.0f, t, 0.0f)),
      glm::normalize(glm::vec3(-1.0f, -t, 0.0f)),
      glm::normalize(glm::vec3(1.0f, -t, 0.0f)),
      glm::normalize(glm::vec3(0.0f, -1.0f, t)),
      glm::normalize(glm::vec3(0.0f, 1.0f, t)),
      glm::normalize(glm::vec3(0.0f, -1.0f, -t)),
      glm::normalize(glm::vec3(0.0f, 1.0f, -t)),
      glm::normalize(glm::vec3(t, 0.0f, -1.0f)),
      glm::normalize(glm::vec3(t, 0.0f, 1.0f)),
      glm::normalize(glm::vec3(-t, 0.0f, -1.0f)),
      glm::normalize(glm::vec3(-t, 0.0f, 1.0f)),
  };

  constexpr std::array<std::array<int, 3>, 20> kFaces = {{
      {0, 11, 5},  {0, 5, 1},   {0, 1, 7},   {0, 7, 10},  {0, 10, 11},
      {1, 5, 9},   {5, 11, 4},  {11, 10, 2}, {10, 7, 6},  {7, 1, 8},
      {3, 9, 4},   {3, 4, 2},   {3, 2, 6},   {3, 6, 8},   {3, 8, 9},
      {4, 9, 5},   {2, 4, 11},  {6, 2, 10},  {8, 6, 7},   {9, 8, 1},
  }};

  vertices.reserve(static_cast<size_t>(kFaces.size()) * frequency * frequency * 3);

  std::vector<glm::vec3> row_prev;
  std::vector<glm::vec3> row_curr;
  row_prev.reserve(frequency + 1);
  row_curr.reserve(frequency + 1);

  for (const auto& face : kFaces) {
    const glm::vec3& v0 = p[face[0]];
    const glm::vec3& v1 = p[face[1]];
    const glm::vec3& v2 = p[face[2]];

    row_prev.clear();
    row_prev.push_back(v0);

    for (int r = 1; r <= frequency; ++r) {
      glm::vec3 left = SlerpUnit(v0, v1, r, frequency);
      glm::vec3 right = SlerpUnit(v0, v2, r, frequency);

      row_curr.clear();
      for (int c = 0; c <= r; ++c) {
        row_curr.push_back(SlerpUnit(left, right, c, r));
      }

      for (int c = 0; c < r; ++c) {
        vertices.push_back(row_prev[c]);
        vertices.push_back(row_curr[c]);
        vertices.push_back(row_curr[c + 1]);

        if (c + 1 < r) {
          vertices.push_back(row_prev[c]);
          vertices.push_back(row_curr[c + 1]);
          vertices.push_back(row_prev[c + 1]);
        }
      }

      row_prev.swap(row_curr);
    }
  }

  return vertices;
}

void PushFloats(std::vector<float>* list,
                const glm::vec3& v1,
                const glm::vec2& t1,
                const glm::vec3& v2,
                const glm::vec2& t2,
                const glm::vec3& v3,
                const glm::vec2& t3) {
  list->push_back(v1.x);
  list->push_back(v1.y);
  list->push_back(v1.z);
  list->push_back(t1.x);
  list->push_back(t1.y);

  list->push_back(v2.x);
  list->push_back(v2.y);
  list->push_back(v2.z);
  list->push_back(t2.x);
  list->push_back(t2.y);

  list->push_back(v3.x);
  list->push_back(v3.y);
  list->push_back(v3.z);
  list->push_back(t3.x);
  list->push_back(t3.y);
}

std::vector<VertexAndTexCoord> GenerateCylinderWallVertices(int num_segments) {
  const float radians_per_segment = glm::two_pi<float>() / (float)num_segments;
  const float cos_theta = cos(radians_per_segment);
  const float sin_theta = sin(radians_per_segment);

  std::vector<VertexAndTexCoord> vertices;
  vertices.reserve(num_segments * 6);

  glm::vec2 current_point(0, -1);
  float tx_step = 1.0f / num_segments;
  float ty_top = 0.0f;
  float ty_bottom = 1.0f;
  for (int i = 0; i < num_segments; ++i) {
    float next_x = current_point.x * cos_theta - current_point.y * sin_theta;
    float next_y = current_point.x * sin_theta + current_point.y * cos_theta;

    float tx_right = i * tx_step;
    float tx_left = tx_right + tx_step;

    glm::vec2 next_point(next_x, next_y);

    VertexAndTexCoord bottom_right;
    VertexAndTexCoord top_right;
    VertexAndTexCoord bottom_left;
    VertexAndTexCoord top_left;

    bottom_right.vertex = glm::vec3(current_point.x, current_point.y, -0.5);
    top_right.vertex = glm::vec3(current_point.x, current_point.y, 0.5);

    bottom_left.vertex = glm::vec3(next_point.x, next_point.y, -0.5);
    top_left.vertex = glm::vec3(next_point.x, next_point.y, 0.5);

    bottom_right.tex_coord = glm::vec2(tx_right, ty_bottom);
    top_right.tex_coord = glm::vec2(tx_right, ty_top);

    bottom_left.tex_coord = glm::vec2(tx_left, ty_bottom);
    top_left.tex_coord = glm::vec2(tx_left, ty_top);

    vertices.push_back(bottom_right);
    vertices.push_back(top_right);
    vertices.push_back(bottom_left);

    vertices.push_back(top_right);
    vertices.push_back(top_left);
    vertices.push_back(bottom_left);

    current_point = next_point;
  }

  return vertices;
}

std::vector<glm::vec3> GenerateCylinderVertices(int num_segments) {
  const float radians_per_segment = glm::two_pi<float>() / (float)num_segments;
  const float cos_theta = cos(radians_per_segment);
  const float sin_theta = sin(radians_per_segment);

  std::vector<glm::vec3> vertices;
  vertices.reserve(num_segments * 6);

  glm::vec2 current_point(0, -1);
  float tx_step = 1.0f / num_segments;
  float ty_top = 1.0f;
  float ty_bottom = 0.0f;
  for (int i = 0; i < num_segments; ++i) {
    float next_x = current_point.x * cos_theta - current_point.y * sin_theta;
    float next_y = current_point.x * sin_theta + current_point.y * cos_theta;

    glm::vec2 next_point(next_x, next_y);

    glm::vec3 bottom_right(current_point.x, current_point.y, -0.5);
    glm::vec3 top_right(current_point.x, current_point.y, 0.5);

    glm::vec3 bottom_left(next_point.x, next_point.y, -0.5);
    glm::vec3 top_left(next_point.x, next_point.y, 0.5);

    // Add two triangles.
    vertices.push_back(bottom_right);
    vertices.push_back(bottom_left);
    vertices.push_back(top_right);

    vertices.push_back(top_right);
    vertices.push_back(bottom_left);
    vertices.push_back(top_left);

    current_point = next_point;
  }

  return vertices;
}

std::vector<VertexAndTexCoord> GenerateQuadVertices() {
  VertexAndTexCoord bottom_right;
  VertexAndTexCoord bottom_left;
  VertexAndTexCoord top_left;
  VertexAndTexCoord top_right;

  bottom_right.vertex = glm::vec3(0.5f, 0.0f, -0.5f);
  bottom_left.vertex = glm::vec3(-0.5f, 0.0f, -0.5f);
  top_left.vertex = glm::vec3(-0.5f, 0.0f, 0.5f);
  top_right.vertex = glm::vec3(0.5f, 0.0f, 0.5f);

  bottom_right.tex_coord = glm::vec2(1.0f, 1.0f);
  bottom_left.tex_coord = glm::vec2(0.0f, 1.0f);
  top_left.tex_coord = glm::vec2(0.0f, 0.0f);
  top_right.tex_coord = glm::vec2(1.0f, 0.0f);

  std::vector<VertexAndTexCoord> vertices = {
      bottom_right,
      top_right,
      top_left,
      top_left,
      bottom_left,
      bottom_right,
  };
  return vertices;
}

std::vector<glm::vec3> GenerateCircleVertices(int num_segments) {
  std::vector<glm::vec3> vertices;
  if (num_segments < 3) {
    return vertices;
  }

  std::vector<glm::vec3> perimeter;
  perimeter.reserve(num_segments);
  const float radians_per_segment = glm::two_pi<float>() / static_cast<float>(num_segments);
  for (int i = 0; i < num_segments; ++i) {
    float angle = radians_per_segment * static_cast<float>(i);
    perimeter.emplace_back(std::cos(angle), 0.0f, std::sin(angle));
  }

  vertices.reserve(static_cast<size_t>(num_segments - 2) * 3);
  int half = num_segments / 2;
  TriangulateCircleArc(0, half, perimeter, &vertices);
  TriangulateCircleArc(half, num_segments, perimeter, &vertices);

  return vertices;
}

}  // namespace aim
