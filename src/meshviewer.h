#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// meshviewer.h — GPU-backed 3D preview widget for loaded meshes
//
// The first preview implementation was intentionally simple and projected
// triangles on the CPU, then painted them with QPainter.  That was educational,
// but it had two practical problems:
//
//   1. It skipped triangles on large meshes to stay responsive.
//   2. It had no real clipping/depth buffer, so some STL files looked broken.
//
// This widget uses the normal OpenGL pipeline instead:
//
//   Mesh triangles → vertex buffer object → vertex shader → depth buffer
//
// The comments still explain each moving part, but the actual drawing work is
// done by the GPU, which is the right tool for interactive mesh preview.
// ─────────────────────────────────────────────────────────────────────────────

#include "arcballcamera.h"
#include "mesh.h"

#include <QOpenGLBuffer>             // Vertex buffer object wrapper
#include <QOpenGLFunctions>          // Portable access to OpenGL functions
#include <QOpenGLShaderProgram>      // GLSL shader compile/link wrapper
#include <QOpenGLVertexArrayObject>  // Stores vertex attribute layout
#include <QOpenGLWidget>             // QWidget with an OpenGL framebuffer
#include <QPointF>                   // floating-point mouse positions

#include <vector>

QT_BEGIN_NAMESPACE
class QMouseEvent;
class QWheelEvent;
QT_END_NAMESPACE

namespace cppSlicer {

class MeshViewer : public QOpenGLWidget, protected QOpenGLFunctions {
public:
    explicit MeshViewer(QWidget* parent = nullptr);
    ~MeshViewer() override;

    // Replace the currently displayed mesh and reset the camera so the model
    // fills the viewport.  The copy is deliberate: the UI owns its own stable
    // preview data while background slicing may copy/read MainWindow::m_mesh.
    void setMesh(const Mesh& mesh);

    // Return the viewport to its empty state.
    void clearMesh();

protected:
    // QOpenGLWidget lifecycle:
    //   initializeGL() — context exists; create GPU resources here.
    //   resizeGL()     — viewport size changed.
    //   paintGL()      — draw current frame.
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    // Mouse gestures are forwarded to ArcballCamera:
    //   Left drag         → orbit
    //   Middle/right drag → pan
    //   Wheel             → zoom
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    // One GPU vertex.  We duplicate vertices per triangle instead of building
    // an indexed mesh because the loader already stores expanded triangles and
    // flat-shaded preview wants one normal per face.
    struct PreviewVertex {
        float px = 0.f;
        float py = 0.f;
        float pz = 0.f;
        float nx = 0.f;
        float ny = 0.f;
        float nz = 1.f;
    };

    void buildCpuVertexBuffer();
    void uploadMeshToGpu();
    void releaseGpuResources();
    void drawEmptyState();

    Mesh m_mesh;                         // copy of the loaded mesh for display
    std::vector<PreviewVertex> m_vertices; // CPU-side upload buffer

    ArcballCamera m_camera;              // orbit/pan/zoom camera state
    QPointF m_lastMousePos;              // previous mouse position while dragging

    QOpenGLShaderProgram m_program;      // vertex + fragment shader program
    QOpenGLBuffer m_vertexBuffer;        // GPU memory containing PreviewVertex[]
    QOpenGLVertexArrayObject m_vao;      // remembers attribute pointer setup

    bool m_glReady = false;              // true after initializeGL succeeds
    bool m_gpuDataDirty = false;         // true when m_vertices needs uploading
};

} // namespace cppSlicer
