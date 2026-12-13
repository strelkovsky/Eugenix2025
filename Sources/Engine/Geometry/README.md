# Процедурная геометрия Eugenix

[Primitives.h](Primitives.h) строит треугольные сетки на CPU. Для работы нужны C++23 и GLM. Контекст OpenGL или устройство Vulkan требуются только при загрузке результата в видеопамять.

## Как посмотреть

В [OpenGLSandbox](../../OpenGLSandbox/Tests/48-TweakUIApp.h) и [VulkanSandbox](../../VulkanSandbox/Tests/48-TweakUIApp.h) открой тест **55** (OGLDev 48). Выбери объект в списке Mesh или нажми клавишу верхнего цифрового ряда. Чтобы рассмотреть грани, отключи Auto rotate и измени Rotation.

| Клавиша | Функция | Параметры и ориентация |
| --- | --- | --- |
| 1 | `CreateBox(width, height, depth)` | Полные длины рёбер по X, Y, Z. Центр в начале координат, у каждой грани свои нормаль и UV. |
| 2 | `CreateSphere(segments, rings, radius)` | От трёх долгот и двух интервалов между полюсами. Ось Y. |
| 3 | `CreatePyramid(side, height)` | Квадратное основание в плоскости Y = −side/2, вершина на height выше основания. Эта привязка сохраняет положение пирамиды из урока. |
| 4 | `CreateCapsule(segments, hemisphereRings, radius, cylinderHeight)` | От одного интервала на полусферу. Полная высота равна `cylinderHeight + 2 * radius`. |
| 5 | `CreatePlane(width, depth, columns, rows)` | Сетка в XZ с нормалью +Y. В демо дополнительно наклонена к зрителю. |
| 6 | `CreateSprite(low, high)` | Прямоугольник в XY с нормалью +Z. Границы заданы минимумом и максимумом, UV (0, 0) находится в левом верхнем углу. |

Все функции возвращают `std::expected<MeshData, const char*>`. При неверных размерах, числе сегментов или выходе числа индексов за диапазон `uint32_t` доступно описание ошибки. Пример загрузки в существующий Mesh из OpenGL-урока 48 в методе `onInit()`.

```cpp
#include "Engine/Geometry/Primitives.h"

const auto capsule = Eugenix::Geometry::CreateCapsule(32, 12, 0.72f, 1.55f);
if (!capsule)
    return false;

_meshes[3].Create(capsule->vertices, capsule->indices);
```

В Vulkan ту же сетку можно передать в `create(_meshes[3], capsule->vertices, capsule->indices)` после проверки результата. В обоих случаях описание графических атрибутов и управление GPU-буферами остаются в сандбоксе.

## Формат сетки

- `MeshData::vertices` содержит `position`, единичную `normal`, `uv` и `tangent`. Четвёртая компонента тангенса задаёт знак для вычисления `bitangent = tangent.w * cross(normal, tangent.xyz)`.
- `MeshData::indices` содержит тройки 32-битных индексов. Обход против часовой стрелки при взгляде с внешней стороны. Выбор front face после проекции остаётся за графическим API.
- Если шейдер использует только координаты или координаты с нормалями, методы `Positions()` и `PositionNormals<T>()` возвращают компактные копии вершин. Индексы остаются прежними. Такой вариант используют тесты 20, 35, 36, 44, 45 и 65.
- В старом Eugenix генератор делил радиус пополам. Здесь радиус задаёт расстояние от оси до экватора. При `cylinderHeight == 0` капсула совпадает со сферой с удвоенным числом интервалов полусферы.
- У шва совпадают позиции и нормали, U меняется с 1 на 0. На каждом полюсе есть одна вершина на сектор с U в середине сектора. Это исключает вырожденные треугольники на полюсах. У капсулы V меняется пропорционально пройденному расстоянию вдоль профиля.

## Проверки без GPU

[PrimitivesChecks.cpp](Tests/PrimitivesChecks.cpp) проверяет индексы, использование вершин, ориентацию треугольников, UV, нормали, тангенсы, радиус и граничные параметры. В уже настроенной сборке из корня репозитория выполни

```powershell
cmake --build Build/Vulkan --config Debug --target GeometryChecks
ctest --test-dir Build/Vulkan -C Debug -R "^GeometryPrimitives$" --output-on-failure
```
