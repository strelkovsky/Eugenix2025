# Общие описания сцен

В 24 парах примеров OpenGLSandbox и VulkanSandbox расположение объектов, цвета, параметры
материалов и анимацию задаёт код из `Eugenix::Sandbox::Scenes`. Для вычислений достаточно GLM
и стандартной библиотеки. Меши, текстуры, шейдеры, камеры и состояние проходов остаются в сандбоксах.

| Заголовок | Сэмплы | Что задаёт |
| --- | --- | --- |
| [Object.h](Object.h) | Общие типы | Матрица модели, цвет и тип поверхности. Для кубов применяется масштаб, затем повороты вокруг Z и Y, затем перенос. |
| [Deferred.h](Deferred.h) | OGLDev 35–37 | Четыре объекта, а в 36–37 ещё и движение трёх источников света с расчётом объёмов освещения. |
| [Rooms.h](Rooms.h) | OGLDev 45, 46, 62, 63, 66 и LearnOpenGL PhysBloom | Комнаты SSAO, HDR и Bloom. HDR и Bloom используют разные цвета пола и стен, а также разные размеры ламп. |
| [Shadows.h](Shadows.h) | OGLDev 42, 43, 47, 49, 67 и LearnOpenGL PointShadows, ShadowMapping | Объекты, участвующие в нескольких проходах. У PointShadows маркер лампы рисуется только в цветном проходе. |
| [Lighting.h](Lighting.h) | OGLDev 54, 55 и LearnOpenGL AdvancedLighting, GammaCorrection, AntiAliasing, PBRLighting, PBRIBL | Ориентиры на сетке, пол и лампы, тестовые грани для сглаживания, сетка сфер с разными значениями metallic и roughness. |
| [ColorBlending.h](ColorBlending.h), [LitCubes.h](LitCubes.h) | LearnOpenGL Color Blending, ID 14 | Десять кубов, модель, пол, маркеры точечных источников света и пять полупрозрачных окон. |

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

## Очередь отрисовки в Color Blending

Запустите **14** в любом из двух тест-раннеров. Нажмите **F1**, чтобы освободить курсор.
В панели **Light Control** переключайте **Sort transparent panes**. Удобнее всего смотреть на
перекрывающиеся окна перед камерой. При выключенной сортировке цвет в области перекрытия зависит
от порядка добавления окон. Непрозрачная часть сцены в обоих режимах рисуется первой.

[RenderQueue](../../Engine/Render/RenderQueue.h) хранит данные одного прохода с одной камерой.
В начале кадра вызовите `Begin(eye, expectedCount)`. Очередь очищается, а память массивов используется
повторно. Метод `Submit` копирует [RenderItem](../../Engine/Render/RenderItem.h) с матрицей модели,
цветом и локальными идентификаторами пайплайна, материала и меша. Привязка ресурсов и выполнение
команд остаются в [OpenGL](../../OpenGLSandbox/Tests/LearnOpenGLApp-ColorBlending.h)
и [Vulkan](../../VulkanSandbox/Tests/LearnOpenGLApp-ColorBlending.h).

[RenderSortKey](../../Engine/Render/RenderSortKey.h) задаёт порядок внутри прохода.

- Непрозрачные объекты группируются по пайплайну, материалу и мешу. Внутри группы ближайший объект идёт первым.
- Прозрачные объекты рисуются от дальних к ближним без группировки по материалу. Проверка глубины включена, запись глубины отключена.
- Равные ключи сохраняют порядок добавления. Режим `TransparentOrder::Submission` восстанавливает этот порядок для всех окон.
- Квадрат расстояния вычисляется один раз при добавлении объекта. По умолчанию используется перенос из матрицы модели.
  В этом уроке `Submit(item, origin)` сохраняет исходную точку сортировки на левом крае окна.

`Sorted()` перемещает только ключи и возвращает представление объектов. Обойдите его до следующего
вызова `Begin`, `Submit` или `Sorted`. Один элемент может соответствовать нескольким вызовам рисования,
как у модели с несколькими материалами. Сортировка по точке не гарантирует корректное смешивание
для пересекающихся прозрачных поверхностей.

[RenderQueueChecks.cpp](Tests/RenderQueueChecks.cpp) проверяет оба режима, равные расстояния,
смену камеры и состав сцены. Тест запускается без графического контекста.

```powershell
cmake --build Build/Vulkan --config Debug --target RenderQueueChecks
ctest --test-dir Build/Vulkan -C Debug -R '^SharedRenderQueue$' --output-on-failure
```

## Проверка

[SceneChecks.cpp](Tests/SceneChecks.cpp) проверяет преобразования, материалы, размещение и анимацию
без графического контекста. Из корня репозитория после конфигурации CMake для VulkanSandbox выполните

```powershell
cmake --build Build/Vulkan --config Debug --target SceneChecks
ctest --test-dir Build/Vulkan -C Debug -R '^SharedScenes$' --output-on-failure
```
