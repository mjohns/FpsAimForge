#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <vector>

#include "aim/common/simple_types.h"

namespace aim {

struct IndexedMesh {
  std::vector<glm::vec3> vertices;
  std::vector<u16> indices;
};

IndexedMesh GenerateSphereMesh(int num_subdivisions);
IndexedMesh GenerateCircleMesh(int num_segments);
IndexedMesh GenerateQuadMesh();
IndexedMesh GenerateCylinderMesh(int num_segments);
IndexedMesh GenerateCylinderWallMesh(int num_segments);

struct VertexAndTexCoord {
  glm::vec3 vertex{};
  glm::vec2 tex_coord{};
};

std::vector<VertexAndTexCoord> GenerateCylinderWallVertices(int num_segments);
std::vector<VertexAndTexCoord> GenerateQuadVertices();

}  // namespace aim
