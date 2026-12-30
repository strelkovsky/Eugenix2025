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

## Регистрация и запуск сэмплов

[main.cpp](Tests/main.cpp) обрабатывает запросы списка, сравнение PNG и запуск. [TestRunner](Tests/Runner/TestRunner.cpp) управляет меню, браузером и временем жизни приложения. Параметры одного запуска хранятся в экземпляре раннера. [CommandLine.cpp](Tests/Runner/CommandLine.cpp) разбирает общие аргументы, [ViewerArguments.cpp](Tests/Runner/ViewerArguments.cpp) отвечает за параметры сцены и проверяет их совместимость.

[Registry.cpp](Tests/Runner/Registry.cpp) собирает каталог в порядке меню. Каждая группа возвращает представление массива со статическим временем жизни. После сборки каталога его элементы сохраняют адреса на протяжении всей работы программы. Это важно для выбора в браузере и повторного запуска из консоли.

Чтобы добавить сэмпл в существующую группу, подключи его заголовок в соответствующем [файле группы](Tests/Runner/Groups) и добавь запись в массив. Например, в [LearnOpenGL.cpp](Tests/Runner/Groups/LearnOpenGL.cpp) для compute-шейдера задан размер рабочей группы.

```cpp
sample<LearnOpenGLComputeImageApp>("76", "LearnOpenGL - compute image",
    Browser::LearnOpenGL, Topic::Compute, "Compute image", {8, 8}),
```

[RegisterSample.h](Tests/Runner/RegisterSample.h) выбирает способ создания по базовому классу. Для дополнительных настроек передай собственную фабрику вторым параметром шаблона, как в [GltfViewer.cpp](Tests/Runner/Groups/GltfViewer.cpp). GPU Inspector вызывает те же фабрики с настройками по умолчанию.

Для новой группы добавь файл в `Tests/Runner/Groups`, объяви функцию в [Registry.h](Tests/Runner/Registry.h) и укажи её место в `samples()`. CMake и локальный проект VS2022 включают исходники по маске. После добавления файла в открытый проект Visual Studio может потребоваться перезагрузка проекта. При переносе урока из OpenGL сохрани номер и порядок в меню.

## Жизненный цикл приложения

[SandboxApp](App/SandboxApp.h) задаёт порядок инициализации и завершения приложения. [VulkanSampleApp](Tests/VulkanSampleApp.h) управляет кадрами в работе. Для нового урока используй существующие виртуальные методы подготовки ресурсов, записи кадра и освобождения ресурсов.

| Где менять код | Ответственность |
| --- | --- |
| [SandboxApp.cpp](App/SandboxApp.cpp) | Запуск, обработка событий, основной цикл, завершение приложения |
| [Context.cpp](Render/Vulkan/Context.cpp) | Выбор GPU и очередей, расширения, создание экземпляра, поверхности и логического устройства, диагностика потери устройства |
| [FrameSubmission.cpp](Render/Vulkan/FrameSubmission.cpp) | Командные буферы, синхронизация, загрузки, отправка команд и показ изображения |
| [Presentation.cpp](Render/Vulkan/Presentation.cpp) | Создание и замена swapchain, ожидание восстановления окна, подключение зависимых ресурсов |
| [Swapchain.cpp](Render/Vulkan/Swapchain.cpp) | Выбор параметров поверхности, создание и освобождение представлений, показ изображения |
| [VulkanSampleApp.cpp](Tests/Runtime/VulkanSampleApp.cpp) | Цикл кадра, вызовы сэмпла и сбор результатов |
| [SampleTools.cpp](Tests/Runtime/SampleTools.cpp) | Настройка инструментов, ImGui, инспекторы, перезагрузка шейдеров, запись и воспроизведение камеры |
| [LegacySampleApp.cpp](Tests/Runtime/LegacySampleApp.cpp) | Подготовка старых примеров, запись команд сэмпла и ImGui, замена графического пайплайна |
| [RenderPass.cpp](Render/Vulkan/RenderPass.cpp) | Управление проходами и framebuffer, проверка вложений и переходы изображений |

Каждый экземпляр приложения владеет своим [Runtime](Tests/Runtime/SampleRuntime.h). Заголовок с реализациями инспекторов, захвата и записи замеров нужен только двум файлам в `Tests/Runtime`. Сэмплам доступны защищённые методы и данные базового класса. Шаблон загрузки геометрии и часто вызываемые обёртки команд остались в заголовках.

Чтобы добавить параметр командной строки, используй структуры [захвата](Render/Capture/Options.h), [бенчмарка](Tests/Benchmark/Options.h) или [выбора ресурса](Tests/ResourceSelection.h). Реализации инструментов подключай в коде, который применяет параметры.

При сбое после начала `onInit()` очистка должна корректно работать и с частично созданными ресурсами. [RuntimeInitFailure](Tests/Runtime/InitFailure.cmake) проверяет возврат в консоль и повторный запуск после двух видов отказа. Обычное переключение сэмплов проверяет `TestRunnerMenu`.

## Статус операции и возвращаемые значения

В [Result.h](Render/Vulkan/Result.h) определены два варианта возврата ошибки без исключений. Если при успехе функция только завершает операцию, используй `Status`. Для результата с полезным значением укажи тип явно, например `Result<FrameContext>` или `Result<VkPipeline>`. В обоих случаях ошибка содержит категорию, сообщение и при наличии исходный `VkResult`.

```cpp
Status record(FrameSubmission& submission)
{
    FrameContext frame;
    EX_ASSIGN(frame, submission.begin());
    EX_TRY(submission.recordUploads());
    // Record draw commands into frame.commands.
    return submission.end();
}
```

## Контекст устройства Vulkan

[SandboxApp](App/SandboxApp.h) создаёт один [VulkanDeviceContext](Render/Vulkan/Context.h) на запуск сэмпла. Контекст владеет экземпляром Vulkan, отладочным обработчиком, поверхностью и логическим устройством. Он выбирает адаптер и очереди, согласует возможности и подключает диагностику. Окно, swapchain и кеш пайплайнов остаются у приложения.

В конструкторе сэмпла задай требования через `_config.vulkan`. В `onInit()`, при отрисовке и в `onCleanup()` используй доступное только для чтения представление [VulkanDeviceInfo](Render/Vulkan/DeviceInfo.h) через `_vk`. Например, при запросе опциональной анизотропии проверь её после выбора устройства.

```cpp
// Sample constructor
_config.vulkan.optionalSamplerAnisotropy = true;

// Resource preparation
const float limit = _vk.enabled.enableSamplerAnisotropy
    ? _vk.properties.limits.maxSamplerAnisotropy : 1.f;
```

- `_vk.device`, `_vk.physicalDevice`, `_vk.graphicsQueue` и `_vk.presentQueue` действуют до завершения очистки сэмпла.
- `_vk.properties`, `_vk.memory` и `_vk.queues` содержат сохранённые свойства адаптера. Для проверки поддержки compute на графической очереди вызывай `_vk.graphicsSupportsCompute()`. Параметры поверхности при изменении окна и текущий бюджет памяти запрашиваются отдельно.
- `_vk.extensions` содержит список расширений адаптера. `_vk.extensionEnabled(name)` проверяет имя расширения в успешном вызове `vkCreateDevice`. Для возможности, которая могла войти в ядро Vulkan, проверяй соответствующий флаг в `_vk.enabled`.

Если создание устройства завершилось ошибкой, контекст освобождает частично созданные объекты. При штатном завершении приложение вызывает `waitForShutdown`, освобождает ресурсы сэмпла, кеш и swapchain, затем уничтожает контекст и закрывает окно. Тест [DeviceContext](Tests/DeviceContextChecks.cpp) проверяет отказ при выборе GPU, опциональные возможности и повторное использование контекста.

## Владение ресурсами Vulkan

Для создания ресурса в сэмпле передай `_vk`. Перегрузки с `VulkanDeviceInfo` используют версию API, запрошенную для этого запуска. Начиная с Vulkan 1.1 они запрашивают требования к отдельному выделению памяти. Перегрузки с `VkDevice` и таблицей типов памяти сохраняют базовый путь Vulkan 1.0.

```cpp
// Members of the sample
std::optional<Buffer> vertices;
std::optional<Texture> color;

// During preparation
EX_TRY(vertices.emplace().init(_vk, bytes,
    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
    nullptr, BufferMemory::DeviceLocal));
EX_TRY(queueGeometry(*vertices, data));
EX_TRY(color.emplace().init(_vk, extent, hdr));
```

| Класс | За что отвечает |
| --- | --- |
| [DeviceAllocation](Render/Vulkan/DeviceMemory.h) | Выбор типа памяти, выделение и освобождение одного блока, учёт в Memory Tracker и проверка диапазона привязки |
| [Buffer](Render/Vulkan/Buffer.h) | Буфер, постоянное отображение доступной CPU памяти и копирование |
| [Image](Render/Vulkan/Image.h) | Создание и привязка изображения либо заимствование изображения swapchain |
| [Texture](Render/Vulkan/Texture.h) | Представления изображения, включая уровни mip и грани кубической карты, загрузка, layout и барьеры |
| [SamplerCache](Render/Vulkan/Sampler.h) | Переиспользование сэмплеров в пределах одного устройства и освобождение при завершении работы |
| [UploadBatch](Render/Vulkan/UploadBatch.h) | Хранение промежуточных буферов загрузки до завершения отправленного кадра |

`allocationBytes()` возвращает размер памяти, которой владеет ресурс. `bindingBytes()` показывает требования конкретного буфера или изображения. При совместном использовании памяти блока несколько ресурсов могут иметь ненулевой размер привязки и нулевой размер собственной памяти. Для учёта VRAM используй данные Memory Tracker.

Уничтожай ресурсы после завершения команд, которые их используют, и до уничтожения устройства. Например, в методе очистки сэмпла вызови `color.reset()` и `vertices.reset()`. Деструкторы освобождают принадлежащие объектам ресурсы без ожидания GPU. Пулы [буферов](Render/Vulkan/TransientBufferPool.h) и [изображений](Render/Vulkan/TransientImagePool.h) сначала уничтожают связанные ресурсы, затем общие блоки памяти. Представление и изображение, переданные в `attachSwapchainImage`, освобождает swapchain.

Тест [VulkanResources](Tests/VulkanResourceChecks.cpp) проверяет повторную инициализацию после отказа, привязку к общей памяти, освобождение ресурсов и восстановление пула после ошибки в плане.

## Текстуры и сэмплеры

[SamplerCache](Render/Vulkan/Sampler.h) принадлежит `VulkanSampleApp` и работает с одним логическим устройством. Он сохраняется при изменении размера окна. Сэмплы, инспектор и таблицы дескрипторов получают заимствованные `VkSampler`. Освобождать их вручную нельзя. После завершения работы GPU приложение отключает ImGui, освобождает дескрипторы и затем очищает кеш.

```cpp
auto desc = SamplerDesc::linear(true, 4.f);
desc.minLod = 0.f;
desc.maxLod = 3.f;

VkSampler sampler{};
EX_ASSIGN(sampler, _samplerCache.get(desc));
VkDescriptorImageInfo image{};
EX_ASSIGN(image, texture.descriptor(sampler));
```

`get()` ограничивает анизотропию доступным диапазоном до поиска в кеше. Когда функция отключена на устройстве, все запросы дают 1×. При одинаковых остальных параметрах они используют один объект. Фильтр, способ выбора mip, адресация по трём осям, диапазон LOD и сравнение глубины входят в ключ. Некорректный диапазон LOD и нечисловые параметры отклоняются до вызова Vulkan.

[TextureSamplers](Render/Vulkan/Sampler.cpp) готовит семь слотов для уроков и Bistro. Для записи обычных наборов используются готовые `VkSampler`, а [DescriptorHeaps](Render/Vulkan/DescriptorHeaps.h) получает те же параметры создания в том же порядке. Вызов отрисовки выбирает заранее подготовленный сэмплер без поиска в кеше. Для карт глубины D32 используется ближайшая выборка либо сравнение с белой границей. Для панорамы повторение включено только по U. Флаг `nearest` имеет приоритет над панорамой и настройками материала.

[TextureTable](Render/Vulkan/TextureTable.h) запрашивает пары Repeat и Clamp для уровней анизотропии от 1× до 16× в пределах возможностей устройства. При переключении в glTF Viewer меняется индекс готовой пары. Наборы дескрипторов, используемые предыдущими кадрами, остаются неизменными.

[Texture](Render/Vulkan/Texture.h) владеет созданными представлениями. Для swapchain она только заимствует изображение и представление. `view()` возвращает основное представление, `view(mip)` выбирает подготовленный уровень для storage image, `faceView(face)` выбирает грань кубической карты. Если представления нет, возвращается нулевой дескриптор. `descriptor()` проверяет наличие представления и использует текущий layout. Переходы по-прежнему выполняет код прохода или Render Graph.

[SamplerChecks](Tests/SamplerChecks.cpp) проверяет переиспользование, границы LOD, выбор фильтра и работу с анизотропией и без неё. [VulkanResourceChecks](Tests/VulkanResourceChecks.cpp) проверяет представления mip-уровней, граней и отсоединение заимствованного изображения.

## Запись и отправка кадра

[FrameSubmission](Render/Vulkan/FrameSubmission.h) управляет одним графическим пулом команд, первичными командными буферами, семафорами, fence и загрузками. [VulkanSampleApp](Tests/Runtime/VulkanSampleApp.cpp) выбирает очередной слот, передаёт результаты завершённого кадра инструментам и вызывает запись сэмпла. Этот же порядок используют [старые примеры](Tests/Runtime/LegacySampleApp.cpp) и [уроки](Tests/Tutorials/Frame.inl).

[FrameContext](Render/Vulkan/FrameContext.h) действует во время вызова `recordFrame`. У него три поля.

| Поле | Применение |
| --- | --- |
| `commands` | Записывай команды в уже открытый первичный командный буфер |
| `slot` | Выбирай ресурсы кадра в работе, например буфер констант или пул дескрипторов |
| `imageIndex` | Выбирай изображение swapchain, его представление и соответствующий framebuffer |

При двух кадрах в работе и трёх изображениях swapchain слот 0 может отрисовывать изображение 2. Семафор получения изображения и fence принадлежат слоту. Семафор завершения рендеринга принадлежит изображению, поскольку очередь показа может продолжить работу после сигнала fence графической очереди.

1. `waitForSlot` ждёт предыдущую отправку этого слота и освобождает её промежуточные буферы. Приложение читает результаты GPU до повторной записи.
2. `acquire` получает изображение. Если swapchain устарел, приложение пересоздаёт его и повторяет тот же слот. При `Suboptimal` полученное изображение проходит обычную отправку и показ до пересоздания.
3. `begin` возвращает контекст записи. После `recordUploads` новые запросы загрузки попадут в следующий кадр. Приложение записывает сэмпл и захват, затем вызывает `end`.
4. `submit` сбрасывает fence непосредственно перед отправкой. Только успешная отправка ставит слот на ожидание. При включённой `synchronization2` используется `vkQueueSubmit2`, в остальных случаях `vkQueueSubmit`.
5. `present` ставит изображение в очередь показа. При изменении размера окна приложение ждёт завершения работы устройства, отключает старый swapchain и подключает новый. Пул команд и ресурсы слотов сохраняются.

Вызов `waitForFrames()` из сэмпла допустим во время записи для изменения общих ресурсов, например при замене пайплайна. Он ждёт только отправленные команды. Перед уничтожением ресурсов показа требуется также дождаться очереди показа.

[FrameSubmissionChecks](Tests/FrameSubmissionChecks.cpp) проверяет оба способа отправки с одним и двумя слотами, порядок вызовов, повторное подключение swapchain и содержимое буфера после двух последовательных загрузок.

## Жизненный цикл swapchain

[Presentation](Render/Vulkan/Presentation.h) принадлежит `SandboxApp`. Первый swapchain доступен до вызова `initializeResources()`. Сэмпл читает его параметры через константную ссылку `_swapchain`. [Swapchain](Render/Vulkan/Swapchain.cpp) владеет дескриптором и представлениями изображений. Сами изображения предоставляет Vulkan.

Перед обновлением сцены `prepare()` проверяет окно и отложенные запросы. Изменения размера, `OutOfDate` и `Suboptimal` могут прийти в одном кадре. Для них достаточно одной замены. В режиме автоматического захвата запрос замены завершает тест с ошибкой, чтобы все кадры серии имели одинаковый размер.

При замене выполняются следующие шаги.

1. `Presentation` ждёт завершения работы устройства, включая очередь показа. `detachPresentation()` отключает инспекторы, ImGui, ресурсы сэмпла и семафоры показа до уничтожения старых представлений.
2. Если окно свёрнуто или размер framebuffer равен нулю, приложение ждёт событий до восстановления или закрытия. Оно пропускает обновление сцены и запись команд. Время ожидания исключается из следующего `deltaTime`.
3. `Swapchain::replace()` заново запрашивает параметры поверхности и передаёт предыдущий дескриптор в `oldSwapchain`. После вызова `vkCreateSwapchainKHR` предыдущий swapchain выбывает из использования даже при ошибке. Если поверхность успела измениться, приложение обрабатывает события и повторяет попытку.
4. `attachPresentation()` подключает семафоры для нового набора изображений и вызывает `createPresentation(formatChanged)`. При первом подключении и смене формата флаг равен `true`. Старые примеры сохраняют совместимый render pass и пайплайн при обычном изменении размера. Уроки обновляют `screen` и вызывают `resize()`.

В `releasePresentation()` освобождай то, что зависит от конкретных представлений swapchain. Этот метод вызывается и при частично выполненном подключении. Постоянные ресурсы сэмпла освобождай в `releaseResources()`.

[PresentationChecks](Tests/PresentationChecks.cpp) проверяет замену по нескольким событиям, повторное подключение после ошибки, ограничения захвата и порядок освобождения ресурсов. В Windows тест также сворачивает, восстанавливает и закрывает окно во время ожидания.

## Проходы и цели рендеринга

[SwapchainPass](Render/Vulkan/RenderPass.h) обслуживает старые примеры и браузер. Для обычного прохода он создаёт `VkRenderPass` и по одному framebuffer на представление swapchain. `detach()` освобождает framebuffer до замены представлений. При сохранении формата следующий `attach()` использует прежний проход. `reset()` освобождает и сам проход. Завершения работы GPU перед отключением дожидается `Presentation`.

В режиме dynamic rendering класс заимствует изображение на время записи, выполняет явные переходы в режим цветового вложения и показа. Для этого достаточно обычных барьеров Vulkan. В обоих режимах `LegacySampleApp` задаёт цвет очистки через `clearColor()`, вызывает `recordDraws()` и рисует ImGui внутри одного прохода.

[RenderTargets](Render/Vulkan/RenderPass.h) описывает вложения одного динамического прохода. Текстуры и массив указателей принадлежат вызывающему коду. Массив должен оставаться доступным до возврата из `beginRendering()`, а сами ресурсы должны жить до завершения команд на GPU.

| Параметр | Поведение |
| --- | --- |
| `colors`, `depth` | Размер задаёт первое цветовое вложение либо глубина. Все вложения должны покрывать эту область и иметь одинаковое число выборок. Для прохода только с глубиной используются все её слои. |
| `clear`, `load`, `preserveDepth` | Одно цветовое вложение очищается заданным цветом, несколько очищаются нулями. `load` сохраняет цвет и глубину, `preserveDepth` позволяет сохранить только глубину. |
| `resolve` | Результат MSAA из первого цветового вложения записывается в одно обычное изображение того же формата. |
| `face`, `singleFace` | Для кубической карты выбирается представление грани. При `singleFace` барьер охватывает только эту грань. После записи всех граней вызывающий код завершает переходы всей карты. |

[Реализация прохода](Render/Vulkan/RenderPass.cpp) проверяет вложения до записи команд и возвращает форматы и число выборок для пайплайна. В режиме `Immediate` переходы выполняются по отдельности. `Batched` объединяет совместимые переходы входных текстур и вложений. При `Prepared` переходами управляет Render Graph. В этом режиме проверяются ожидаемые layouts, повторные барьеры исключены.

В уроках используй `EX_TRY(start())` или `EX_TRY(begin({color}, depth))` и соответствующий `end()`. [Renderer](Tests/Tutorials/Renderer.h) ведёт счётчики и передаёт информацию инспекторам. В уроках ImGui загружает содержимое экрана в отдельном проходе перед показом.

[RenderPassChecks](Tests/RenderPassChecks.cpp) записывает и отправляет команды на GPU для Vulkan 1.0 и 1.3. Проверяются повторное подключение swapchain, ошибочные вызовы, несколько цветовых вложений, глубина и трафарет, отдельная грань кубической карты, загрузка после подготовки графом и resolve при поддержке MSAA 4×. Тест сверяет количество барьеров и читает пиксель с GPU после повторной загрузки цвета.

## Пайплайны и перезагрузка шейдеров

[PipelineLibrary](Render/Vulkan/Pipeline.h) хранит графические и вычислительные пайплайны одного сэмпла. [PipelineCache](Render/Vulkan/PipelineCache.h) обслуживает кеш драйвера, статистику создания и каталог инспектора. Оба семейства сэмплов используют [общую сборку](Render/Vulkan/Pipeline.cpp). [ShaderModule](Render/Vulkan/ShaderModule.h) освобождает временный модуль после создания пайплайна или при выходе по ошибке.

- Для графики ключ включает `Pipelines::Program` с именами стадий, состояниями, форматами, раскладкой вершин и параметрами специализации. Для compute укажи имя стадии.
- В обоих случаях `Pipelines::Target` учитывает layout, render pass, дополнительную раскладку текстур и отображение descriptor heap. Эти данные должны жить до освобождения пайплайна. Перед удалением таблицы лучевых запросов Bistro вызывает `discardCompute()`.
- Старые примеры описывают входные данные через `createVertexPipeline<Vertex>()`. Метод `bindSamplePipeline()` читает актуальный дескриптор из стабильного слота библиотеки. После `clear()` ссылки на слоты недействительны.

[ShaderReload](Tests/ShaderReload.h) отслеживает исходники и запускает компилятор. Библиотека получает пути к SPIR-V через `ShaderSource`. Она собирает все затронутые пайплайны отдельно и ждёт завершения отправленных кадров перед заменой. При ошибке удаляются только кандидаты. После успешной замены сэмпл получает `shadersReloaded()` и может сбросить зависимые данные сцены.

[PipelineLibraryChecks](Tests/PipelineLibraryChecks.cpp) создаёт два пайплайна с одинаковыми шейдерами и разными layout, имитирует ошибку загрузки второй замены и проверяет восстановление, повторную загрузку и очистку каталога.

## Дескрипторы и привязка ресурсов

[DescriptorSets](Render/Vulkan/DescriptorSets.h) владеет одной раскладкой и одним или несколькими пулами. Для каждого типа дескрипторов суммируются размеры всех массивов этого типа в раскладке. Результат умножается на число наборов в одном пуле. Освобождение пула освобождает все его наборы.

| Задача | Как управлять ресурсами |
| --- | --- |
| Постоянный UBO на слот кадра | `UniformBindings` создаёт буферы и наборы при подготовке сэмпла. Методы `buffer(slot)` и `bind(..., slot)` используют один и тот же индекс. Примеры — [UBO](Tests/3.0-UBO.h) и [Texture](Tests/4.0-Texture.h). |
| Привязка для draw или dispatch | `DrawBindings::begin(frame.slot)` вызывается после ожидания fence. Он сбрасывает только пул этого слота и очищает кеш записи. `bind()` сообщает о попадании в кеш и фактической отправке команды привязки. |
| Массив текстур и необязательный TLAS | [TextureTable](Render/Vulkan/TextureTable.h) выделяет постоянный набор 1 для каждого уровня фильтрации. Переключение фильтра не меняет наборы в работе. |
| Путь с descriptor heaps | [DescriptorHeaps](Render/Vulkan/DescriptorHeaps.h) использует отдельный участок памяти на каждый слот кадра. При недоступности heaps сэмпл может использовать путь с наборами. |

[DescriptorCache](Render/Vulkan/DescriptorCache.h) учитывает дескрипторы буферов и изображений. Динамическое смещение UBO относится к команде привязки. Смена смещения требует новой команды с тем же набором. Состояние привязок графики и compute отслеживается отдельно. Инспекторы получают список ресурсов и при попадании в кеш.

[DescriptorSetChecks](Tests/DescriptorSetChecks.cpp) проверяет исчерпание и независимость пулов, повторное использование слотов, смену смещения и отключение кеша. [DescriptorCacheChecks](Tests/DescriptorCacheChecks.cpp) проверяет ключи и кеширование строк heaps без устройства Vulkan.

## Проверки сборки и реестра

```powershell
cmake --build Build/Vulkan --config Release --target SandboxHeaderChecks VulkanSandbox DeviceContextChecks VulkanResourceChecks FrameSubmissionChecks PresentationChecks RenderPassChecks SamplerChecks PipelineLibraryChecks PipelineCatalogChecks DescriptorSetChecks DescriptorCacheChecks --parallel 3
ctest --test-dir Build/Vulkan -C Release --output-on-failure -R '^(Samplers|RenderPass|DescriptorSets|DescriptorCache|PipelineLibrary|PipelineCatalog|Presentation|LegacyWindow[1-5]|TutorialWindow37|TutorialWindow80|SampleBrowserResize|FrameSubmission|VulkanResources|DeviceContext|RuntimeInitFailure|TestRunnerMenu|SingleFrame5|SingleFrame66|SampleBrowser|GpuInspector|Originalgl1|Original11|GameShadows|SampleShaderReload|PipelineInspector)$'
```

При включённом `BUILD_TESTING` цель `SandboxHeaderChecks` компилирует каждый выбранный заголовок первым в отдельном файле. Она помогает обнаружить скрытые зависимости от порядка подключения заголовков. Цель запускается явно. Для проверки линковки собирай приложение отдельно. Графические тесты запускают окна.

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
