#pragma once

class Camera
{
public:
    Camera();

    void orbit(float deltaYawRad, float deltaPitchRad);
    void zoom(float scrollSteps);
    void panTarget(float dRight, float dForward);

    void getViewMatrix(float* outView16) const;
    void getPosition(float* outPos3) const;

    void setTarget(float x, float y, float z);
    float getDistance() const { return m_distance; }

    float fovDeg     = 60.0f;
    float nearPlane  = 0.1f;
    float farPlane   = 100.0f;

private:
    float m_target[3] = { 0.0f, 0.0f, 0.0f };
    float m_yaw       = 0.0f;
    float m_pitch     = 0.25f;
    float m_distance  = 6.0f;

    static constexpr float kMinDistance =  0.5f;
    static constexpr float kMaxDistance = 80.0f;
    static constexpr float kPitchLimit  =  1.55f;
};
