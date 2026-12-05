#pragma once

#include <array>

#include <glm/glm.hpp>

namespace Eugenix
{
	enum struct Key
	{
		A,

		Count
	};

	enum struct Button
	{
		Left,

		Count
	};

	struct InputState
	{
		std::array<bool, static_cast<size_t>(Key::Count)> keyStates{};
		std::array<bool, static_cast<size_t>(Button::Count)> buttonStates{};

		glm::vec2 mousePosition{};
		glm::vec2 lastMousePosition{};
		glm::vec2 mouseDelta{};
		float wheelDelta = 0.0f;
		bool relativeMouse = false;
	};

	class InputClass
	{
		bool KeyPressed(Key key) const
		{
			return _state.keyStates[static_cast<size_t>(key)];
		}

	private:
		InputState _state;
	};

	namespace Input
	{
		std::array<bool, static_cast<size_t>(Key::Count)> keyStates;
		std::array<bool, static_cast<size_t>(Button::Count)> buttonStates;

		void UpdateMousePosition(float x, float y);
		glm::dvec2 GetMousePosition();
		void OnMouseWheel(float delta);
		float ConsumeMouseWheel();

		bool ButtonPressed(Eugenix::Button button);
		void UpdateButtonState(uint32_t, bool state);

		bool KeyPressed(Eugenix::Key key);
		void UpdateKeyState(uint32_t key, bool state);

		// ”правление захватом мыши (если true Ч мышь не выходит за окно, приходит input даже вне окна)
		void SetMouseLocked(bool locked);
		bool IsMouseLocked();

		// ”правление видимостью курсора
		void SetCursorVisible(bool visible);
		bool IsCursorVisible();
	}
}