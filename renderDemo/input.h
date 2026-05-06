#pragma once

struct GLFWwindow;

class Input
{
public:
    static void init(GLFWwindow* window);
    static void newFrame();

    static bool  isKeyDown(int glfwKey);
    static bool  isMouseDown(int glfwButton);
    static void  getMouseDelta(float& dxOut, float& dyOut);
    static float getScrollDelta();
};
