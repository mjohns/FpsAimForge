#include "aim/graphics/shapes.h"

#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include "glm/geometric.hpp"
#include "glm/gtc/constants.hpp"
#include "gtest/gtest.h"

namespace aim {
namespace {

TEST(ShapesTest, GenerateCircleVerticesHandlesDegenerateCounts) {
  for (int n : {-1, 0, 1, 2}) {
    EXPECT_TRUE(GenerateCircleVertices(n).empty());
  }
}

TEST(ShapesTest, GenerateCircleVerticesProducesValidManifoldWindingAndArea) {
  const std::vector<int> segment_counts = {3, 4, 5, 6, 8, 15, 32, 64};

  for (int n : segment_counts) {
    std::vector<glm::vec3> vertices = GenerateCircleVertices(n);
    ASSERT_EQ(vertices.size(), static_cast<size_t>(n - 2) * 3);

    // Build expected perimeter points so we can map each triangle vertex to its perimeter index.
    std::vector<glm::vec3> perimeter;
    perimeter.reserve(n);
    const float radians_per_segment = glm::two_pi<float>() / static_cast<float>(n);
    for (int i = 0; i < n; ++i) {
      float angle = radians_per_segment * static_cast<float>(i);
      perimeter.emplace_back(std::cos(angle), 0.0f, std::sin(angle));
    }

    auto find_perimeter_index = [&](const glm::vec3& v) -> int {
      for (int i = 0; i < n; ++i) {
        if (glm::length(v - perimeter[i]) < 1e-5f) {
          return i;
        }
      }
      return -1;
    };

    std::map<std::pair<int, int>, int> directed_edge_counts;
    double total_area = 0.0;
    double interior_edge_length = 0.0;

    for (size_t t = 0; t < vertices.size(); t += 3) {
      const glm::vec3& v0 = vertices[t];
      const glm::vec3& v1 = vertices[t + 1];
      const glm::vec3& v2 = vertices[t + 2];

      for (const glm::vec3& v : {v0, v1, v2}) {
        EXPECT_FLOAT_EQ(v.y, 0.0f);
        EXPECT_NEAR(v.x * v.x + v.z * v.z, 1.0f, 1e-5f);
      }

      int i0 = find_perimeter_index(v0);
      int i1 = find_perimeter_index(v1);
      int i2 = find_perimeter_index(v2);
      ASSERT_GE(i0, 0);
      ASSERT_GE(i1, 0);
      ASSERT_GE(i2, 0);

      // Front-face normal must point along local -Y (CCW when viewed from -Y).
      glm::vec3 cross = glm::cross(v1 - v0, v2 - v0);
      EXPECT_NEAR(cross.x, 0.0f, 1e-5f);
      EXPECT_LT(cross.y, 0.0f);
      EXPECT_NEAR(cross.z, 0.0f, 1e-5f);

      total_area += 0.5 * static_cast<double>(-cross.y);

      directed_edge_counts[{i0, i1}]++;
      directed_edge_counts[{i1, i2}]++;
      directed_edge_counts[{i2, i0}]++;
    }

    // Total area must equal the exact area of a regular unit N-gon.
    double expected_area = 0.5 * n * std::sin(glm::two_pi<double>() / n);
    EXPECT_NEAR(total_area, expected_area, 1e-4);

    // Watertight manifold: perimeter edges appear once forward, internal chords once in each
    // direction.
    for (const auto& [edge, count] : directed_edge_counts) {
      EXPECT_EQ(count, 1);
      bool is_perimeter = ((edge.first + 1) % n) == edge.second;
      auto reverse_it = directed_edge_counts.find({edge.second, edge.first});
      if (is_perimeter) {
        EXPECT_EQ(reverse_it, directed_edge_counts.end());
      } else {
        ASSERT_NE(reverse_it, directed_edge_counts.end());
        if (edge.first < edge.second) {
          interior_edge_length += glm::length(perimeter[edge.second] - perimeter[edge.first]);
        }
      }
    }

    if (n == 64) {
      // Hierarchical dyadic triangulation achieves ~26.3r total interior edge length, compared to
      // 64r for a 64-segment fan and 200r for a 200-segment fan.
      EXPECT_LT(interior_edge_length, 28.0);
    }
  }
}

TEST(ShapesTest, GenerateSphereVerticesHandlesDegenerateFrequency) {
  for (int f : {-1, 0}) {
    EXPECT_TRUE(GenerateSphereVertices(f).empty());
  }
}

TEST(ShapesTest, GenerateSphereVerticesProducesWatertightOutwardGeodesicSphere) {
  for (int freq : {1, 2, 3, 5, 6}) {
    std::vector<glm::vec3> vertices = GenerateSphereVertices(freq);
    const size_t expected_triangles = static_cast<size_t>(20) * freq * freq;
    ASSERT_EQ(vertices.size(), expected_triangles * 3);

    // Deduplicate vertices by position to verify watertight edge matching across all 20 faces.
    std::vector<glm::vec3> unique_vertices;
    auto get_or_add_vertex = [&](const glm::vec3& v) -> int {
      for (size_t i = 0; i < unique_vertices.size(); ++i) {
        if (glm::length(unique_vertices[i] - v) < 1e-5f) {
          return static_cast<int>(i);
        }
      }
      unique_vertices.push_back(v);
      return static_cast<int>(unique_vertices.size() - 1);
    };

    std::map<std::pair<int, int>, int> directed_edge_counts;
    for (size_t t = 0; t < vertices.size(); t += 3) {
      const glm::vec3& v0 = vertices[t];
      const glm::vec3& v1 = vertices[t + 1];
      const glm::vec3& v2 = vertices[t + 2];

      for (const glm::vec3& v : {v0, v1, v2}) {
        EXPECT_NEAR(glm::length(v), 1.0f, 1e-5f);
      }

      // Every triangle must have outward-facing CCW winding.
      glm::vec3 cross = glm::cross(v1 - v0, v2 - v0);
      glm::vec3 centroid = (v0 + v1 + v2) / 3.0f;
      EXPECT_GT(glm::dot(cross, centroid), 0.0f);

      int i0 = get_or_add_vertex(v0);
      int i1 = get_or_add_vertex(v1);
      int i2 = get_or_add_vertex(v2);

      directed_edge_counts[{i0, i1}]++;
      directed_edge_counts[{i1, i2}]++;
      directed_edge_counts[{i2, i0}]++;
    }

    // Euler's formula for a frequency-N geodesic icosphere: V = 10*N^2 + 2.
    EXPECT_EQ(unique_vertices.size(), static_cast<size_t>(10) * freq * freq + 2);

    // Closed manifold: every directed edge appears once and has an opposite twin edge.
    for (const auto& [edge, count] : directed_edge_counts) {
      EXPECT_EQ(count, 1);
      auto twin_it = directed_edge_counts.find({edge.second, edge.first});
      ASSERT_NE(twin_it, directed_edge_counts.end());
      EXPECT_EQ(twin_it->second, 1);
    }
  }
}

}  // namespace
}  // namespace aim
