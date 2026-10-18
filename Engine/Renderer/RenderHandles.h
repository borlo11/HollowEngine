#pragma once

#include <memory>

namespace hollow {

// Forward declarations and shared-ownership handles for GPU-backed render data. The complete
// types live in Mesh.h, Material.h and Texture.h (which pull in Direct3D); code that only stores
// or passes handles - such as the scene and the game logic - includes this header instead.
// Model.h (no Direct3D either) holds the handles of an imported model: a list of mesh + material.
class Mesh;
class Material;
class Texture;
class Model;

using MeshHandle = std::shared_ptr<const Mesh>;
using MaterialHandle = std::shared_ptr<const Material>;
using TextureHandle = std::shared_ptr<const Texture>;
using ModelHandle = std::shared_ptr<const Model>;

} // namespace hollow
