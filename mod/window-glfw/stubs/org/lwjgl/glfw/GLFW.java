package org.lwjgl.glfw;

public class GLFW {
    public static native void glfwWindowHint(int hint, int value);

    public static native long glfwGetCurrentContext();

    public static native int glfwGetWindowAttrib(long window, int attrib);

    public static native void glfwShowWindow(long window);

    public static native void glfwHideWindow(long window);

    public static native void glfwRestoreWindow(long window);

    public static native void glfwFocusWindow(long window);

    public static native void glfwSetWindowShouldClose(long window, boolean value);

    public static native GLFWWindowCloseCallback glfwSetWindowCloseCallback(long window, GLFWWindowCloseCallbackI callback);
}
