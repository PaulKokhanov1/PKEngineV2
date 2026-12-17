#define GLFW_INCLUDE_VULKAN
#include "glm/glm.hpp"
#include "GLFW/glfw3.h"
#include "vulkan/vulkan.h"
#include "Renderer.h"

#include <iostream>

GLFWwindow* createWindow(int width, int height)
{
	if (!glfwInit())
	{
		throw std::runtime_error("Failed to initialize GLFW");
	}
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);

	GLFWwindow* window = glfwCreateWindow(800, 600, "vulkan window", NULL, NULL);
	if (!window)
	{
		glfwTerminate();
		throw std::runtime_error("Failed to create GLFW window");
	}
	return window;
}

bool shouldClose(GLFWwindow* window) {
	return glfwWindowShouldClose(window);
}
void pollEvents() {
	glfwPollEvents();
}

int main() {
	Renderer renderer;
	GLFWwindow* window = nullptr;
	try {
		window = createWindow(1280, 720);
	}
	catch (const std::runtime_error& e) {
		std::cout << e.what() << std::endl;
	}
	// Attach Vulkan to the window
	uint32_t width = 1280;
	uint32_t height = 720;
	renderer.initVulkan(window, width, height);
	renderer.initSyncStructs();

	while (!shouldClose(window))
	{
		pollEvents();
		renderer.drawFrame();
	}

	renderer.cleanUp();

	if (window) glfwDestroyWindow(window);
	glfwTerminate();

	return 0;
}