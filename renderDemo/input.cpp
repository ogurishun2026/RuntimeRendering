#include "input.h"

#include <GLFW/glfw3.h>

namespace
{
    GLFWwindow* s_window      = nullptr;
    double      s_lastX       = 0.0;
    double      s_lastY       = 0.0;
    double      s_curX        = 0.0;
    double      s_curY        = 0.0;
    bool        s_firstFrame  = true;
    float       s_scrollAccum = 0.0f;
    float       s_scrollFrame = 0.0f;

    void scrollCallback(GLFWwindow* /*win*/, double /*xoff*/, double yoff)
    {
        s_scrollAccum += static_cast<float>(yoff);
    }
}

void Input::init(GLFWwindow* window)
{
    s_window = window;
    glfwSetScrollCallback(window, scrollCallback);
}

void Input::newFrame()
{
    if (!s_window) return;

    glfwGetCursorPos(s_window, &s_curX, &s_curY);
    if (s_firstFrame)
    {
        s_lastX = s_curX;
        s_lastY = s_curY;
        s_firstFrame = false;
    }

    s_scrollFrame = s_scrollAccum;
    s_scrollAccum = 0.0f;
}

bool Input::isKeyDown(int key)
{
    return s_window && glfwGetKey(s_window, key) == GLFW_PRESS;
}

bool Input::isMouseDown(int button)
{
    return s_window && glfwGetMouseButton(s_window, button) == GLFW_PRESS;
}

void Input::getMouseDelta(float& dx, float& dy)
{
    dx = static_cast<float>(s_curX - s_lastX);
    dy = static_cast<float>(s_curY - s_lastY);
    s_lastX = s_curX;
    s_lastY = s_curY;
}

float Input::getScrollDelta()
{
    return s_scrollFrame;
}
