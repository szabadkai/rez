#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// arcballcamera.h — turntable-style camera for 3D viewport navigation
//
// A "turntable" (or "orbit") camera revolves around a fixed target point,
// keeping the world Z axis pointing up at all times.  This is the camera
// model used by virtually every 3D printing slicer and CAD tool because
// the user needs a stable "up" reference — the build plate is always down.
//
// Three interaction modes:
//   Orbit  — left-drag rotates around the target (yaw around Z, pitch up/down)
//   Pan    — middle-drag slides the target in the screen plane
//   Zoom   — scroll wheel moves the camera closer to / farther from the target
//
// Design choice — Euler angles (yaw+pitch) instead of quaternion arcball:
//   A quaternion arcball allows arbitrary rotation including roll, which is
//   disorienting in a slicer context.  Euler angles with pitch clamped to
//   ±89° prevent gimbal lock while keeping the horizon stable.
// ─────────────────────────────────────────────────────────────────────────────

#include <QMatrix4x4>   // 4×4 matrix — model/view/projection transforms
#include <QVector3D>    // 3-component float vector (Qt's equivalent of Vec3)

// Forward-declare our own Vec3-based BoundingBox so we don't pull in mesh.h.
// The full definition is only needed in the .cpp where fitToBox() is defined.
namespace cppSlicer { struct BoundingBox; }

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// ArcballCamera — computes view and projection matrices from orbit parameters
//
// The camera's position is defined in spherical coordinates relative to a
// target point:
//
//   eye.x = target.x + distance × cos(pitch) × sin(yaw)
//   eye.y = target.y + distance × cos(pitch) × cos(yaw)
//   eye.z = target.z + distance × sin(pitch)
//
// This parametrisation places the camera on a sphere centred at the target.
// Yaw rotates around the world Z axis; pitch tilts up/down from the horizon.
//
// The world "up" direction is +Z (standard for 3D printing, where Z is the
// build / layer axis).  This differs from many OpenGL tutorials which use +Y
// as up.
// ─────────────────────────────────────────────────────────────────────────────
class ArcballCamera {
public:
    ArcballCamera();

    // ── Matrix accessors ─────────────────────────────────────────────────────
    // The view matrix transforms world coordinates into camera (eye) space.
    // The projection matrix applies perspective foreshortening.
    // Together: gl_Position = projection × view × model × vertexPosition.

    QMatrix4x4 viewMatrix() const;
    QMatrix4x4 projectionMatrix(float aspectRatio) const;

    // The camera's world-space position (the "eye"), computed from spherical
    // coordinates.  Needed by the fragment shader for specular highlights.
    QVector3D eyePosition() const;

    // ── Interaction ──────────────────────────────────────────────────────────
    // Each method corresponds to a mouse gesture in the viewport.

    // Orbit: rotate around the target by delta degrees.
    // deltaYaw rotates horizontally (around Z), deltaPitch tilts vertically.
    void orbit(float deltaYaw, float deltaPitch);

    // Pan: translate the target point in the camera's screen plane.
    // dx/dy are mouse-pixel deltas; vpWidth/vpHeight are the viewport size.
    // The pan amount is scaled by distance so it feels consistent at any zoom.
    void pan(float dx, float dy, float vpWidth, float vpHeight);

    // Zoom: move the camera closer to or farther from the target.
    // Positive delta zooms in (closer), negative zooms out.
    // Uses multiplicative scaling so zoom speed feels proportional at any range.
    void zoom(float delta);

    // Reset the camera to nicely frame a bounding box — positions the target
    // at the box centre and backs the camera out far enough to see it all.
    void fitToBox(const BoundingBox& bounds);

    // Override perspective clipping range.  The viewer computes this from the
    // loaded mesh size so depth-buffer precision stays good for both tiny and
    // very large models.
    void setClipPlanes(float nearPlane, float farPlane);

    // ── Accessors ────────────────────────────────────────────────────────────
    QVector3D target()   const { return m_target; }
    float     distance() const { return m_distance; }

private:
    // ── Orbit parameters ─────────────────────────────────────────────────────
    QVector3D m_target;              // the point the camera orbits around
    float     m_distance = 300.f;    // radial distance from target to eye
    float     m_yaw      = -45.f;    // horizontal angle around Z (degrees)
    float     m_pitch    =  30.f;    // vertical tilt from horizon (degrees, ±89)

    // ── Perspective parameters ───────────────────────────────────────────────
    float     m_fov       = 45.f;    // vertical field of view (degrees)
    float     m_nearPlane = 0.1f;    // near clipping plane distance
    float     m_farPlane  = 10000.f; // far clipping plane distance
    float     m_sceneRadius = 100.f; // bounding-sphere radius of fitted mesh
};

} // namespace cppSlicer
