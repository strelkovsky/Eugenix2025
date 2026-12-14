# Процедурные изображения и SSAO

Номера тестов совпадают в меню OpenGLSandbox и VulkanSandbox.

| Тесты | Генератор | Результат |
| --- | --- | --- |
| 20 | [ColorCube](Environment.h) | Шесть цветных граней для отражения и преломления. |
| 27 | [GammaFloor](Patterns.h) | Один массив пикселей для двух текстур пола с интерпретацией sRGB и Linear. |
| 33 и 34 | [SurfaceNormals](Patterns.h) | Общие нормали в RGB. В тесте 33 альфа равна 255, в тесте 34 она хранит глубину для Parallax Mapping. |
| 38 | [BreakoutSprite](Patterns.h) | Спрайт 8×8 с затемнённой границей. |
| 40 | [TerrainHeight](Patterns.h) | Одноканальная карта высот R8 для тесселяции. |
| 43–45 | [DeferredChecker](Patterns.h) | Шахматная текстура 64×64 с клеткой 8×8. |
| 49 и 53 | [CreateKernel](SSAO.h) | 32 выборки для OGLDev 45 и 46. Начальное значение генератора равно 45. |
| 61 | [SkyPanorama и SkyCube](Environment.h) | Панорама 1024×512 и построенная из неё кубическая карта с гранями 256×256. |
| 64 | [BindlessTile](Patterns.h) | Четыре узора для демонстрации bindless-текстур. |
| 65 | [FresnelCube](Environment.h) | Кубическая карта с полосами и кольцами для эффекта Френеля. |
| 67 | [CreateKernelAndNoise](SSAO.h) | 64 выборки и текстура поворотов 4×4 для OGLDev 62. |
| 73 | [Projector](Patterns.h) | Проецируемое изображение с сеткой и кольцом. |

## От генерации до загрузки

[ProceduralImage.h](../../Engine/Imaging/ProceduralImage.h) обходит тексели по строкам и возвращает
[ImageData](../../Engine/Imaging/ImageData.h) с плотно упакованными байтами R8 или RGBA8.
Грани кубической карты идут последовательно в порядке +X, −X, +Y, −Y, +Z, −Z.
[NormalMap.h](../../Engine/Imaging/NormalMap.h) вычисляет нормали центральными разностями.
Для бесшовного повторения функция высоты должна быть периодической и принимать координаты за пределами [0, 1].

В OpenGL параметры цвета, фильтрации, адресации и mip-уровней задаются через
[TextureOptions](../../OpenGLSandbox/Tests/TextureUpload.h).
В Vulkan сэмпл передаёт формат и флаг генерации mip-уровней в
[SampleApp::pixels](../../VulkanSandbox/Tests/Tutorials/SampleApp.h) и выбирает режим сэмплера у текстуры.

## Воспроизводимость SSAO

[Sampling.h](../../Engine/Render/Sampling.h) выбирает компоненты в порядке Z, Y, X, затем радиус.
Так сохраняется последовательность исходных примеров на MSVC независимо от порядка вычисления аргументов.
В тесте 67 один генератор с начальным значением 62 сначала заполняет ядро, затем продолжает ту же последовательность для шума.
Ядро хранится в массиве vec4 с шагом 16 байт для uniform-буфера Vulkan.
[OpenGL](../../OpenGLSandbox/Tests/SSAOUpload.h) передаёт компоненты XYZ в массив vec3 после создания программы.

## Проверка

[ImagingChecks.cpp](Tests/ImagingChecks.cpp) проверяет данные на CPU без графического контекста.
В настроенной сборке CMake из корня репозитория можно запустить только эту проверку.

```powershell
cmake --build Build/Vulkan --config Debug --target ImagingChecks
ctest --test-dir Build/Vulkan -C Debug -R ProceduralImagesAndSSAO --output-on-failure
```
