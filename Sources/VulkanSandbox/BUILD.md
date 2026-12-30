# Сборка VulkanSandbox

Команды выполняются из корня репозитория в PowerShell. Нужны Visual Studio 2022 с C++23, Windows SDK, CMake 3.24+ и Vulkan SDK с `glslc`. Для тестов горячей перезагрузки нужны Python 3.9+, `spirv-val` и `spirv-cross`. Для диагностики в Debug установи слои валидации Vulkan.

## Первая сборка и запуск

```powershell
cmake -S Sources/VulkanSandbox -B Build/Vulkan -G "Visual Studio 17 2022" -A x64
cmake --build Build/Vulkan --config Release --target VulkanSandbox --parallel 4
.\Build\Vulkan\Release\VulkanSandbox.exe --list
.\Build\Vulkan\Release\VulkanSandbox.exe 3 --frames 10 --no-ui
```

Можно открыть сгенерированное решение в `Build/Vulkan`. Для отладки выбери Debug. CMake использует исходники из `Deps`, загружает GLFW 3.4 и meshoptimizer 1.3, а при отсутствии установленного Assimp загружает версию 5.4.3. Для автономной настройки можно передать пути к уже распакованным исходникам через `FETCHCONTENT_SOURCE_DIR_GLFW`, `FETCHCONTENT_SOURCE_DIR_MESHOPTIMIZER` и `FETCHCONTENT_SOURCE_DIR_ASSIMP`.

При первой настройке CMake выбирает существующий каталог `Bin/x64` или создаёт пустой каталог `assets` внутри дерева сборки. Выбор сохраняется в кэше. Чтобы подключить модели и текстуры позднее, повтори настройку с `-DassetRoot="D:/Path/To/Assets"` и пересобери приложение. [Список ресурсов уроков](Tests/Tutorials/README.md#отдельная-сборка-cmake) и [ресурсы Bistro](Tests/GfxBenchmark/README.md) описаны отдельно.

## Зависимости и шейдеры

[SandboxBuildConfig](CMakeLists.txt) задаёт C++23, подключаемые библиотеки, пути и `GLM_FORCE_DEPTH_ZERO_TO_ONE` для приложения и проверок его заголовков. Тесты общей математики сохраняют обе конфигурации глубины. При выделении кода приложения в отдельную цель подключай к ней `SandboxBuildConfig` через `target_link_libraries`.

Все исходники шейдеров находятся в [Shaders](Shaders). `SANDBOX_SHADER_SOURCE` указывает на этот каталог, `TUTORIAL_SPV` на скомпилированные модули. В CMake результат лежит в `<каталог сборки>/spv`. Цель `VulkanSandbox` собирает все четыре группы автоматически.

| Цель | Входные файлы в Shaders | Выход |
| --- | --- | --- |
| LegacyShaders | TriangleApp, UBO | Подкаталоги TriangleApp и UBO, Vulkan 1.0 |
| TutorialShaders | Стадии из Tutorials и их включения | Модули Vulkan 1.3 |
| DebugDrawShaders | DebugDraw.vert, DebugDraw.frag | Модули Vulkan 1.3 |
| OriginalShaders | Original, SceneInstances, отдельные стадии Tutorials, VectorProduct, GfxBenchmark | Варианты SPIR-V, ShaderEnv.json и Bistro.sources |

Для обычных стадий CMake читает зависимости из файлов `.d`, которые пишет `glslc`. Генератор [CompileShaders.cmake](Tests/Original/CompileShaders.cmake) сравнивает развёрнутые варианты с предыдущей сборкой. Для [горячей перезагрузки](Tests/ShaderReload.h) редактируй файлы в `Sources/VulkanSandbox/Shaders`. Старые копии GLSL в `Bin` могут оставаться для других веток. Результаты сборки и локальные ресурсы в Git не добавляются.

## Проверки перед разделением кода

```powershell
cmake --build Build/Vulkan --config Release --target SandboxHeaderChecks --parallel 3
ctest --test-dir Build/Vulkan -C Release --output-on-failure -R '^(TestRunnerMenu|Originalgl1|Original11|SampleShaderReload|PipelineInspector)$'
```

При включённом `BUILD_TESTING` цель `SandboxHeaderChecks` компилирует каждый выбранный заголовок первым в отдельном файле. Она выявляет зависимости от порядка включений в `Tests/main.cpp`. Цель запускается явно. Для проверки линковки собирай приложение отдельно. Графические тесты запускают окна.

Для сравнения производительности запусти три раза одну и ту же Release-сборку с одинаковыми настройками, каждый раз меняя имя CSV.

```powershell
.\Build\Vulkan\Release\VulkanSandbox.exe 83 --no-ui --frames 240 --warmup 60 --benchmark-csv "$PWD/Build/Vulkan/SunCourt-1.csv"
```

Сравни медианы `cpu_ms`, `gpu_ms` и `frame_ms` за 180 измеренных кадров каждого прогона. Проверь совпадение `draw_calls` и `triangles`. Время повторной сборки без правок измеряй отдельно от первой сборки с компиляцией шейдеров.

## Совместимость с локальным проектом VS2022

В уже существующем `Build/VS2022/VulkanSandbox.vcxproj` используются зависимости из `Deps/native` и выходной каталог `Bin/x64/Shaders/Vulkan/Tutorials`. Сам проект локальный и игнорируется Git. Для нового клона достаточно решения, сгенерированного CMake.

Если восстанавливаешь старый локальный проект, перед импортом `Microsoft.Cpp.targets` подключи [VulkanSandbox.props](VulkanSandbox.props).

```xml
<Import Project="$(SourceRoot)\VulkanSandbox\VulkanSandbox.props"
        Condition="'$(Platform)'=='x64' and Exists('$(SourceRoot)\VulkanSandbox\VulkanSandbox.props')" />
```

Для старой цели `PrepareTutorialShaders` используй условие `Condition="'$(Platform)'=='x64' and '$(SandboxShaders)'==''"`. Тогда при возврате на ветку без файла свойств сохранится прежняя проверка шейдеров. Оставь цель `CompileOriginalShaders` подключённой к общему генератору.
