# Общие описания сцен

В 23 парах примеров OpenGLSandbox и VulkanSandbox расположение объектов, цвета, параметры
материалов и анимацию задаёт код из `Eugenix::Sandbox::Scenes`. Для вычислений достаточно GLM
и стандартной библиотеки. Меши, текстуры, шейдеры, камеры и состояние проходов остаются в сандбоксах.

| Заголовок | Сэмплы | Что задаёт |
| --- | --- | --- |
| [Object.h](Object.h) | Общие типы | Матрица модели, цвет и тип поверхности. Для кубов применяется масштаб, затем повороты вокруг Z и Y, затем перенос. |
| [Deferred.h](Deferred.h) | OGLDev 35–37 | Четыре объекта, а в 36–37 ещё и движение трёх источников света с расчётом объёмов освещения. |
| [Rooms.h](Rooms.h) | OGLDev 45, 46, 62, 63, 66 и LearnOpenGL PhysBloom | Комнаты SSAO, HDR и Bloom. HDR и Bloom используют разные цвета пола и стен, а также разные размеры ламп. |
| [Shadows.h](Shadows.h) | OGLDev 42, 43, 47, 49, 67 и LearnOpenGL PointShadows, ShadowMapping | Объекты, участвующие в нескольких проходах. У PointShadows маркер лампы рисуется только в цветном проходе. |
| [Lighting.h](Lighting.h) | OGLDev 54, 55 и LearnOpenGL AdvancedLighting, GammaCorrection, AntiAliasing, PBRLighting, PBRIBL | Ориентиры на сетке, пол и лампы, тестовые грани для сглаживания, сетка сфер с разными значениями metallic и roughness. |

## Как использовать

Для статических сцен берите ссылку на готовый массив, например `const auto& room = HDRRoom();`.
Для анимированных сцен создавайте массив один раз на кадр и передавайте его во все проходы.
Время задаётся в секундах, угол в радианах. Для каскадных теней подключите `Shadows.h` и создайте массив объектов.

```cpp
const auto objects = Sandbox::Scenes::CascadedShadowScene(_angle);
```

После привязки программы и геометрии в OpenGL вызывайте
`Tutorial::DrawTintedScene(_sceneProgram, objects, _indexCount);` из
[SceneDrawing.h](../../OpenGLSandbox/Tests/SceneDrawing.h).
В Vulkan после выбора прохода и меша используйте
`EX_TRY(drawTintedScene(_sceneProgram, objects, _indexCount));` из
[RasterLesson.h](../../VulkanSandbox/Tests/Tutorials/RasterLesson.h).
В проходе глубины используйте тот же массив с программой глубины.
Если меняется состояние рендеринга, разделите объекты на группы, как пол и кубы в `ShadowMapping`.

## Проверка

[SceneChecks.cpp](Tests/SceneChecks.cpp) проверяет преобразования, материалы, размещение и анимацию
без графического контекста. Из корня репозитория после конфигурации CMake для VulkanSandbox выполните

```powershell
cmake --build Build/Vulkan --config Debug --target SceneChecks
ctest --test-dir Build/Vulkan -C Debug -R '^SharedScenes$' --output-on-failure
```
