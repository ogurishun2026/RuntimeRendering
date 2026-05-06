#include "camera.h"

#include <bx/math.h>
#include <cmath>

namespace
{
    inline float clampf(float v, float lo, float hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }
}

Camera::Camera() = default;

void Camera::setTarget(float x, float y, float z)
{
    m_target[0] = x; m_target[1] = y; m_target[2] = z;
}

void Camera::orbit(float dYaw, float dPitch)
{
    m_yaw   += dYaw;
    m_pitch  = clampf(m_pitch + dPitch, -kPitchLimit, kPitchLimit);
}

void Camera::zoom(float scrollSteps)
{
    // Each scroll notch scales distance by ~0.9 (in) or ~1.111 (out).
    m_distance *= std::pow(0.9f, scrollSteps);
    m_distance  = clampf(m_distance, kMinDistance, kMaxDistance);
}

void Camera::panTarget(float dRight, float dForward)
{
    // Forward = full 3D view direction (含 pitch): (sy*cp, -sp, cy*cp).
    //   pitch>0 → 相机俯视，forward_y<0，按 W 沿视线下沉。
    // Right   = 水平 strafe (与 world-up 垂直): (cy, 0, -sy).
    //   保持横向移动始终水平，避免侧移因俯仰带歪。
    const float sy = std::sin(m_yaw);
    const float cy = std::cos(m_yaw);
    const float sp = std::sin(m_pitch);
    const float cp = std::cos(m_pitch);

    m_target[0] += dForward * sy * cp + dRight * cy;
    m_target[1] += dForward * (-sp);
    m_target[2] += dForward * cy * cp - dRight * sy;
}

void Camera::getPosition(float* outPos) const
{
    const float cp = std::cos(m_pitch);
    const float sp = std::sin(m_pitch);
    const float cy = std::cos(m_yaw);
    const float sy = std::sin(m_yaw);

    // Camera offset from target (left-handed, +pitch raises camera):
    //   yaw=0,pitch=0  →  (0, 0, -distance)  (matches original lookAt eye)
    //   pitch>0        →  camera rises in +y, looking down at target
    outPos[0] = m_target[0] - m_distance * cp * sy;
    outPos[1] = m_target[1] + m_distance * sp;
    outPos[2] = m_target[2] - m_distance * cp * cy;
}

void Camera::getViewMatrix(float* outView) const
{
    float pos[3];
    getPosition(pos);
    bx::mtxLookAt(outView,
        bx::Vec3(pos[0], pos[1], pos[2]),
        bx::Vec3(m_target[0], m_target[1], m_target[2]),
        bx::Vec3(0.0f, 1.0f, 0.0f));
}
