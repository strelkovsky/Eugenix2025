#pragma once

#include <cstdint>

#define NOMINMAX
#include <Windows.h>
#include <windowsx.h> // for GET_X_LPARAM

#include "Core/Log.h"

#include "Input.h"

// TODO : move in cpp
namespace
{
	LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
	{
		switch (msg)
		{
		case WM_LBUTTONDOWN:
			Eugenix::Input::UpdateButtonState(VK_LBUTTON, true);
			break;
		case WM_LBUTTONUP:
			Eugenix::Input::UpdateButtonState(VK_LBUTTON, false);
			break;
		case WM_RBUTTONDOWN:
			Eugenix::Input::UpdateButtonState(VK_RBUTTON, true);
			break;
		case WM_RBUTTONUP:
			Eugenix::Input::UpdateButtonState(VK_RBUTTON, false);
			break;
		case WM_MBUTTONDOWN:
			Eugenix::Input::UpdateButtonState(VK_MBUTTON, true);
			break;
		case WM_MBUTTONUP:
			Eugenix::Input::UpdateButtonState(VK_MBUTTON, false);
			break;

		case WM_MOUSEMOVE:
		{
			int x = GET_X_LPARAM(lparam);
			int y = GET_Y_LPARAM(lparam);
			Eugenix::Input::UpdateMousePosition(static_cast<float>(GET_X_LPARAM(lparam)),
				static_cast<float>(GET_Y_LPARAM(lparam)));

			// Активируем отслеживание ухода курсора
			TRACKMOUSEEVENT tme = {};
			tme.cbSize = sizeof(TRACKMOUSEEVENT);
			tme.dwFlags = TME_LEAVE;
			tme.hwndTrack = hwnd;
			TrackMouseEvent(&tme);

			break;
		}

		case WM_MOUSEWHEEL:
		{
			short delta = GET_WHEEL_DELTA_WPARAM(wparam); // +120 или -120 — шаг колёсика
			Eugenix::Input::OnMouseWheel(static_cast<float>(delta) / WHEEL_DELTA); // передаём шаг как float (+1/-1)
			break;
			break;
		}

		case WM_KEYUP:
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
		case WM_SYSKEYUP:
		{
			const auto key = static_cast<int32_t>(wparam);
			const auto state = HIWORD(lparam) & KF_UP ? false : true;
			//Input::UpdateKeyState(key, state); 
			break;
		}
		case WM_SIZE:
		{
			uint32_t width = static_cast<uint32_t>((short)LOWORD(lparam));
			uint32_t height = static_cast<uint32_t>((short)HIWORD(lparam));
			//Resize(width, height);
			break;
		}

		case WM_CLOSE:
		case WM_DESTROY:
			PostQuitMessage(0);
			break;
		}

		return DefWindowProc(hwnd, msg, wparam, lparam);
	}
}

#define WGL_CONTEXT_DEBUG_BIT_ARB         0x00000001
#define WGL_CONTEXT_MAJOR_VERSION_ARB     0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB     0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB      0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB  0x00000001

namespace Eugenix
{
	struct RuntimeConfig
	{
		uint32_t width = 1920;
		uint32_t height = 1080;
	};

	// TODO: нужно разделить логику для OGL и Vulkan (для которого не нужны танцы с бубнами с контекстом)
	class Runtime
	{
	public:

		void Test()
		{
			MSG msg = {}; 
			while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE) > 0) //remove all mesages from queue 
			{ 
				TranslateMessage(&msg);
				DispatchMessage(&msg); //call our window callback 
			}
		}

		bool Init(const RuntimeConfig& config)
		{
			LPCTSTR window_class = TEXT("windowclass");

			const auto wc = WNDCLASS
			{
				.style = CS_SAVEBITS | CS_DROPSHADOW,
				.lpfnWndProc = wndProc,
				.cbWndExtra = 0,
				.hInstance = GetModuleHandle(0),
				.hCursor = LoadCursor(NULL, IDC_ARROW),
				.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1),
				.lpszClassName = window_class
			};
			RegisterClass(&wc);

			_hwnd = CreateWindowA(
				window_class,
				TEXT("dummyWindow"),
				WS_OVERLAPPEDWINDOW,
				0, 0, config.width, config.height,
				NULL,
				NULL,
				GetModuleHandle(0),
				NULL
			);

			if (!_hwnd)
			{
				Eugenix::LogError("Failed to create window.");
				return false;
			}

			_hdc = GetDC(_hwnd);

			const auto pfd = PIXELFORMATDESCRIPTOR
			{
				.nSize = sizeof(PIXELFORMATDESCRIPTOR),
				.nVersion = 1,
				.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
				.iPixelType = PFD_TYPE_RGBA,
				.cColorBits = 32,
				.cDepthBits =32,
				.iLayerType = PFD_MAIN_PLANE
			};
			int pixelFormat = ChoosePixelFormat(_hdc, &pfd);

			if (pixelFormat == 0)
			{
				Eugenix::LogError("ChoosePixelFormat failed.");
				return false;
			}

			if (!SetPixelFormat(_hdc, pixelFormat, &pfd))
			{
				Eugenix::LogError("SetPixelFormat failed.");
				return false;
			}

			HGLRC glContext = wglCreateContext(_hdc);
			if (!wglMakeCurrent(_hdc, glContext))
			{
				Eugenix::LogError("wglMakeCurrent failed.");
				return false;
			}

			// TODO: change to using & move to cpp
			typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC) (HDC hDC, HGLRC hShareContext, const int* attribList);

			PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB =
				(PFNWGLCREATECONTEXTATTRIBSARBPROC)wglGetProcAddress("wglCreateContextAttribsARB");
			if (wglCreateContextAttribsARB == NULL)
			{
				Eugenix::LogError("Failed to resolve wglCreateContextAttribsARB.");				
				return false;
			}

			ReleaseDC(_hwnd, _hdc);
			// на данном этапе мы можем уничтонить окно, потому что к нему прикреплен
			// устаревший OpenGL контекст.
			DestroyWindow(_hwnd);

			_hwnd = CreateWindowA(
				window_class,
				TEXT("EugenixWindow"),
				WS_OVERLAPPEDWINDOW,
				0, 0, config.width, config.height,
				NULL,
				NULL,
				GetModuleHandle(0),
				NULL
			);

			_hdc = GetDC(_hwnd);
			pixelFormat = ChoosePixelFormat(_hdc, &pfd);

			if (pixelFormat == 0)
			{
				Eugenix::LogError("ChoosePixelFormat failed.");
				return false;
			}

			if (!SetPixelFormat(_hdc, pixelFormat, &pfd))
			{
				Eugenix::LogError("SetPixelFormat failed.");
				return false;
			}

			int attribs[] =
			{
				WGL_CONTEXT_MAJOR_VERSION_ARB, 4,
				WGL_CONTEXT_MINOR_VERSION_ARB, 2,
				WGL_CONTEXT_PROFILE_MASK_ARB,  WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
				#ifdef _DEBUG
				WGL_CONTEXT_FLAGS_ARB, WGL_CONTEXT_DEBUG_BIT_ARB,
				#endif
				0
			};
			glContext = wglCreateContextAttribsARB(_hdc, NULL, attribs);

			if (glContext == NULL)
			{
				Eugenix::LogError("Failed to create OpenGL-context.");
				return false;
			}

			if (!wglMakeCurrent(_hdc, glContext))
			{
				Eugenix::LogError("wglMakeCurrent failed.");
				return false;
			}

			ShowWindow(_hwnd, 0);

			return true;
		}

		void SwapBuffers()
		{
			::SwapBuffers(_hdc);
		}

	private:
		HWND _hwnd;
		HDC _hdc;
	};
}