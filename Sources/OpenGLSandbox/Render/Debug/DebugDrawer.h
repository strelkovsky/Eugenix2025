#pragma once

#include <map>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "Render/OpenGL/ShaderProgramBuilder.h"

#define RGB3(r,g,b)   ( ((r)<<16) | ((g)<<8) | (b) )
#define RED     RGB3(   255,48,48 )

namespace
{
	const char* vertexSource = R"(
#version 330 core
layout(location = 0) in vec3 vertexPosition;
uniform mat4 MVP;
uniform vec3 u_color;
out vec3 out_color;
void main()
{
	gl_Position =  MVP * vec4(vertexPosition, 1);
	out_color = u_color;
}
)";

	const char* fragmentSource = R"(
#version 330 core
in vec3 out_color;
out vec4 fragcolor;
void main()
{
	fragcolor = vec4(out_color, 1.0);
}
)";

	int MatrixID;
	int ColorID;

	inline constexpr glm::vec3 RGBToVec(unsigned rgb)
	{
		return { ((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, ((rgb >> 0) & 255) / 255.f };
	}

	GLuint vao, vbo;
	Eugenix::Render::OpenGL::ShaderProgram pipeline;
}

namespace Eugenix::Render::DebugDraw
{
	std::map<unsigned, std::vector<glm::vec3>> lines;

	inline bool Init()
	{
		pipeline = OpenGL::MakeShaderProgram(vertexSource, fragmentSource);

		MatrixID = glGetUniformLocation(pipeline.NativeHandle(), "MVP");
		ColorID = glGetUniformLocation(pipeline.NativeHandle(), "u_color");

		glGenVertexArrays(1, &vao);
		glGenBuffers(1, &vbo);

		return true;
	}

	inline void Cleanup()
	{
		pipeline.Destroy();
		glDeleteVertexArrays(1, &vao);
		glDeleteBuffers(1, &vbo);
	}

	inline void DrawLine(const glm::vec3& from, const glm::vec3& to, unsigned rgb)
	{
		lines[rgb].push_back(from);
		lines[rgb].push_back(to);
	}

	inline void Flush(const glm::mat4& projView)
	{
		if (lines.empty())
			return;

		pipeline.Bind();

		glUniformMatrix4fv(MatrixID, 1, GL_FALSE, glm::value_ptr(projView));

		// TODO: сделать интерфейс
		glBindVertexArray(vao);
		glBindBuffer(GL_ARRAY_BUFFER, vbo);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), 0);

		//glEnable(GL_DEPTH_TEST);
		//glDepthFunc(GL_LEQUAL);
		//glEnable(GL_PROGRAM_POINT_SIZE); // for GL_POINTS
		//glEnable(GL_LINE_SMOOTH); // for GL_LINES (thin)

		// Draw Lines
		{
			for (auto& it : lines)
			{
				const auto color = RGBToVec(it.first);
				glUniform3f(ColorID, color.x, color.y, color.z);

				const size_t count = it.second.size();
				glBufferData(GL_ARRAY_BUFFER, count * sizeof(glm::vec3), it.second.data(), GL_STATIC_DRAW);
				glDrawArrays(GL_LINES, 0, count);
			}
		}

		//glEnable(GL_DEPTH_TEST);
		//glDepthFunc(GL_LESS);
		//glDisable(GL_LINE_SMOOTH);
		//glDisable(GL_PROGRAM_POINT_SIZE);
		glBindVertexArray(0);

		lines.clear(); // TODO: надо по другому - без реальной очистки памяти
	}
} // namespace Eugenix::Render::DebugDraw