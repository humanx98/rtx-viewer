# Contract: MeshLoader

Header: `src/scene/mesh_loader.hpp`. Implementation in this feature: `ObjMeshLoader`
(`src/scene/obj_mesh_loader.hpp`). Pure CPU; fully unit tested.

## Interface

```cpp
namespace rtx::scene {

class MeshLoader {
public:
    virtual ~MeshLoader() = default;

    // File extensions this loader accepts, lowercase without dot, e.g. {"obj"}.
    [[nodiscard]] virtual std::span<const std::string_view> extensions() const = 0;

    // Loads the whole file as one mesh. Thread-safe: may be called from a worker thread.
    [[nodiscard]] virtual std::expected<Mesh, core::Error>
    load(const std::filesystem::path& path) const = 0;
};

// Pure helpers (src/scene/bounds.hpp)
[[nodiscard]] Aabb computeAabb(const Mesh& mesh);
[[nodiscard]] glm::mat4 normalizationMatrix(const Aabb& bounds);

}  // namespace rtx::scene
```

## OBJ rules (`ObjMeshLoader`)

| Input | Result |
|-------|--------|
| `v` + `f` lines, triangles | `Mesh` with positions as in file, indices from `f` |
| Faces with > 3 vertices | Triangulated; each polygon becomes `n - 2` triangles |
| Several `o`/`g` groups | Merged into one mesh |
| `vn`, `vt`, `mtllib`, `usemtl`, `s` | Ignored; a missing `.mtl` file is not an error |
| Negative (relative) indices | Resolved per OBJ rules |
| File missing / unreadable | `FileNotFound` / `FileRead`, message contains file name |
| Syntax error | `ParseError` with line number when available |
| Face index outside vertex list | `IndexOutOfRange` |
| No faces | `EmptyMesh` ("contains no renderable geometry") |
| All referenced vertices identical | `DegenerateMesh` ("contains no renderable geometry") |

## Normalization rules

- `computeAabb` covers the vertices referenced by `indices`.
- `normalizationMatrix(b)` maps `b.center()` to the origin and the largest extent to length 2
  (exactly [-1, 1] on that axis), uniform scale on all axes. A flat mesh (zero extent on one or
  two axes) is valid.
- Vertex data is never modified; only the returned matrix changes the object's placement.

## Required unit tests (constitution VIII)

Fixture files in `tests/data/`: cube, quad faces, mesh far from origin with huge coordinates,
tiny sub-millimeter mesh, flat plane, single point, empty file, bad index, missing `.mtl`,
negative indices. Each row of the tables above has at least one test.
