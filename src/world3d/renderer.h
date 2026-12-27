/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file renderer.h OpenGL renderer lifecycle for immutable World3D scenes. */

#ifndef WORLD3D_RENDERER_H
#define WORLD3D_RENDERER_H

#include "model.h"

namespace World3D {

struct OpenGLFunctions {
	decltype(&glEnable) enable;
	decltype(&glDisable) disable;
	decltype(&glDepthFunc) depth_func;
	decltype(&glViewport) viewport;
	decltype(&glClearColor) clear_colour;
	decltype(&glClear) clear;
	decltype(&glDrawArrays) draw_arrays;
	decltype(&glDrawArraysInstanced) draw_arrays_instanced;
	decltype(&glGenBuffers) gen_buffers;
	decltype(&glDeleteBuffers) delete_buffers;
	decltype(&glBindBuffer) bind_buffer;
	decltype(&glBufferData) buffer_data;
	decltype(&glGenVertexArrays) gen_vertex_arrays;
	decltype(&glDeleteVertexArrays) delete_vertex_arrays;
	decltype(&glBindVertexArray) bind_vertex_array;
	decltype(&glCreateProgram) create_program;
	decltype(&glDeleteProgram) delete_program;
	decltype(&glLinkProgram) link_program;
	decltype(&glUseProgram) use_program;
	decltype(&glGetProgramiv) get_program_iv;
	decltype(&glCreateShader) create_shader;
	decltype(&glDeleteShader) delete_shader;
	decltype(&glShaderSource) shader_source;
	decltype(&glCompileShader) compile_shader;
	decltype(&glAttachShader) attach_shader;
	decltype(&glGetShaderiv) get_shader_iv;
	decltype(&glGetUniformLocation) get_uniform_location;
	decltype(&glUniformMatrix4fv) uniform_matrix_4fv;
	decltype(&glUniform1i) uniform_1i;
	decltype(&glGetAttribLocation) get_attrib_location;
	decltype(&glEnableVertexAttribArray) enable_vertex_attrib_array;
	decltype(&glVertexAttribPointer) vertex_attrib_pointer;
	decltype(&glVertexAttribDivisor) vertex_attrib_divisor;
	decltype(&glBindFragDataLocation) bind_frag_data_location;
};

class Renderer {
public:
	Renderer() = default;
	~Renderer();

	bool Initialize(const OpenGLFunctions &functions, int width, int height);
	void Resize(int width, int height);
	bool Draw();
	void Invalidate();
	void Shutdown();

private:
	OpenGLFunctions gl{};
	GLuint program = 0;
	GLuint vertex_array = 0;
	GLuint vertex_buffer = 0;
	GLuint instance_array = 0;
	GLuint cube_buffer = 0;
	GLuint instance_buffer = 0;
	GLint matrix_location = -1;
	GLint instanced_location = -1;
	int width = 0;
	int height = 0;
	uint64_t gpu_revision = 0;
	GLsizei vertex_count = 0;
	GLsizei instance_count = 0;
	std::vector<Instance> static_instances;
};

} // namespace World3D

#endif /* WORLD3D_RENDERER_H */
