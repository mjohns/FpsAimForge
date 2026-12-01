#include "shapes.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <unordered_map>

#include "glm/geometric.hpp"
#include "glm/gtc/constants.hpp"
#include "glm/vec3.hpp"

namespace aim {
namespace {

// Recursively triangulates a convex CCW arc [start, end] on an N-vertex circle (wrapping end == N
// to 0). Emits the largest chord triangles first and subdivides depth-first to minimize total
// interior edge length (low 2x2 pixel-quad overdraw) and preserve vertex cache locality.
void TriangulateCircleArc(int start, int end, int num_segments, std::vector<u16>* indices) {
  if (end - start <= 1) {
    return;
  }
  int mid = start + (end - start) / 2;
  indices->push_back(static_cast<u16>(start));
  indices->push_back(static_cast<u16>(mid));
  indices->push_back(static_cast<u16>(end % num_segments));

  TriangulateCircleArc(start, mid, num_segments, indices);
  TriangulateCircleArc(mid, end, num_segments, indices);
}

IndexedMesh GenerateCylinderMeshImpl(int num_segments, bool inward_facing) {
  IndexedMesh mesh;
  if (num_segments < 3) {
    return mesh;
  }
  assert(num_segments * 2 <= std::numeric_limits<u16>::max());

  mesh.vertices.reserve(static_cast<size_t>(num_segments) * 2);
  const float radians_per_segment = glm::two_pi<float>() / static_cast<float>(num_segments);
  for (int i = 0; i < num_segments; ++i) {
    float angle = -glm::half_pi<float>() + radians_per_segment * static_cast<float>(i);
    float x = std::cos(angle);
    float y = std::sin(angle);
    mesh.vertices.emplace_back(x, y, -0.5f);
    mesh.vertices.emplace_back(x, y, 0.5f);
  }

  mesh.indices.reserve(static_cast<size_t>(num_segments) * 6);
  for (int i = 0; i < num_segments; ++i) {
    int next = (i + 1) % num_segments;
    u16 b0 = static_cast<u16>(i * 2);
    u16 t0 = static_cast<u16>(i * 2 + 1);
    u16 b1 = static_cast<u16>(next * 2);
    u16 t1 = static_cast<u16>(next * 2 + 1);

    if (inward_facing) {
      mesh.indices.push_back(b0);
      mesh.indices.push_back(t0);
      mesh.indices.push_back(b1);

      mesh.indices.push_back(t0);
      mesh.indices.push_back(t1);
      mesh.indices.push_back(b1);
    } else {
      mesh.indices.push_back(b0);
      mesh.indices.push_back(b1);
      mesh.indices.push_back(t0);

      mesh.indices.push_back(t0);
      mesh.indices.push_back(b1);
      mesh.indices.push_back(t1);
    }
  }

  return mesh;
}

}  // namespace

IndexedMesh GenerateSphereMesh(int num_subdivisions) {
  const float t = (1.0f + std::sqrt(5.0f)) / 2.0f;

  // Define the 12 vertices of an icosahedron.
  IndexedMesh mesh;
  mesh.vertices = {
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

  // clang-format off
  mesh.indices = {
      0, 11, 5,   0, 5, 1,    0, 1, 7,    0, 7, 10,   0, 10, 11,
      1, 5, 9,    5, 11, 4,   11, 10, 2,  10, 7, 6,   7, 1, 8,
      3, 9, 4,    3, 4, 2,    3, 2, 6,    3, 6, 8,    3, 8, 9,
      4, 9, 5,    2, 4, 11,   6, 2, 10,   8, 6, 7,    9, 8, 1,
  };
  // clang-format on

  for (int s = 0; s < num_subdivisions; ++s) {
    std::unordered_map<u32, u16> midpoint_cache;
    midpoint_cache.reserve(mesh.indices.size());

    auto get_midpoint = [&](u16 a, u16 b) -> u16 {
      u32 lo = std::min(a, b);
      u32 hi = std::max(a, b);
      u32 key = (lo << 16) | hi;
      auto [it, inserted] = midpoint_cache.emplace(key, 0);
      if (!inserted) {
        return it->second;
      }
      assert(mesh.vertices.size() < std::numeric_limits<u16>::max());
      u16 idx = static_cast<u16>(mesh.vertices.size());
      mesh.vertices.push_back(glm::normalize(mesh.vertices[a] + mesh.vertices[b]));
      it->second = idx;
      return idx;
    };

    std::vector<u16> next_indices;
    next_indices.reserve(mesh.indices.size() * 4);
    for (size_t i = 0; i < mesh.indices.size(); i += 3) {
      u16 i0 = mesh.indices[i];
      u16 i1 = mesh.indices[i + 1];
      u16 i2 = mesh.indices[i + 2];

      u16 m01 = get_midpoint(i0, i1);
      u16 m12 = get_midpoint(i1, i2);
      u16 m20 = get_midpoint(i2, i0);

      next_indices.push_back(m01);
      next_indices.push_back(i1);
      next_indices.push_back(m12);

      next_indices.push_back(i0);
      next_indices.push_back(m01);
      next_indices.push_back(m20);

      next_indices.push_back(i2);
      next_indices.push_back(m20);
      next_indices.push_back(m12);

      next_indices.push_back(m12);
      next_indices.push_back(m20);
      next_indices.push_back(m01);
    }
    mesh.indices = std::move(next_indices);
  }

  return mesh;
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

IndexedMesh GenerateCylinderMesh(int num_segments) {
  return GenerateCylinderMeshImpl(num_segments, /*inward_facing=*/false);
}

IndexedMesh GenerateCylinderWallMesh(int num_segments) {
  return GenerateCylinderMeshImpl(num_segments, /*inward_facing=*/true);
}

IndexedMesh GenerateQuadMesh() {
  IndexedMesh mesh;
  mesh.vertices = {
      glm::vec3(0.5f, 0.0f, -0.5f),   // 0: bottom_right
      glm::vec3(-0.5f, 0.0f, -0.5f),  // 1: bottom_left
      glm::vec3(-0.5f, 0.0f, 0.5f),   // 2: top_left
      glm::vec3(0.5f, 0.0f, 0.5f),    // 3: top_right
  };
  mesh.indices = {0, 3, 2, 2, 1, 0};
  return mesh;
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

IndexedMesh GenerateCircleMesh(int num_segments) {
  IndexedMesh mesh;
  if (num_segments < 3) {
    return mesh;
  }
  assert(num_segments <= std::numeric_limits<u16>::max());

  mesh.vertices.reserve(num_segments);
  const float radians_per_segment = glm::two_pi<float>() / static_cast<float>(num_segments);
  for (int i = 0; i < num_segments; ++i) {
    float angle = radians_per_segment * static_cast<float>(i);
    mesh.vertices.emplace_back(std::cos(angle), 0.0f, std::sin(angle));
  }

  mesh.indices.reserve(static_cast<size_t>(num_segments - 2) * 3);
  int half = num_segments / 2;
  TriangulateCircleArc(0, half, num_segments, &mesh.indices);
  TriangulateCircleArc(half, num_segments, num_segments, &mesh.indices);

  return mesh;
}

}  // namespace aim
