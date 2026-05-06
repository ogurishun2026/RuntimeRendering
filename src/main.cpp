#include <bgfx/bgfx.h>
#include <bgfx/platform.h>
#include <GLFW/glfw3.h>

// Prevent Windows.h from defining min/max macros
#define NOMINMAX
// Include GLFW native headers for platform-specific window access
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#define BX_PLATFORM_WINDOWS 1

#include <bx/bx.h>
#include <bx/math.h>

#include <cstdio>
#include <cstdlib>

static int s_width = 1280;
static int s_height = 720;
static bool s_exit = false;

static void glfw_error_callback(int error, const char* description)
{
    fprintf(stderr, "GLFW Error %d: %s\n", error, description);
}

static void glfw_key_callback(GLFWwindow* window, int key, int scancode, int action, int mods)
{
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
    {
        s_exit = true;
    }
}

static void glfw_framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
    s_width = width;
    s_height = height;
    bgfx::reset(width, height, BGFX_RESET_VSYNC);
}

int main(int argc, char** argv)
{
    // Initialize GLFW
    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit())
    {
        fprintf(stderr, "Failed to initialize GLFW\n");
        return -1;
    }

    // Configure GLFW for bgfx
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    // Create window
    GLFWwindow* window = glfwCreateWindow(s_width, s_height, "Realtime Renderer", nullptr, nullptr);
    if (!window)
    {
        fprintf(stderr, "Failed to create GLFW window\n");
        glfwTerminate();
        return -1;
    }

    glfwSetKeyCallback(window, glfw_key_callback);
    glfwSetFramebufferSizeCallback(window, glfw_framebuffer_size_callback);

    // Get native window handle
#if BX_PLATFORM_WINDOWS
    HWND hwnd = glfwGetWin32Window(window);
    bgfx::Init init;
    init.platformData.nwh = hwnd;
#elif BX_PLATFORM_LINUX
    Window x11wnd = glfwGetX11Window(window);
    Display* display = glfwGetX11Display();
    bgfx::Init init;
    init.platformData.nwh = (void*)(uintptr_t)x11wnd;
    init.platformData.ndt = display;
#elif BX_PLATFORM_OSX
    NSWindow* nswnd = glfwGetCocoaWindow(window);
    bgfx::Init init;
    init.platformData.nwh = nswnd;
#else
    bgfx::Init init;
#endif

    // Initialize bgfx with OpenGL backend
    init.type = bgfx::RendererType::OpenGL;
    init.resolution.width = s_width;
    init.resolution.height = s_height;
    init.resolution.reset = BGFX_RESET_VSYNC;

    if (!bgfx::init(init))
    {
        fprintf(stderr, "Failed to initialize bgfx\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    // Set debug flags
    bgfx::setDebug(BGFX_DEBUG_TEXT);

    // Set view clear state
    bgfx::setViewClear(0,
        BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
        0x443355FF,  // Dark purple background
        1.0f,
        0
    );

    // Main loop
    while (!s_exit && !glfwWindowShouldClose(window))
    {
        glfwPollEvents();

        // Set view rectangle
        bgfx::setViewRect(0, 0, 0, uint16_t(s_width), uint16_t(s_height));

        // Clear the view
        bgfx::touch(0);

        // Submit frame
        bgfx::frame();
    }

    // Cleanup
    bgfx::shutdown();
    glfwDestroyWindow(window);
    glfwTerminate();

    return 0;
}
