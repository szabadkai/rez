// ─────────────────────────────────────────────────────────────────────────────
// arcballcamera.cpp — turntable camera implementation
//
// SPHERICAL COORDINATE SYSTEM
// ═══════════════════════════
// The camera lives on a sphere of radius `distance` centred at `target`.
// Its position (the "eye") is defined by two angles:
//
//   yaw   — rotation around the world Z axis, measured from the +Y axis.
//           0° → camera looks along -Y.  90° → camera looks along -X.
//
//   pitch — elevation above the XY plane, measured from the horizon.
//           0° → camera is level with the target.  +89° → nearly overhead.
//
// Converting spherical (yaw, pitch, distance) to Cartesian (x, y, z):
//
//   eye.x = target.x + distance × cos(pitch) × sin(yaw)
//   eye.y = target.y + distance × cos(pitch) × cos(yaw)
//   eye.z = target.z + distance × sin(pitch)
//
// These are the standard spherical-to-Cartesian formulas with the
// convention that Z is up (not Y).
// ─────────────────────────────────────────────────────────────────────────────

#include "arcballcamera.h"

#include "mesh.h"       // BoundingBox — needed for fitToBox()

#include <QtMath>       // qDegreesToRadians, qRadiansToDegrees — angle conversion
#include <algorithm>    // std::clamp — pitch clamping

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// Constructor — sets up a reasonable default view
// ─────────────────────────────────────────────────────────────────────────────
ArcballCamera::ArcballCamera()
    : m_target(0.f, 0.f, 0.f)
{
}

// ─────────────────────────────────────────────────────────────────────────────
// eyePosition — compute the camera's world-space position
//
// Converts spherical coordinates (yaw, pitch, distance) into a Cartesian
// point relative to the target.
// ─────────────────────────────────────────────────────────────────────────────
QVector3D ArcballCamera::eyePosition() const {
    const float yawRad   = qDegreesToRadians(m_yaw);
    const float pitchRad = qDegreesToRadians(m_pitch);

    // cos(pitch) scales the horizontal components; at pitch=90° the camera
    // would be directly above the target, so x/y contributions vanish.
    const float cosPitch = std::cos(pitchRad);

    return m_target + QVector3D(
        m_distance * cosPitch * std::sin(yawRad),
        m_distance * cosPitch * std::cos(yawRad),
        m_distance * std::sin(pitchRad)
    );
}

// ─────────────────────────────────────────────────────────────────────────────
// viewMatrix — the "lookAt" transform
//
// QMatrix4x4::lookAt(eye, center, up) constructs a matrix that:
//   1. Translates the world so `eye` is at the origin
//   2. Rotates so that `center` is along the -Z axis (into the screen)
//   3. Aligns `up` with the +Y axis of the view
//
// This is the standard "view matrix" used in every 3D application.
// ─────────────────────────────────────────────────────────────────────────────
QMatrix4x4 ArcballCamera::viewMatrix() const {
    QMatrix4x4 view;
    view.lookAt(
        eyePosition(),               // where the camera is
        m_target,                     // what it looks at
        QVector3D(0.f, 0.f, 1.f)     // world up = +Z (3D printing convention)
    );
    return view;
}

// ─────────────────────────────────────────────────────────────────────────────
// projectionMatrix — perspective projection
//
// QMatrix4x4::perspective(fov, aspect, near, far) constructs a projection
// matrix that applies perspective foreshortening:
//   - Objects closer to the camera appear larger
//   - Objects beyond `far` or closer than `near` are clipped (invisible)
//   - `fov` is the vertical field of view in degrees
//   - `aspect` = width/height of the viewport
//
// The near/far ratio should be as small as practical to maximise depth-buffer
// precision.  We compute a tight range from the current camera distance and
// fitted mesh radius instead of using one huge fixed range for every model.
// ─────────────────────────────────────────────────────────────────────────────
QMatrix4x4 ArcballCamera::projectionMatrix(float aspectRatio) const {
    const float nearPlane = std::max(m_distance - m_sceneRadius * 2.5f, m_nearPlane);
    const float farPlane = std::max(m_distance + m_sceneRadius * 2.5f,
                                    nearPlane + 1.f);

    QMatrix4x4 proj;
    proj.perspective(m_fov, aspectRatio, nearPlane, farPlane);
    return proj;
}

// ─────────────────────────────────────────────────────────────────────────────
// orbit — rotate the camera around the target
//
// Adding to yaw spins the camera horizontally (like a record turntable).
// Adding to pitch tilts it up or down.  Pitch is clamped to ±89° to
// prevent "flipping over" at the poles (gimbal lock), which would cause
// the view to snap wildly.
// ─────────────────────────────────────────────────────────────────────────────
void ArcballCamera::orbit(float deltaYaw, float deltaPitch) {
    m_yaw   += deltaYaw;
    m_pitch += deltaPitch;
    m_pitch  = std::clamp(m_pitch, -89.f, 89.f);
}

// ─────────────────────────────────────────────────────────────────────────────
// pan — translate the target in the camera's screen plane
//
// "Panning" means sliding the scene left/right/up/down without rotating.
// We need to move the target point in the plane perpendicular to the view
// direction, by an amount proportional to the mouse movement.
//
// To keep panning feel consistent at any zoom level, we scale the mouse
// pixels by (distance / viewport-height).  At greater distances the same
// pixel drag covers more world-space — which matches the user's expectation
// that "things further away need bigger drags".
// ─────────────────────────────────────────────────────────────────────────────
void ArcballCamera::pan(float dx, float dy, float vpWidth, float vpHeight) {
    // Avoid division by zero if the viewport hasn't been sized yet.
    if (vpHeight < 1.f) return;

    // ── Build the camera's local axes ────────────────────────────────────────
    // The view direction is from eye towards target.
    // The "right" axis is perpendicular to both view and world-up.
    // The "up" axis is perpendicular to both right and view.
    const QVector3D forward = (m_target - eyePosition()).normalized();
    const QVector3D worldUp(0.f, 0.f, 1.f);
    const QVector3D right = QVector3D::crossProduct(forward, worldUp).normalized();
    const QVector3D up    = QVector3D::crossProduct(right, forward).normalized();

    // Scale factor: how many world units one pixel of mouse movement
    // corresponds to.  The tangent term accounts for the FOV — a wider FOV
    // means each pixel covers more of the scene.
    const float scale = 2.f * m_distance * std::tan(qDegreesToRadians(m_fov * 0.5f))
                        / vpHeight;

    // Move the target in the screen plane.
    // Negative dx because dragging right should move the scene left (the
    // target moves in the opposite direction of the mouse).
    m_target += right * (-dx * scale) + up * (dy * scale);
}

// ─────────────────────────────────────────────────────────────────────────────
// zoom — move the camera closer to or farther from the target
//
// Uses multiplicative scaling: distance *= (1 - delta × 0.1).
// This makes zoom speed proportional to current distance — zooming into
// a tiny detail is just as responsive as zooming out from a full scene.
//
// Clamped to prevent the camera from passing through the target (distance
// too small) or flying off to infinity (distance too large).
// ─────────────────────────────────────────────────────────────────────────────
void ArcballCamera::zoom(float delta) {
    m_distance *= (1.f - delta * 0.1f);
    m_distance  = std::clamp(m_distance, 0.1f, 50000.f);
}

// ─────────────────────────────────────────────────────────────────────────────
// setClipPlanes
//
// Perspective projection maps camera-space depth into a finite depth buffer
// (usually 24 bits).  If the near/far range is unnecessarily huge, many
// different world-space depths collapse into almost the same depth value and
// surfaces can appear to flicker or bleed through each other.
//
// The caller should pick the tightest range that still encloses the mesh.
// ─────────────────────────────────────────────────────────────────────────────
void ArcballCamera::setClipPlanes(float nearPlane, float farPlane) {
    m_nearPlane = std::max(nearPlane, 0.001f);
    m_farPlane = std::max(farPlane, m_nearPlane + 1.f);
}

// ─────────────────────────────────────────────────────────────────────────────
// fitToBox — reset the camera to frame a bounding box
//
// Positions the target at the box centre and backs the camera out far
// enough to see the entire box.  Sets a pleasant 3/4 view angle.
//
// The distance is computed from the box's diagonal length and the vertical
// FOV.  The formula: distance = (diagonal/2) / tan(fov/2) ensures the
// bounding sphere of the box just fits inside the vertical field of view.
// We multiply by 1.5 for some breathing room.
// ─────────────────────────────────────────────────────────────────────────────
void ArcballCamera::fitToBox(const BoundingBox& bounds) {
    // Centre of the bounding box in world space.
    m_target = QVector3D(
        (bounds.xMin() + bounds.xMax()) * 0.5f,
        (bounds.yMin() + bounds.yMax()) * 0.5f,
        (bounds.zMin() + bounds.zMax()) * 0.5f
    );

    // Diagonal = straight-line distance across the box, corner to corner.
    const float diagonal = std::sqrt(
        bounds.width()  * bounds.width()  +
        bounds.depth()  * bounds.depth()  +
        bounds.height() * bounds.height()
    );
    const float radius = std::max(diagonal * 0.5f, 1.f);
    m_sceneRadius = radius;

    // Back out far enough so the box fits in the viewport with some margin.
    const float halfFovRad = qDegreesToRadians(m_fov * 0.5f);
    m_distance = radius / std::tan(halfFovRad) * 1.5f;

    // Keep the minimum near plane proportional to this model.  projectionMatrix
    // recomputes the actual near/far range from the current zoom distance.
    m_nearPlane = std::max(radius * 0.001f, 0.01f);
    m_farPlane  = m_distance + radius * 2.5f;

    // A pleasant default viewing angle: 3/4 view from the front-left.
    m_yaw   = -45.f;
    m_pitch =  30.f;
}

} // namespace cppSlicer
