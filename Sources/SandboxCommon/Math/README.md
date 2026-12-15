# Общая математика сэмплов

Номера в таблице соответствуют меню OpenGLSandbox и VulkanSandbox.

| Тесты | Общий код | Что он вычисляет |
| --- | --- | --- |
| 29 и 48 | [Cubemap.h](../../Engine/Math/Cubemap.h) | Шесть матриц для точечных теней в порядке +X, −X, +Y, −Y, +Z, −Z. |
| 61 и 65 | [Cubemap.h](../../Engine/Math/Cubemap.h) и [Panorama.h](Panorama.h) | Направление из центра текселя, долготу и широту. В тесте 61 билинейная выборка замыкается по горизонтали и ограничивается на полюсах. |
| 56 | [ShadowCascades.h](ShadowCascades.h) | Три матрицы каскадов и четвёртую матрицу для сравнения со всей видимой областью. Сохраняет запас по XY и дополнительные 30 единиц по Z для объектов, отбрасывающих тени. |
| 14, 35, 36, 43–45 и 63 | [Bounds.h](../../Engine/Math/Bounds.h) и [Frustum.h](../../Engine/Math/Frustum.h) | Проверку локальной коробки или сферы объекта перед добавлением в [RenderQueue](../Scenes/README.md#этап-10-frustum-culling). |
| 74 и 80 | [Frustum.h](../../Engine/Math/Frustum.h) | Плоскости для отсечения сфер в Scene Graph и восемь углов для DebugDraw. Восстановление углов также используется в тесте 56. |
| 75 | [Heightmap.h](Heightmap.h) | Высоту, нормали по центральным разностям и сетку 97 × 97 с исходным направлением диагоналей. |
| 33, 34, 55 и 75 | [TangentSpace.h](../../Engine/Geometry/TangentSpace.h) | Ортогонализацию тангенса и знак для восстановления битангенса. |

## Глубина и матрицы

Для выбора ближней границы важен диапазон глубины **перед** преобразованием в шейдере. В обоих случаях дальняя граница равна +1.

- `Math::Frustum::NearNO` равен −1. Этот режим нужен для [PerspectiveNO и OrthoNO](../../Engine/Math/Projection.h). В Vulkan-уроках последний вершинный этап переводит глубину в диапазон от 0 до 1.
- `Math::Frustum::NearZO` равен 0. Его использует по умолчанию `DebugDraw::Frustum` для обычной Vulkan-проекции.

```cpp
const auto vp = Math::PerspectiveNO(glm::radians(45.0f), aspect, 0.1f, 90.0f) * camera.View();
const auto planes = Math::Frustum::ExtractPlanes(vp, Math::Frustum::NearNO);
const bool visible = Math::Frustum::SphereVisible(planes, center, radius);
```

Сфера, касающаяся плоскости, остаётся видимой. Если матрица вырождена или углы нельзя восстановить, `WorldCorners` возвращает `std::nullopt`. В этом случае DebugDraw пропускает всю фигуру.

## Соглашения

- В `FaceDirection` индекс грани лежит в диапазоне 0–5, а координаты s и t меняются от −1 до +1. Для целочисленных координат используй `TexelDirection` с положительным размером грани.
- `Panorama::Sample` принимает плотно упакованное изображение RGBA8 с положительными размерами и единичное направление.
- `CalculateTangentBasis` принимает единичную нормаль и две производные позиции по UV. Четвёртая компонента результата задаёт знак в формуле `B = tangent.w * cross(N, tangent.xyz)`.

## Проверки без окна

[Один набор тестов](Tests/MathChecks.cpp) собирается дважды. Вариант `MathChecksZO` определяет `GLM_FORCE_DEPTH_ZERO_TO_ONE`, как VulkanSandbox. Оба варианта должны давать одинаковые результаты для явных проекций NO.

```powershell
cmake -S Sources/VulkanSandbox -B Build/Vulkan
cmake --build Build/Vulkan --config Debug --target MathChecks MathChecksZO
ctest --test-dir Build/Vulkan -C Debug -R "^MathChecks(ZO)?$" --output-on-failure
```
