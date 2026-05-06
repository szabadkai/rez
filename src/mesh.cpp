// ─────────────────────────────────────────────────────────────────────────────
// mesh.cpp — implementation of Mesh, STL loader, OBJ loader
// ─────────────────────────────────────────────────────────────────────────────

#include "mesh.h"

// ── Standard library ─────────────────────────────────────────────────────────
#include <algorithm>   // std::min, std::max
#include <cstring>     // std::memcpy — for reading raw bytes safely
#include <fstream>     // std::ifstream — file input stream
#include <limits>      // std::numeric_limits<float>::max()
#include <sstream>     // std::istringstream — parse text lines
#include <stdexcept>   // (not thrown here, but included for completeness)

// ── tinyobjloader ─────────────────────────────────────────────────────────────
// This macro must be defined in EXACTLY ONE .cpp file before the include.
// It tells the header to also compile the implementation (not just declarations).
// This is the "single-header" / "stb-style" pattern common in C++ utility libs.
#define TINYOBJLOADER_IMPLEMENTATION
#include "tiny_obj_loader.h"

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// computeBounds
//
// Iterate every vertex of every triangle and track per-axis min/max.
// After the loop:
//   bounds.min = { smallest x seen, smallest y seen, smallest z seen }
//   bounds.max = { largest  x seen, largest  y seen, largest  z seen }
//
// Starting values: min starts at +∞ so the first real value always beats it,
// and max starts at -∞ for the same reason.
// ─────────────────────────────────────────────────────────────────────────────
void Mesh::computeBounds() {
    // Use the largest/smallest representable float as sentinels.
    constexpr float INF = std::numeric_limits<float>::max();
    bounds.min = { INF,  INF,  INF};
    bounds.max = {-INF, -INF, -INF};

    for (const Triangle& tri : triangles) {
        for (const Vec3& v : tri.verts) {
            // std::min / std::max operate component-by-component here.
            bounds.min.x = std::min(bounds.min.x, v.x);
            bounds.min.y = std::min(bounds.min.y, v.y);
            bounds.min.z = std::min(bounds.min.z, v.z);
            bounds.max.x = std::max(bounds.max.x, v.x);
            bounds.max.y = std::max(bounds.max.y, v.y);
            bounds.max.z = std::max(bounds.max.z, v.z);
        }
    }

    // Guard: if mesh is empty leave bounds zeroed rather than ±INF.
    if (triangles.empty()) {
        bounds.min = bounds.max = {0, 0, 0};
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// STL FILE FORMAT OVERVIEW
//
// STL comes in two flavours: binary and ASCII.
//
// Binary STL layout (little-endian):
//   [  0– 79]  80 bytes  : header (arbitrary text, often ignored)
//   [ 80– 83]   4 bytes  : uint32  triangle count N
//   [ 84 ...] N × 50 bytes each:
//       3 × float  (12 bytes) : face normal vector  ← we ignore this
//       3 × float  (12 bytes) : vertex 0
//       3 × float  (12 bytes) : vertex 1
//       3 × float  (12 bytes) : vertex 2
//       1 × uint16  (2 bytes) : "attribute byte count" ← usually 0, ignore
//   Total per triangle: 12 + 12 + 12 + 12 + 2 = 50 bytes.
//
// ASCII STL:
//   solid <name>
//     facet normal <nx> <ny> <nz>
//       outer loop
//         vertex <x> <y> <z>
//         vertex <x> <y> <z>
//         vertex <x> <y> <z>
//       endloop
//     endfacet
//     ...
//   endsolid <name>
//
// Detection problem:
//   Many binary STL files start with the text "solid" in their 80-byte header,
//   making simple "starts with solid → ASCII" detection unreliable.
//   Robust detection: if (header_count × 50 + 84) == file_size → binary.
//   Otherwise fall back to ASCII parsing.
// ─────────────────────────────────────────────────────────────────────────────

// Helper: read a little-endian float from a raw byte buffer.
// std::memcpy is used instead of reinterpret_cast<float*> to avoid
// undefined behaviour from type-aliasing violations (strict aliasing rule).
static float readFloat(const char* buf) {
    float val;
    std::memcpy(&val, buf, sizeof(float));
    return val;
}

// Helper: read a little-endian uint32 from a raw byte buffer.
static uint32_t readUint32(const char* buf) {
    uint32_t val;
    std::memcpy(&val, buf, sizeof(uint32_t));
    return val;
}

// ─────────────────────────────────────────────────────────────────────────────
// parseBinarySTL — internal helper
//
// Reads triangles from an already-opened binary file stream.
// `count` is the triangle count read from the header (may be wrong for
// malformed files, so we cap reading at count OR EOF, whichever comes first).
// ─────────────────────────────────────────────────────────────────────────────
static bool parseBinarySTL(std::ifstream& f,
                            uint32_t count,
                            std::vector<Triangle>& out,
                            std::string& errMsg)
{
    out.reserve(count);   // pre-allocate to avoid repeated reallocations

    // Each record is exactly 50 bytes: 12 (normal) + 36 (3 verts) + 2 (attr).
    char record[50];

    for (uint32_t i = 0; i < count; ++i) {
        if (!f.read(record, 50)) {
            // File ended earlier than the count said — accept what we have.
            // This handles truncated files gracefully rather than erroring out.
            break;
        }

        Triangle tri;
        // Skip the normal vector at bytes [0..11]; read vertices at [12..47].
        for (int v = 0; v < 3; ++v) {
            // Each vertex is 3 consecutive floats (x, y, z), 4 bytes each.
            const char* base = record + 12 + v * 12;
            tri.verts[v].x = readFloat(base + 0);
            tri.verts[v].y = readFloat(base + 4);
            tri.verts[v].z = readFloat(base + 8);
        }
        // Bytes [48..49] = attribute byte count — ignored.

        out.push_back(tri);
    }

    if (out.empty()) {
        errMsg = "STL file contains no triangles.";
        return false;
    }
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// parseASCIISTL — internal helper
//
// Parses the ASCII STL text format line by line.
// We look for lines starting with "vertex" and group them into triangles of 3.
// We deliberately skip "facet normal" and all structural keywords to keep
// the parser simple and tolerant of minor formatting variations.
// ─────────────────────────────────────────────────────────────────────────────
static bool parseASCIISTL(const std::string& path,
                           std::vector<Triangle>& out,
                           std::string& errMsg)
{
    std::ifstream f(path);
    if (!f.is_open()) {
        errMsg = "Cannot open file: " + path;
        return false;
    }

    std::string line;
    std::vector<Vec3> pendingVerts;  // collect vertices until we have 3
    pendingVerts.reserve(3);

    while (std::getline(f, line)) {
        // Trim leading whitespace.
        // find_first_not_of returns the index of the first non-space char.
        const size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;  // blank line
        line = line.substr(start);

        // Check for "vertex x y z" lines (case-insensitive prefix check).
        if (line.rfind("vertex ", 0) == 0 ||
            line.rfind("Vertex ", 0) == 0 ||
            line.rfind("VERTEX ", 0) == 0)
        {
            // Use istringstream to parse the three floats after "vertex ".
            std::istringstream iss(line.substr(7));
            Vec3 v;
            if (!(iss >> v.x >> v.y >> v.z)) {
                errMsg = "Malformed vertex line: " + line;
                return false;
            }
            pendingVerts.push_back(v);

            // When we have 3 vertices, that's one complete triangle.
            if (pendingVerts.size() == 3) {
                Triangle tri;
                tri.verts[0] = pendingVerts[0];
                tri.verts[1] = pendingVerts[1];
                tri.verts[2] = pendingVerts[2];
                out.push_back(tri);
                pendingVerts.clear();
            }
        }
        // All other lines (solid, facet normal, outer loop, endloop, endfacet,
        // endsolid) are simply ignored — they carry no information we need.
    }

    if (out.empty()) {
        errMsg = "ASCII STL file contains no vertices.";
        return false;
    }
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// Mesh::loadSTL
//
// Public entry point.  Detects binary vs ASCII, delegates to helpers.
// ─────────────────────────────────────────────────────────────────────────────
bool Mesh::loadSTL(const std::string& path, std::string& errMsg) {
    // Open in binary mode so we can read raw bytes for detection.
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) {
        errMsg = "Cannot open file: " + path;
        return false;
    }

    // ── Read the 80-byte header and the uint32 triangle count ─────────────────
    char header[80] = {};
    if (!f.read(header, 80)) {
        errMsg = "File too short to be a valid STL.";
        return false;
    }

    char countBuf[4];
    if (!f.read(countBuf, 4)) {
        errMsg = "File too short to contain triangle count.";
        return false;
    }
    const uint32_t count = readUint32(countBuf);

    // ── Binary vs ASCII detection ─────────────────────────────────────────────
    // For a valid binary STL: filesize = 84 + count * 50.
    // Seek to end to get the total file size.
    f.seekg(0, std::ios::end);
    const std::streampos fileSize = f.tellg();

    const bool looksLikeBinary =
        (fileSize == static_cast<std::streampos>(84 + count * 50));

    triangles.clear();

    if (looksLikeBinary) {
        // Seek back to the start of triangle data (right after header + count).
        f.seekg(84, std::ios::beg);
        if (!parseBinarySTL(f, count, triangles, errMsg)) return false;
    } else {
        // Fall back to ASCII parsing (reopen as text; the binary ifstream
        // isn't suitable because we want getline to handle line endings).
        f.close();
        if (!parseASCIISTL(path, triangles, errMsg)) return false;
    }

    computeBounds();
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// Mesh::loadOBJ
//
// OBJ FORMAT OVERVIEW:
//   v  1.0  2.0  3.0        ← vertex position
//   vn 0.0  1.0  0.0        ← vertex normal (optional, we ignore it)
//   vt 0.5  0.5             ← texture coordinate (optional, ignored)
//   f  1 2 3                ← face: 1-based vertex indices
//   f  1/1/1 2/2/2 3/3/3   ← face with tex-coord/normal indices (we take only v)
//   f  1 2 3 4              ← quad face (tinyobjloader will triangulate → 2 tris)
//
// tinyobjloader handles all of this for us.  Our job is just to convert its
// output data structures into our Triangle format.
// ─────────────────────────────────────────────────────────────────────────────
bool Mesh::loadOBJ(const std::string& path, std::string& errMsg) {
    tinyobj::ObjReaderConfig config;
    config.triangulate = true;   // split quads/polygons into triangles

    tinyobj::ObjReader reader;
    if (!reader.ParseFromFile(path, config)) {
        errMsg = "OBJ parse error: " + reader.Error();
        return false;
    }
    if (!reader.Warning().empty()) {
        // Warnings are non-fatal (e.g. missing material file).
        // In a production app you'd surface this to the user.
    }

    const tinyobj::attrib_t& attrib = reader.GetAttrib();
    // attrib.vertices is a flat float array: [x0,y0,z0, x1,y1,z1, ...]
    // To get vertex i: x = vertices[3*i], y = vertices[3*i+1], z = vertices[3*i+2]

    triangles.clear();

    // Iterate over all "shapes" (OBJ objects/groups).
    // A single OBJ file can contain multiple named meshes (shapes).
    for (const tinyobj::shape_t& shape : reader.GetShapes()) {
        const tinyobj::mesh_t& mesh = shape.mesh;

        // num_face_vertices[f] tells us how many vertices face f has.
        // After triangulation, all faces have exactly 3 vertices.
        size_t indexOffset = 0;
        for (size_t f = 0; f < mesh.num_face_vertices.size(); ++f) {
            const size_t fv = mesh.num_face_vertices[f];  // should be 3

            Triangle tri;
            for (size_t v = 0; v < fv && v < 3; ++v) {
                // index_t bundles vertex_index, normal_index, texcoord_index.
                // We only care about vertex_index.
                const tinyobj::index_t idx = mesh.indices[indexOffset + v];
                const int vi = idx.vertex_index;  // 0-based index

                tri.verts[v].x = attrib.vertices[3 * vi + 0];
                tri.verts[v].y = attrib.vertices[3 * vi + 1];
                tri.verts[v].z = attrib.vertices[3 * vi + 2];
            }
            triangles.push_back(tri);
            indexOffset += fv;
        }
    }

    if (triangles.empty()) {
        errMsg = "OBJ file contains no faces.";
        return false;
    }

    computeBounds();
    return true;
}

} // namespace cppSlicer
