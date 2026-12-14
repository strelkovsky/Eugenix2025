# Камера в OpenGLSandbox и VulkanSandbox

[Scene::Camera](../../Engine/Scene/Camera.h) хранит положение и ориентацию. Углы заданы в градусах. При yaw = −90° и pitch = 0° камера смотрит вдоль −Z, при yaw = 0° вдоль +X. Метод `View()` возвращает правостороннюю матрицу вида. Проекцию, диапазон глубины и направление экранной оси Y выбирает сэмпл.

[FirstPersonController](../../Engine/Scene/FirstPersonController.h) принимает смещения мыши и локальные оси движения. Оба класса зависят только от GLM и стандартной библиотеки. Ввод GLFW обрабатывают адаптеры сандбоксов.

```cpp
Eugenix::Scene::Camera camera({0, 0, 4});
Eugenix::Scene::FirstPersonController controller{.speed = 3.0f, .sensitivity = 0.1f};

controller.Rotate(camera, deltaX, deltaY);
controller.Move(camera, {.forward = 1.0f}, deltaTime);
const auto view = camera.View();
```

Положительный `deltaY` поднимает взгляд. Чувствительность измеряется в градусах на единицу смещения. Контроллер по умолчанию ограничивает pitch диапазоном ±89°, чтобы при движении мышью камера не переворачивалась. `SetAngles()` позволяет задать вертикальный взгляд программно.

| Вариант | Как управлять |
| --- | --- |
| [LessonCamera](LessonCamera.h) | WASD или стрелки, Q вниз и E или пробел вверх по локальной вертикали. Левый Shift ускоряет в четыре раза. Поворот с зажатой правой кнопкой мыши. Для совместимости с первыми примерами начальный yaw без параметров равен 0°. В OpenGL клавиша L по-прежнему выводит положение и направление. |
| LearnOpenGL, тесты 13–19 | WASD и F1 для захвата курсора. Сохранены исходные скорости и чувствительность каждого сандбокса. [MouseLook](CameraInput.h) пропускает первое абсолютное событие после возврата курсора. Vulkan использует приращения ImGui и учитывает захват ввода интерфейсом. |
| [OGLDevController](OGLDevController.h), тесты 30–31 | WASD, Q вверх и E вниз вдоль мировой оси Y. При сбросе отслеживания мыши следующий отсчёт задаёт начало движения. |
| [InertialCamera](InertialCamera.h), тест 60 | OGLDev 55. Ускорение действует вдоль нормализованного направления, при отпускании клавиш скорость затухает. В интерфейсе yaw отсчитывается от −Z вокруг +Y. Начальные 30° соответствуют −120° у `Scene::Camera`. |

## Проверка без окна

[CameraChecks.cpp](Tests/CameraChecks.cpp) сверяет базис с исходными формулами, проверяет матрицу вида, пределы pitch, управление, сброс курсора и инерцию. Для настроенной сборки из корня проекта выполни

```powershell
cmake --build Build/Vulkan --config Debug --target CameraChecks
ctest --test-dir Build/Vulkan -C Debug -R "^CameraControls$" --output-on-failure
```
