/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file renderer.cpp OpenGL renderer lifecycle for immutable World3D scenes. */

#include "../stdafx.h"

#if defined(_WIN32)
#	include <windows.h>
#endif
#define GL_GLEXT_PROTOTYPES
#if defined(__APPLE__)
#	define GL_SILENCE_DEPRECATION
#	include <OpenGL/gl3.h>
#else
#	include <GL/gl.h>
#endif
#include "../3rdparty/opengl/glext.h"

#include "renderer.h"

#include "model.h"
#include "render_data.h"

#include "../safeguards.h"

namespace World3D {

static constexpr const char *VERTEX_SHADER = R"(
#version 150
in vec3 position;
in vec3 colour;
in vec3 instance_position;
in vec3 instance_scale;
in vec3 instance_colour;
out vec3 vertex_colour;
uniform mat4 view_projection;
uniform int instanced;
void main() {
	vec3 world_position = instanced != 0 ? position * instance_scale + instance_position : position;
	gl_Position = view_projection * vec4(world_position, 1.0);
	vertex_colour = instanced != 0 ? instance_colour : colour;
}
)";

static constexpr const char *FRAGMENT_SHADER = R"(
#version 150
in vec3 vertex_colour;
out vec4 fragment_colour;
void main() {
	fragment_colour = vec4(vertex_colour, 1.0);
}
)";

Renderer::~Renderer() { this->Shutdown(); }

bool Renderer::Initialize(const OpenGLFunctions &functions, int width, int height)
{
	if (functions.bind_frag_data_location == nullptr || functions.uniform_matrix_4fv == nullptr || functions.draw_arrays_instanced == nullptr || functions.vertex_attrib_divisor == nullptr) return false;
	this->gl = functions;
	this->Resize(width, height);

	GLuint vertex_shader = this->gl.create_shader(GL_VERTEX_SHADER);
	this->gl.shader_source(vertex_shader, 1, &VERTEX_SHADER, nullptr);
	this->gl.compile_shader(vertex_shader);
	GLint compiled = GL_FALSE;
	this->gl.get_shader_iv(vertex_shader, GL_COMPILE_STATUS, &compiled);
	if (compiled != GL_TRUE) {
		this->gl.delete_shader(vertex_shader);
		return false;
	}

	GLuint fragment_shader = this->gl.create_shader(GL_FRAGMENT_SHADER);
	this->gl.shader_source(fragment_shader, 1, &FRAGMENT_SHADER, nullptr);
	this->gl.compile_shader(fragment_shader);
	this->gl.get_shader_iv(fragment_shader, GL_COMPILE_STATUS, &compiled);
	if (compiled != GL_TRUE) {
		this->gl.delete_shader(vertex_shader);
		this->gl.delete_shader(fragment_shader);
		return false;
	}

	this->program = this->gl.create_program();
	this->gl.attach_shader(this->program, vertex_shader);
	this->gl.attach_shader(this->program, fragment_shader);
	this->gl.bind_frag_data_location(this->program, 0, "fragment_colour");
	this->gl.link_program(this->program);
	this->gl.delete_shader(vertex_shader);
	this->gl.delete_shader(fragment_shader);
	GLint linked = GL_FALSE;
	this->gl.get_program_iv(this->program, GL_LINK_STATUS, &linked);
	if (linked != GL_TRUE) {
		this->Shutdown();
		return false;
	}

	this->matrix_location = this->gl.get_uniform_location(this->program, "view_projection");
	this->instanced_location = this->gl.get_uniform_location(this->program, "instanced");
	this->gl.gen_vertex_arrays(1, &this->vertex_array);
	this->gl.bind_vertex_array(this->vertex_array);
	this->gl.gen_buffers(1, &this->vertex_buffer);
	this->gl.bind_buffer(GL_ARRAY_BUFFER, this->vertex_buffer);

	const GLint position = this->gl.get_attrib_location(this->program, "position");
	const GLint colour = this->gl.get_attrib_location(this->program, "colour");
	this->gl.enable_vertex_attrib_array(position);
	this->gl.enable_vertex_attrib_array(colour);
	this->gl.vertex_attrib_pointer(position, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void *>(offsetof(Vertex, position)));
	this->gl.vertex_attrib_pointer(colour, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void *>(offsetof(Vertex, colour)));
	this->gl.bind_vertex_array(0);

	static constexpr std::array<Vec3, 36> cube = {{
		{-0.5f,-0.5f,-0.5f},{ 0.5f,-0.5f,-0.5f},{ 0.5f, 0.5f,-0.5f},{-0.5f,-0.5f,-0.5f},{ 0.5f, 0.5f,-0.5f},{-0.5f, 0.5f,-0.5f},
		{-0.5f,-0.5f, 0.5f},{ 0.5f, 0.5f, 0.5f},{ 0.5f,-0.5f, 0.5f},{-0.5f,-0.5f, 0.5f},{-0.5f, 0.5f, 0.5f},{ 0.5f, 0.5f, 0.5f},
		{-0.5f,-0.5f,-0.5f},{-0.5f, 0.5f,-0.5f},{-0.5f, 0.5f, 0.5f},{-0.5f,-0.5f,-0.5f},{-0.5f, 0.5f, 0.5f},{-0.5f,-0.5f, 0.5f},
		{ 0.5f,-0.5f,-0.5f},{ 0.5f,-0.5f, 0.5f},{ 0.5f, 0.5f, 0.5f},{ 0.5f,-0.5f,-0.5f},{ 0.5f, 0.5f, 0.5f},{ 0.5f, 0.5f,-0.5f},
		{-0.5f, 0.5f,-0.5f},{ 0.5f, 0.5f,-0.5f},{ 0.5f, 0.5f, 0.5f},{-0.5f, 0.5f,-0.5f},{ 0.5f, 0.5f, 0.5f},{-0.5f, 0.5f, 0.5f},
		{-0.5f,-0.5f,-0.5f},{ 0.5f,-0.5f, 0.5f},{ 0.5f,-0.5f,-0.5f},{-0.5f,-0.5f,-0.5f},{-0.5f,-0.5f, 0.5f},{ 0.5f,-0.5f, 0.5f},
	}};
	this->gl.gen_vertex_arrays(1, &this->instance_array);
	this->gl.bind_vertex_array(this->instance_array);
	this->gl.gen_buffers(1, &this->cube_buffer);
	this->gl.bind_buffer(GL_ARRAY_BUFFER, this->cube_buffer);
	this->gl.buffer_data(GL_ARRAY_BUFFER, sizeof(cube), cube.data(), GL_STATIC_DRAW);
	this->gl.enable_vertex_attrib_array(position);
	this->gl.vertex_attrib_pointer(position, 3, GL_FLOAT, GL_FALSE, sizeof(Vec3), nullptr);

	this->gl.gen_buffers(1, &this->instance_buffer);
	this->gl.bind_buffer(GL_ARRAY_BUFFER, this->instance_buffer);
	const GLint instance_position = this->gl.get_attrib_location(this->program, "instance_position");
	const GLint instance_scale = this->gl.get_attrib_location(this->program, "instance_scale");
	const GLint instance_colour = this->gl.get_attrib_location(this->program, "instance_colour");
	for (GLint attribute : {instance_position, instance_scale, instance_colour}) {
		this->gl.enable_vertex_attrib_array(attribute);
		this->gl.vertex_attrib_divisor(attribute, 1);
	}
	this->gl.vertex_attrib_pointer(instance_position, 3, GL_FLOAT, GL_FALSE, sizeof(Instance), reinterpret_cast<void *>(offsetof(Instance, position)));
	this->gl.vertex_attrib_pointer(instance_scale, 3, GL_FLOAT, GL_FALSE, sizeof(Instance), reinterpret_cast<void *>(offsetof(Instance, scale)));
	this->gl.vertex_attrib_pointer(instance_colour, 3, GL_FLOAT, GL_FALSE, sizeof(Instance), reinterpret_cast<void *>(offsetof(Instance, colour)));
	this->gl.bind_vertex_array(0);
	return true;
}

void Renderer::Resize(int width, int height)
{
	this->width = std::max(width, 1);
	this->height = std::max(height, 1);
}

bool Renderer::Draw()
{
	if (this->program == 0) return false;
	RenderFrame frame = GetRenderFrame(static_cast<float>(this->width) / this->height);
	if (frame.scene == nullptr) return false;

	if (frame.scene->revision != this->gpu_revision) {
		std::vector<Vertex> vertices;
		this->static_instances.clear();
		for (const ChunkMesh &chunk : frame.scene->chunks) {
			vertices.insert(vertices.end(), chunk.mesh.vertices.begin(), chunk.mesh.vertices.end());
			this->static_instances.insert(this->static_instances.end(), chunk.instances.begin(), chunk.instances.end());
		}
		if (vertices.empty()) {
			vertices = {
				{{-8.0f,  0.0f, 0.0f}, {0.9f, 0.2f, 0.2f}},
				{{ 8.0f,  0.0f, 0.0f}, {0.2f, 0.9f, 0.2f}},
				{{ 0.0f, 12.0f, 0.0f}, {0.2f, 0.2f, 0.9f}},
			};
		}
		this->gl.bind_buffer(GL_ARRAY_BUFFER, this->vertex_buffer);
		this->gl.buffer_data(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(), GL_DYNAMIC_DRAW);
		this->vertex_count = static_cast<GLsizei>(vertices.size());
		this->gpu_revision = frame.scene->revision;
	}
	std::vector<Instance> instances = this->static_instances;
	instances.insert(instances.end(), frame.moving_instances.begin(), frame.moving_instances.end());
	this->gl.bind_buffer(GL_ARRAY_BUFFER, this->instance_buffer);
	this->gl.buffer_data(GL_ARRAY_BUFFER, instances.size() * sizeof(Instance), instances.data(), GL_DYNAMIC_DRAW);
	this->instance_count = static_cast<GLsizei>(instances.size());

	this->gl.viewport(0, 0, this->width, this->height);
	this->gl.clear_colour(0.34f, 0.62f, 0.84f, 1.0f);
	this->gl.enable(GL_DEPTH_TEST);
	this->gl.depth_func(GL_LESS);
	this->gl.disable(GL_BLEND);
	this->gl.clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	this->gl.use_program(this->program);
	this->gl.uniform_matrix_4fv(this->matrix_location, 1, GL_FALSE, frame.view_projection.data());
	this->gl.uniform_1i(this->instanced_location, 0);
	this->gl.bind_vertex_array(this->vertex_array);
	this->gl.draw_arrays(GL_TRIANGLES, 0, this->vertex_count);
	if (this->instance_count != 0) {
		this->gl.uniform_1i(this->instanced_location, 1);
		this->gl.bind_vertex_array(this->instance_array);
		this->gl.draw_arrays_instanced(GL_TRIANGLES, 0, 36, this->instance_count);
	}

	/* Restore the state required by the existing 2D cursor renderer. */
	this->gl.bind_vertex_array(0);
	this->gl.bind_buffer(GL_ARRAY_BUFFER, 0);
	this->gl.use_program(0);
	this->gl.disable(GL_DEPTH_TEST);
	this->gl.enable(GL_BLEND);
	this->gl.clear_colour(0.0f, 0.0f, 0.0f, 1.0f);
	return true;
}

void Renderer::Invalidate()
{
	this->gpu_revision = 0;
	this->vertex_count = 0;
	this->instance_count = 0;
	this->static_instances.clear();
}

void Renderer::Shutdown()
{
	if (this->vertex_buffer != 0 && this->gl.delete_buffers != nullptr) this->gl.delete_buffers(1, &this->vertex_buffer);
	if (this->cube_buffer != 0 && this->gl.delete_buffers != nullptr) this->gl.delete_buffers(1, &this->cube_buffer);
	if (this->instance_buffer != 0 && this->gl.delete_buffers != nullptr) this->gl.delete_buffers(1, &this->instance_buffer);
	if (this->vertex_array != 0 && this->gl.delete_vertex_arrays != nullptr) this->gl.delete_vertex_arrays(1, &this->vertex_array);
	if (this->instance_array != 0 && this->gl.delete_vertex_arrays != nullptr) this->gl.delete_vertex_arrays(1, &this->instance_array);
	if (this->program != 0 && this->gl.delete_program != nullptr) this->gl.delete_program(this->program);
	this->vertex_buffer = 0;
	this->vertex_array = 0;
	this->instance_array = 0;
	this->cube_buffer = 0;
	this->instance_buffer = 0;
	this->program = 0;
	this->Invalidate();
}

} // namespace World3D
