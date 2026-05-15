// ─────────────────────────────────────────────────────────────────────────────
// meshviewer.cpp — depth-buffered OpenGL mesh preview
// ─────────────────────────────────────────────────────────────────────────────

#include "meshviewer.h"

#include <QMouseEvent> // QMouseEvent — button state and cursor position
#include <QPainter>    // QPainter — used only for the empty-state overlay text
#include <QWheelEvent> // QWheelEvent — scroll-wheel zoom gesture

#include <cstddef>     // offsetof — byte offsets into PreviewVertex

namespace cppSlicer {

namespace {

// Mouse sensitivity constants.  Keeping these named makes it obvious that the
// values are UI tuning knobs, not part of the geometry algorithm.
constexpr float kOrbitDegreesPerPixel = 0.35f;
constexpr float kWheelStepsPerNotch = 120.f;

// GLSL 150 matches an OpenGL 3.2 Core context, which is the conservative
// shader-capable baseline on macOS.
// The shader is intentionally tiny: transform position, pass normal onward.
constexpr const char* kVertexShader = R"(
    #version 150 core

    in vec3 inPosition;
    in vec3 inNormal;

    uniform mat4 uMvp;
    uniform mat4 uView;

    out vec3 vNormalView;

    void main() {
        gl_Position = uMvp * vec4(inPosition, 1.0);

        // Normals are directions, not positions, so w = 0.  There is no model
        // scale/shear in this app yet, so view-space transformation is enough.
        vNormalView = mat3(uView) * inNormal;
    }
)";

constexpr const char* kFragmentShader = R"(
    #version 150 core

    in vec3 vNormalView;
    out vec4 fragColor;

    void main() {
        vec3 n = normalize(vNormalView);

        // Use a camera-space "headlight" instead of a fixed world light.  With
        // a fixed light, the side facing the camera can become very dark while
        // orbiting, which reads like transparency even though the mesh is still
        // drawn.  In OpenGL view space the camera looks down -Z, so a surface
        // facing the camera has a normal roughly along +Z.
        vec3 lightDir = vec3(0.0, 0.0, 1.0);

        // abs(dot()) gives two-sided lighting.  STL/OBJ files often have mixed
        // winding or inconsistent normals; two-sided lighting makes preview
        // useful without hiding faces because their winding is wrong.
        float diffuse = clamp(abs(dot(n, lightDir)), 0.35, 1.0);
        vec3 base = vec3(0.30, 0.58, 0.74);
        fragColor = vec4(base * diffuse, 1.0);
    }
)";

} // namespace

// ─────────────────────────────────────────────────────────────────────────────
// Constructor / destructor
// ─────────────────────────────────────────────────────────────────────────────
MeshViewer::MeshViewer(QWidget* parent)
    : QOpenGLWidget(parent),
      m_vertexBuffer(QOpenGLBuffer::VertexBuffer)
{
    setMinimumHeight(260);
    setFocusPolicy(Qt::StrongFocus);
}

MeshViewer::~MeshViewer() {
    // OpenGL objects belong to this widget's context.  makeCurrent() activates
    // that context so destruction calls hit the correct GPU resource namespace.
    makeCurrent();
    releaseGpuResources();
    doneCurrent();
}

// ─────────────────────────────────────────────────────────────────────────────
// setMesh / clearMesh
// ─────────────────────────────────────────────────────────────────────────────
void MeshViewer::setMesh(const Mesh& mesh) {
    m_mesh = mesh;
    if (!m_mesh.isEmpty()) {
        m_camera.fitToBox(m_mesh.bounds);
    }

    buildCpuVertexBuffer();
    m_gpuDataDirty = true;
    update();
}

void MeshViewer::clearMesh() {
    m_mesh.triangles.clear();
    m_mesh.computeBounds();
    m_vertices.clear();
    m_gpuDataDirty = true;
    update();
}

// ─────────────────────────────────────────────────────────────────────────────
// initializeGL
//
// OpenGL resources can only be created after Qt has created an OpenGL context
// for this widget.  That is why shader/buffer setup lives here instead of in
// the C++ constructor.
// ─────────────────────────────────────────────────────────────────────────────
void MeshViewer::initializeGL() {
    initializeOpenGLFunctions();

    glClearColor(0.10f, 0.11f, 0.13f, 1.f);
    glClearDepth(1.0);

    m_program.addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader);
    m_program.addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader);

    // GLSL 150 does not use layout(location = N), so we bind attribute names
    // to fixed locations before linking.  Those locations must match the
    // glVertexAttribPointer calls below.
    m_program.bindAttributeLocation("inPosition", 0);
    m_program.bindAttributeLocation("inNormal", 1);
    m_program.link();

    m_vertexBuffer.create();
    m_vao.create();

    // Vertex Array Object setup:
    //   location 0 → position (px, py, pz)
    //   location 1 → normal   (nx, ny, nz)
    //
    // The VAO remembers these calls, so paintGL() only has to bind the VAO and
    // issue glDrawArrays().
    m_vao.bind();
    m_vertexBuffer.bind();
    m_program.bind();

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(
        0,
        3,
        GL_FLOAT,
        GL_FALSE,
        sizeof(PreviewVertex),
        reinterpret_cast<void*>(offsetof(PreviewVertex, px))
    );

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(
        1,
        3,
        GL_FLOAT,
        GL_FALSE,
        sizeof(PreviewVertex),
        reinterpret_cast<void*>(offsetof(PreviewVertex, nx))
    );

    m_program.release();
    m_vertexBuffer.release();
    m_vao.release();

    m_glReady = true;
    m_gpuDataDirty = true;
}

void MeshViewer::resizeGL(int w, int h) {
    glViewport(0, 0, w, h);
}

// ─────────────────────────────────────────────────────────────────────────────
// paintGL
// ─────────────────────────────────────────────────────────────────────────────
void MeshViewer::paintGL() {
    // Qt and platform OpenGL code may touch global GL state.  Reassert the
    // state this renderer depends on every frame so orbiting cannot inherit a
    // stale blend/cull/depth setting from another paint path.
    glDisable(GL_BLEND);           // mesh is opaque; never alpha-composite faces
    glDisable(GL_CULL_FACE);       // draw both sides; STL winding is not trusted
    glEnable(GL_DEPTH_TEST);       // nearest triangle wins per pixel
    glDepthMask(GL_TRUE);          // allow this frame to write the depth buffer
    glDepthFunc(GL_LEQUAL);        // robust when triangles land exactly on depth
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (m_vertices.empty()) {
        drawEmptyState();
        return;
    }

    if (m_gpuDataDirty) {
        uploadMeshToGpu();
    }

    const float aspect = height() > 0
        ? static_cast<float>(width()) / static_cast<float>(height())
        : 1.f;
    const QMatrix4x4 view = m_camera.viewMatrix();
    const QMatrix4x4 mvp = m_camera.projectionMatrix(aspect) * view;

    m_program.bind();
    m_program.setUniformValue("uMvp", mvp);
    m_program.setUniformValue("uView", view);

    m_vao.bind();
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_vertices.size()));
    m_vao.release();

    m_program.release();
}

// ─────────────────────────────────────────────────────────────────────────────
// buildCpuVertexBuffer
//
// Each Triangle becomes three PreviewVertex records.  We compute a single face
// normal and assign it to all three vertices, producing flat shading.  Flat
// shading is a better teaching default for STL files because it reveals the
// triangle structure and does not require indexed vertex smoothing.
// ─────────────────────────────────────────────────────────────────────────────
void MeshViewer::buildCpuVertexBuffer() {
    m_vertices.clear();
    m_vertices.reserve(m_mesh.triangles.size() * 3);

    for (const Triangle& tri : m_mesh.triangles) {
        Vec3 normal = normalize(cross(
            tri.verts[1] - tri.verts[0],
            tri.verts[2] - tri.verts[0]
        ));

        // Degenerate triangles have no stable normal.  Keep the triangle in the
        // buffer anyway; a fallback normal avoids NaNs in shader lighting.
        if (length(normal) < 1e-6f) {
            normal = {0.f, 0.f, 1.f};
        }

        for (const Vec3& v : tri.verts) {
            m_vertices.push_back({
                v.x, v.y, v.z,
                normal.x, normal.y, normal.z
            });
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// uploadMeshToGpu
// ─────────────────────────────────────────────────────────────────────────────
void MeshViewer::uploadMeshToGpu() {
    if (!m_glReady) return;

    m_vertexBuffer.bind();
    m_vertexBuffer.allocate(
        m_vertices.data(),
        static_cast<int>(m_vertices.size() * sizeof(PreviewVertex))
    );
    m_vertexBuffer.release();
    m_gpuDataDirty = false;
}

void MeshViewer::releaseGpuResources() {
    m_vao.destroy();
    m_vertexBuffer.destroy();
    m_program.removeAllShaders();
    m_glReady = false;
}

// ─────────────────────────────────────────────────────────────────────────────
// drawEmptyState
//
// We use QPainter only when there is no mesh.  Mixing QPainter with OpenGL every
// frame is slower and more fragile, so the real mesh rendering path stays pure
// OpenGL.
// ─────────────────────────────────────────────────────────────────────────────
void MeshViewer::drawEmptyState() {
    QPainter painter(this);
    painter.setPen(QColor(180, 186, 196));
    painter.drawText(rect(), Qt::AlignCenter, "Open an STL or OBJ file to preview the mesh");
}

// ─────────────────────────────────────────────────────────────────────────────
// Mouse interaction
// ─────────────────────────────────────────────────────────────────────────────
void MeshViewer::mousePressEvent(QMouseEvent* event) {
    m_lastMousePos = event->position();
    event->accept();
}

void MeshViewer::mouseMoveEvent(QMouseEvent* event) {
    const QPointF pos = event->position();
    const QPointF delta = pos - m_lastMousePos;
    m_lastMousePos = pos;

    if (event->buttons() & Qt::LeftButton) {
        m_camera.orbit(
            static_cast<float>(delta.x()) * kOrbitDegreesPerPixel,
            static_cast<float>(delta.y()) * kOrbitDegreesPerPixel
        );
        update();
        event->accept();
        return;
    }

    if ((event->buttons() & Qt::MiddleButton) ||
        (event->buttons() & Qt::RightButton))
    {
        m_camera.pan(
            static_cast<float>(delta.x()),
            static_cast<float>(delta.y()),
            static_cast<float>(width()),
            static_cast<float>(height())
        );
        update();
        event->accept();
        return;
    }

    QOpenGLWidget::mouseMoveEvent(event);
}

void MeshViewer::wheelEvent(QWheelEvent* event) {
    const float notches = static_cast<float>(event->angleDelta().y()) / kWheelStepsPerNotch;
    m_camera.zoom(notches);
    update();
    event->accept();
}

} // namespace cppSlicer
