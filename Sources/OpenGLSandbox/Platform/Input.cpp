#include <cstdint>

#include <glm/glm.hpp>

#include "Input.h"

namespace
{
	glm::vec2 mousePosition{ 0.0f, 0.0f };
	float mouseWheelDelta{ 0.0f };

	bool mouseLocked{ false };
	bool cursorVisible{ true };
}

namespace Input
{
	void UpdateMousePosition(float x, float y)
	{
		mousePosition = { x, y };
	}

	glm::dvec2 GetMousePosition()
	{
		return mousePosition;
	}

	void OnMouseWheel(float delta)
	{
		mouseWheelDelta += delta; // аккумулируем (можно заменить на последнее значение)
	}

	float ConsumeMouseWheel()
	{
		float delta = mouseWheelDelta;
		mouseWheelDelta = 0.0f;
		return delta;
	}

	bool ButtonPressed(Eugenix::Button button)
	{
		return true;
	}
	void UpdateButtonState(uint32_t, bool state)
	{

	}

	bool KeyPressed(Eugenix::Key key)
	{
		return true;
	}
	void UpdateKeyState(uint32_t key, bool state)
	{

	}

	// Управление захватом мыши (если true — мышь не выходит за окно, приходит input даже вне окна)
	void SetMouseLocked(bool locked)
	{
		mouseLocked = locked;
	}
	bool IsMouseLocked()
	{
		return mouseLocked;
	}

	// Управление видимостью курсора
	void SetCursorVisible(bool visible)
	{
		cursorVisible = visible;
	}
	bool IsCursorVisible()
	{
		return cursorVisible;
	}
}

