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

TEST(ShapesTest, GenerateCircleMeshHandlesDegenerateCounts) {
  for (int n : {-1, 0, 1, 2}) {
    IndexedMesh mesh = GenerateCircleMesh(n);
    EXPECT_TRUE(mesh.vertices.empty());
    EXPECT_TRUE(mesh.indices.empty());
  }
}

TEST(ShapesTest, GenerateCircleMeshProducesValidManifoldWindingAndArea) {
  const std::vector<int> segment_counts = {3, 4, 5, 6, 8, 15, 32, 64};

  for (int n : segment_counts) {
    IndexedMesh mesh = GenerateCircleMesh(n);
    ASSERT_EQ(mesh.vertices.size(), static_cast<size_t>(n));
    ASSERT_EQ(mesh.indices.size(), static_cast<size_t>(n - 2) * 3);

    // Every vertex lies on the unit circle in the X-Z plane (Y = 0).
    for (int i = 0; i < n; ++i) {
      const glm::vec3& v = mesh.vertices[i];
      EXPECT_FLOAT_EQ(v.y, 0.0f);
      EXPECT_NEAR(v.x * v.x + v.z * v.z, 1.0f, 1e-5f);
    }

    std::map<std::pair<u16, u16>, int> directed_edge_counts;
    double total_area = 0.0;
    double interior_edge_length = 0.0;

    for (size_t t = 0; t < mesh.indices.size(); t += 3) {
      u16 i0 = mesh.indices[t];
      u16 i1 = mesh.indices[t + 1];
      u16 i2 = mesh.indices[t + 2];
      ASSERT_LT(i0, n);
      ASSERT_LT(i1, n);
      ASSERT_LT(i2, n);

      const glm::vec3& v0 = mesh.vertices[i0];
      const glm::vec3& v1 = mesh.vertices[i1];
      const glm::vec3& v2 = mesh.vertices[i2];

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

    // Verify watertight manifold topology: perimeter edges appear once forward, internal chords
    // appear once in each direction.
    for (const auto& [edge, count] : directed_edge_counts) {
      EXPECT_EQ(count, 1);
      bool is_perimeter = ((edge.first + 1) % n) == edge.second;
      auto reverse_it = directed_edge_counts.find({edge.second, edge.first});
      if (is_perimeter) {
        EXPECT_EQ(reverse_it, directed_edge_counts.end());
      } else {
        ASSERT_NE(reverse_it, directed_edge_counts.end());
        if (edge.first < edge.second) {
          interior_edge_length +=
              glm::length(mesh.vertices[edge.second] - mesh.vertices[edge.first]);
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

TEST(ShapesTest, GenerateSphereMeshProducesClosedOutwardManifold) {
  struct ExpectedCounts {
    int subdivisions;
    size_t vertices;
    size_t triangles;
  };
  const std::vector<ExpectedCounts> cases = {
      {0, 12, 20},
      {1, 42, 80},
      {2, 162, 320},
      {3, 642, 1280},
  };

  for (const auto& tc : cases) {
    IndexedMesh mesh = GenerateSphereMesh(tc.subdivisions);
    ASSERT_EQ(mesh.vertices.size(), tc.vertices);
    ASSERT_EQ(mesh.indices.size(), tc.triangles * 3);

    for (const glm::vec3& v : mesh.vertices) {
      EXPECT_NEAR(glm::length(v), 1.0f, 1e-5f);
    }

    std::map<std::pair<u16, u16>, int> directed_edge_counts;
    for (size_t t = 0; t < mesh.indices.size(); t += 3) {
      u16 i0 = mesh.indices[t];
      u16 i1 = mesh.indices[t + 1];
      u16 i2 = mesh.indices[t + 2];
      ASSERT_LT(i0, mesh.vertices.size());
      ASSERT_LT(i1, mesh.vertices.size());
      ASSERT_LT(i2, mesh.vertices.size());

      const glm::vec3& v0 = mesh.vertices[i0];
      const glm::vec3& v1 = mesh.vertices[i1];
      const glm::vec3& v2 = mesh.vertices[i2];

      glm::vec3 cross = glm::cross(v1 - v0, v2 - v0);
      glm::vec3 centroid = (v0 + v1 + v2) / 3.0f;
      EXPECT_GT(glm::dot(cross, centroid), 0.0f);

      directed_edge_counts[{i0, i1}]++;
      directed_edge_counts[{i1, i2}]++;
      directed_edge_counts[{i2, i0}]++;
    }

    // Closed manifold: every directed edge appears once and has an opposite twin edge.
    for (const auto& [edge, count] : directed_edge_counts) {
      EXPECT_EQ(count, 1);
      auto twin_it = directed_edge_counts.find({edge.second, edge.first});
      ASSERT_NE(twin_it, directed_edge_counts.end());
      EXPECT_EQ(twin_it->second, 1);
    }
  }
}

TEST(ShapesTest, GenerateQuadMeshMatchesTexturedQuadGeometry) {
  IndexedMesh quad = GenerateQuadMesh();
  std::vector<VertexAndTexCoord> textured_quad = GenerateQuadVertices();

  ASSERT_EQ(quad.vertices.size(), 4u);
  ASSERT_EQ(quad.indices.size(), textured_quad.size());

  for (size_t i = 0; i < quad.indices.size(); ++i) {
    const glm::vec3& actual = quad.vertices[quad.indices[i]];
    const glm::vec3& expected = textured_quad[i].vertex;
    EXPECT_FLOAT_EQ(actual.x, expected.x);
    EXPECT_FLOAT_EQ(actual.y, expected.y);
    EXPECT_FLOAT_EQ(actual.z, expected.z);
  }
}

TEST(ShapesTest, GenerateCylinderAndWallMeshesHaveExpectedTopologyAndWinding) {
  for (int n : {-1, 0, 2}) {
    EXPECT_TRUE(GenerateCylinderMesh(n).vertices.empty());
    EXPECT_TRUE(GenerateCylinderWallMesh(n).vertices.empty());
  }

  for (bool inward : {false, true}) {
    const int n = 16;
    IndexedMesh mesh = inward ? GenerateCylinderWallMesh(n) : GenerateCylinderMesh(n);
    ASSERT_EQ(mesh.vertices.size(), static_cast<size_t>(n) * 2);
    ASSERT_EQ(mesh.indices.size(), static_cast<size_t>(n) * 6);

    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
      const glm::vec3& v = mesh.vertices[i];
      EXPECT_NEAR(v.x * v.x + v.y * v.y, 1.0f, 1e-5f);
      EXPECT_FLOAT_EQ(v.z, (i % 2 == 0) ? -0.5f : 0.5f);
    }

    std::map<std::pair<u16, u16>, int> directed_edge_counts;
    for (size_t t = 0; t < mesh.indices.size(); t += 3) {
      u16 i0 = mesh.indices[t];
      u16 i1 = mesh.indices[t + 1];
      u16 i2 = mesh.indices[t + 2];

      const glm::vec3& v0 = mesh.vertices[i0];
      const glm::vec3& v1 = mesh.vertices[i1];
      const glm::vec3& v2 = mesh.vertices[i2];

      glm::vec3 cross = glm::cross(v1 - v0, v2 - v0);
      glm::vec3 radial = (v0 + v1 + v2) / 3.0f;
      radial.z = 0.0f;

      if (inward) {
        EXPECT_LT(glm::dot(cross, radial), 0.0f);
      } else {
        EXPECT_GT(glm::dot(cross, radial), 0.0f);
      }

      directed_edge_counts[{i0, i1}]++;
      directed_edge_counts[{i1, i2}]++;
      directed_edge_counts[{i2, i0}]++;
    }

    // Open cylinder tube: bottom and top rim edges appear once (no twin); every side/diagonal edge
    // appears once in each direction.
    int boundary_edges = 0;
    for (const auto& [edge, count] : directed_edge_counts) {
      EXPECT_EQ(count, 1);
      if (directed_edge_counts.find({edge.second, edge.first}) == directed_edge_counts.end()) {
        ++boundary_edges;
      }
    }
    EXPECT_EQ(boundary_edges, 2 * n);
  }
}

}  // namespace
}  // namespace aim
