# Общие панели ImGui

В 60 парах примеров OpenGLSandbox и VulkanSandbox интерфейс строят функции из `Eugenix::Sandbox::UI`.
Каждый экземпляр сэмпла хранит собственные настройки. Начальные значения, подписи, диапазоны и порядок
элементов управления задаются в общем заголовке.

## Как подключить панель

Уроки OGLDev 45 и 46 используют одну структуру `SSAOSettings`. Для урока 46 в списке режимов
дополнительно доступны восстановленная позиция и линейная глубина.

```cpp
#include "SandboxCommon/UI/OGLDev/Lighting.h"

// Поле класса сэмпла в каждом сандбоксе
Sandbox::UI::SSAOSettings _settings;

// OpenGLSandbox
void onDebugUI() override
{
    Sandbox::UI::DrawSSAO(_settings);
}

// VulkanSandbox
Result<> drawGui() override
{
    Sandbox::UI::DrawSSAO(_settings);
    return {};
}
```

Сэмпл читает поля `_settings.radius`, `_settings.bias` и другие параметры при подготовке кадра.
Камера, счётчики, поддерживаемые режимы MSAA и ограничения устройства передаются в панель отдельно.

## Где искать урок

Номера в таблице соответствуют меню обоих сандбоксов.

| Тесты | Заголовок | Содержимое |
| --- | --- | --- |
| 31, 55, 60 | [OGLDev/Camera.h](OGLDev/Camera.h) | Освещение скелетной модели, TweakUI, инерционная камера |
| 32, 40–42, 57–59, 63 | [OGLDev/Geometry.h](OGLDev/Geometry.h) | Силуэты, тесселяция, инстансинг, vertex pulling, сетка, indirect draw |
| 43–45, 49, 53, 67 | [OGLDev/Lighting.h](OGLDev/Lighting.h) | Deferred Shading, световые объёмы и SSAO |
| 47, 48, 54, 56, 73 | [OGLDev/Shadows.h](OGLDev/Shadows.h) | Тени, каскады и проектор |
| 61, 64, 65, 69, 70 | [OGLDev/Materials.h](OGLDev/Materials.h) | Кубические карты, bindless, Френель, glTF и Clearcoat |
| 46, 68, 72 | [OGLDev/PostProcessing.h](OGLDev/PostProcessing.h) | Motion Blur, HDR и Bloom |
| 62, 66 | [OGLDev/Simulation.h](OGLDev/Simulation.h) | Частицы и ткань |
| 14, 15, 17, 19 | [LearnOpenGL/Lights.h](LearnOpenGL/Lights.h) | Редактор источников света и [общий тип Light](../Lighting/Light.h) |
| 16, 20–25, 39, 76 | [LearnOpenGL/Advanced.h](LearnOpenGL/Advanced.h) | Framebuffer, окружение, буферы, шейдеры, инстансинг, MSAA и прозрачность |
| 26–29, 33, 34, 78 | [LearnOpenGL/Lighting.h](LearnOpenGL/Lighting.h) | Освещение, гамма, тени, нормали, параллакс и площадные источники |
| 35, 36, 77 | [LearnOpenGL/Materials.h](LearnOpenGL/Materials.h) | PBR, IBL и Bloom |
| 37, 38, 74, 75, 79 | [LearnOpenGL/Scene.h](LearnOpenGL/Scene.h) | Текст, Breakout, граф сцены, карта высот и скелетная анимация |

## Действия с ресурсами

- `DrawComputeParticles` и `DrawComputeCloth` возвращают запрос сброса. После закрытия окна ImGui сэмпл сбрасывает симуляцию. В Vulkan он сначала вызывает `waitForFrames()`.
- `DrawAntiAliasing` сообщает о необходимости пересоздать цели рендеринга. Каждый API определяет список доступных режимов и обрабатывает запрос своим способом.
- `DrawBreakout` возвращает запрос перезапуска при выборе уровня. Сама логика игры остаётся в сэмпле.
- `DrawLightControls` рисует только элементы редактора. Обрамляющее окно принадлежит базовому классу уроков LearnOpenGL, поэтому Vulkan может добавить в него собственные настройки сцены.

## Проверка без окна

[PanelChecks.cpp](Tests/PanelChecks.cpp) создаёт локальный контекст ImGui без окна и графического устройства.
Тест проверяет клавиши 1–6 в TweakUI, выбор источника света, обработку нулевого направления,
смену доступных режимов MSAA, отсутствие ложных запросов сброса и независимость настроек SSAO.

```powershell
cmake --build Build/Vulkan --config Debug --target PanelChecks
ctest --test-dir Build/Vulkan -C Debug -R SharedImGuiPanels --output-on-failure
```
