# Astra

Лёгкий каркас 3D-движка на **C++17 / DirectX 11 / Win32** для старых GPU с Feature Level 11_0. Проект собирается через CMake для Visual Studio 2022/2026 и MinGW-w64. Демо работает без внешних моделей: процедурные куб и плоскость, PBR-текстуры, тени, point lights, Lua и miniaudio уже включены.

## Возможности

- Окно Win32, QPC-таймер, логирование, fixed logic step 60 Hz и variable render step с интерполяцией.
- `ID3D11Device` Feature Level **11_0**, swap chain, resize, при необходимости WARP fallback.
- Forward HDR rendering: один directional light с shadow map и до **4 ближайших point lights на объект**.
- CPU frustum culling по bounding spheres; сортировка по материалу/мешу/набору lights.
- GPU instancing статических мешей. Batch key включает mesh, primitive, material и light set, поэтому объекты с разным освещением не смешиваются ошибочно.
- Упрощённый Cook–Torrance GGX/Smith/Schlick, normal mapping, packed ORM, hemisphere ambient и приближённый hemisphere IBL specular.
- Одна shadow map 1024² (можно 2048²), 4-tap PCF; alpha-masked shadows.
- Два post-прохода: 1/4-resolution 13-tap bloom и composite с ACES Filmic, exposure/saturation/contrast/gamma.
- glTF 2.0 / GLB через `cgltf` и **OBJ / FBX через pinned Assimp v6.0.2**: иерархия узлов, PBR materials, external/embedded PNG/JPG, skins до **64 joints**, GPU skinning, linear/step/cubic-spline animation. OBJ/FBX import отделён от GPU и покрыт portable-тестами.
- Независимые экземпляры сцены с собственными animation time, node worlds и bone palettes; общие Model/GPU resources кэшируются.
- Текстовые materials, weak-cache и `shared_ptr` для textures/shaders/meshes, RAII-учёт current/peak GPU asset memory.
- PNG/JPG с генерацией mipmaps; DDS BC1/BC3/BC5 (также BC2/BC4/BC6H/BC7 для DX10 DDS) с готовой mip chain.
- miniaudio: streaming music, decoded sound effects, 3D listener/position/attenuation и независимый asset-preview channel с Play/Pause/Stop, seek, cursor/duration и volume.
- Lua 5.4 через чистый C API: объектные трансформации, анимация, звук, клавиатура и мышь.
- Pinned **Jolt Physics v5.7.0**: `PhysicsWorld` со static/dynamic box/sphere bodies и generation-based handles плюс Play-only `ScenePhysicsRuntime`. Runtime лениво создаёт world, сохраняет velocities на pause/resume, обрабатывает object/property/transform edits и пишет dynamic transforms обратно в Scene. Physics properties сериализуются в format v3 и disabled by default для legacy objects. Inspector → Physics задаёт Enabled, Static/Dynamic, Box/Sphere, local dimensions, mass/friction/restitution/damping и sleeping; изменения применяются на следующем fixed step.
- Тёмный Unity-like editor на **Dear ImGui 1.92.9b docking**: Toolbar, Hierarchy, Scene/Game tabs, Inspector, **Asset Browser** и отдельная видимая **Preview** в одном OS-окне.
- Scene render в offscreen texture/SRV; Play/Stop приостанавливает Lua, animation, Jolt physics и effects, но не rendering/UI. Inspector редактирует transforms, materials, lights, cameras, skybox и audio.
- Create Cube/Plane/Model, drag-and-drop placement, Duplicate/Delete, instant и animated fly-to focus по mesh bounds, versioned `.astscene` Save/Open/New с atomic save.
- On-scene **Translate/Rotate gizmo** для выбранного object: world X/Y/Z arrows двигают позицию, кольца вращают quaternion вокруг pivot; Toolbar переключает режимы, drag блокирует camera navigation и ordinary picking, изменения попадают в scene Dirty/Save.
- Asset Browser рекурсивно показывает project files с type icons и real image thumbnails; один клик открывает model/image/audio/Astra `.material` в общей Preview: models рендерятся с correct aspect ratio и animation player, materials — на процедурной UV-сфере с теми же lighting/orbit/zoom, images отображаются без обрезки, audio имеет Play/Pause/Stop, seek и volume. Wavefront `.mtl` остаётся OBJ dependency и не ошибочно читается как Astra material.
- Простой docked **Script Editor** для `.lua`: double-click asset или Inspector → Edit Script, динамический multiline text, Open/Save/Reload, dirty protection и atomic save. Save не выполняет код; Reload Scene Script явно reset-ит Lua state после сохранения.
- Procedural или equirectangular image **skybox** с intensity/rotation и отдельный game present pass; PBR lighting остаётся forward Cook–Torrance + hemisphere ambient.
- **Build Game** создаёт folder-based runnable export: `Game.exe`, `scene.astscene`, `game.launch`, assets/scripts/shaders и доступные runtime DLL. Exported exe запускается без editor UI.
- Post-build PE import scanner deploying non-system MinGW runtime DLLs рядом с `astra.exe`, включая transitive dependencies.

## Структура

```text
src/
  core/        Math, Timer, Input, Window, Log, FileSystem
  editor/      Docking UI, camera controller, GizmoMath, Asset Catalog, previews and GameExporter
  graphics/    Device, Mesh, Texture, Shader, ResourceManager, Renderer
  scene/       Camera, Frustum, Material, Model/OBJ/FBX/glTF, ProceduralSphere,
               Animation, Scene, SceneData/SceneSerializer/SceneRuntime
  audio/       miniaudio wrapper
  physics/     Jolt world/body wrapper and Play-only scene synchronization
  scripting/   Lua C API binding
  main.cpp     Демо-сцена и fixed/variable loop
assets/
  shaders/     Common.hlsli, Pbr.hlsl, Shadow.hlsl, Post.hlsl, Skybox.hlsl
  materials/   cube.material, plane.material
  textures/    Локальные демо-PNG
  audio/       Локальные демо-WAV
scripts/       demo.lua
tests/         Math/frustum, animation, input, audio transport, filesystem, OBJ/FBX
               import, camera, gizmo math, procedural sphere, asset catalog, script document,
               scene runtime/serialization, Jolt world/scene physics and export tests
cmake/         PE import inventory and runtime-DLL deployment
third_party/   cgltf, stb_image, miniaudio, Dear ImGui, Assimp/Jolt licenses
```

## Сборка — Visual Studio 2026 18.6.0

Требуются **Desktop development with C++**, Windows 10/11 SDK и **CMake 4.2+**. В VS 18.6 platform toolset — `v145`, а компилятор по умолчанию — MSVC Build Tools 14.51 (`cl` 19.51). Проект по-прежнему собирается именно как **C++17**, без перехода на C++23.

Готовый preset задаёт генератор `Visual Studio 18 2026`, архитектуру `x64`, toolset `v145,host=x64` и включает portable-тесты:

```powershell
cmake --preset vs2026-x64
cmake --build --preset vs2026-release
ctest --preset vs2026-release
.\build\vs2026-x64\Release\astra.exe
```

Этот preset соответствует прямому configure:

```powershell
cmake -S . -B build-vs2026 -G "Visual Studio 18 2026" -A x64 -T "v145,host=x64" -DASTRA_BUILD_TESTS=ON
cmake --build build-vs2026 --config Release
```

Если установлено несколько экземпляров VS 2026, добавьте к configure `-DCMAKE_GENERATOR_INSTANCE="C:\путь\к\Visual Studio"`. При смене генератора используйте новый build-каталог: каталог от VS 2022, MinGW или Ninja переиспользовать нельзя. Версию MSVC 14.51 дополнительно через `-T version=...` фиксировать не нужно — на VS 18.6 она выбрана по умолчанию.

## Сборка — Visual Studio 2022

Требуются **Desktop development with C++**, Windows 10/11 SDK и CMake 3.20+.

```powershell
cmake -S . -B build-vs2022 -G "Visual Studio 17 2022" -A x64
cmake --build build-vs2022 --config Release
.\build-vs2022\Release\astra.exe
```

Для обеих версий Visual Studio первый configure скачивает исходники **Lua 5.4.7**, pinned **Assimp v6.0.2** и pinned **Jolt Physics v5.7.0** (`cf16769bb0ede9c45d57d06068ff0689e9702f5c`, SHA-256 проверяется) через `FetchContent`; cgltf/stb/miniaudio лежат в `third_party`. Dear ImGui также vendored в `third_party/imgui` с лицензией — это явное исключение для pinned full sources, а не общее правило для новых зависимостей. CMake копирует `assets/` и `scripts/` рядом с executable. HLSL компилируется при запуске через `D3DCompileFromFile` (`vs_5_0`/`ps_5_0`), поэтому отдельный `fxc` для сборки не нужен. Нужен системный `d3dcompiler_47.dll` (обычно уже есть в поддерживаемой Windows). На другом ПК при отсутствии runtime DLL установите актуальный **x64 Microsoft Visual C++ Redistributable**.

## Сборка — MinGW-w64 / Ninja (MSYS2 UCRT64)

Нужен именно **MinGW-w64** с DirectX headers и matching import libraries. В standalone/legacy `C:\MinGW` файлов `d3d11.h`, `d3dcompiler.h` или библиотек `libd3d11.a`/`libd3dcompiler_47.a` может не быть — это причина ошибки `fatal error: d3d11.h: No such file or directory`. Не подключайте к GCC заголовки и `.lib` из MSVC Windows SDK: используйте родные MinGW-w64 файлы.

Установите [MSYS2](https://www.msys2.org/), откройте терминал **MSYS2 UCRT64** (не `MSYS` и не `C:\MinGW`) и выполните:

```bash
pacman -S --needed git mingw-w64-ucrt-x86_64-toolchain mingw-w64-ucrt-x86_64-headers mingw-w64-ucrt-x86_64-crt mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
```

Пакет `mingw-w64-ucrt-x86_64-headers` содержит `d3d11.h`, `d3dcompiler.h` и `dxgi.h`; `mingw-w64-ucrt-x86_64-crt` содержит необходимые import libraries. Проверить установку можно так:

```bash
ls /ucrt64/include/d3d11.h /ucrt64/include/d3dcompiler.h /ucrt64/include/dxgi.h
ls /ucrt64/lib/libd3d11.a /ucrt64/lib/libd3dcompiler_47.a
```

Из корня проекта в **том же UCRT64-терминале** соберите проект в новом каталоге. Явные пути к компиляторам исключают случайный выбор старого `C:\MinGW\bin\c++.exe` из `PATH`:

```bash
cmake -S . -B build-ucrt64 -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=/ucrt64/bin/g++.exe
cmake --build build-ucrt64 -j2
./build-ucrt64/astra.exe
```

Старый `build-mingw` содержит закэшированный прежний компилятор; не переиспользуйте его после смены toolchain. CMake до компиляции проверяет наличие DirectX headers и возможность link с `d3d11`, `dxgi`, `d3dcompiler_47`, `dxguid`, `winmm`, поэтому неполный toolchain останавливается с понятным сообщением на configure. Include используется как `<windows.h>` в нижнем регистре, чтобы Linux-hosted cross-compilation также работал.

### Прямой запуск без UCRT64-терминала

После link CMake запускает `cmake/DeployRuntimeDependencies.cmake`. Скрипт вызывает `objdump -p` (или `llvm-objdump`) для `astra.exe`, перечисляет **все** PE imports, не копирует Windows/API-set system libraries и ищет остальные DLL в каталогах выбранных C/C++ compilers и `CMAKE_*_IMPLICIT_LINK_DIRECTORIES`. Найденные runtime DLL копируются рядом с exe; затем их собственные imports сканируются рекурсивно. Поэтому `libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll` и другие discovered dependencies не задаются захардкоженным списком из двух файлов.

Результат пишется в `runtime-dependencies.txt` рядом с `astra.exe`. Если required DLL не найдена, build выводит явный warning и помечает report как `INCOMPLETE`; такой exe нельзя считать проверенным для standalone-запуска. Для нестандартного toolchain дополнительные каталоги задаются при configure через `-DASTRA_RUNTIME_SEARCH_PATHS="C:/path/to/runtime;C:/another"` (CMake list). Отключить сканер можно `-DASTRA_DEPLOY_RUNTIME_DLLS=OFF`, но тогда deployment остаётся на пользователе.

Запускайте **`build-ucrt64/astra.exe` из его output directory** (или скопируйте весь output directory целиком): рядом должны находиться `assets/`, `scripts/`, `runtime-dependencies.txt` и все deployed DLL. Двойной клик по exe не должен требовать добавления `/ucrt64/bin` в `PATH`. Это deployment mechanism, а не утверждение о статической линковке; фактический standalone-запуск ещё нужно проверить на вашей Windows-машине. Для MSVC используется соответствующий Microsoft Visual C++ Redistributable, а не MinGW DLL copier.

## Запуск демо

```text
astra.exe [--model model.obj|model.fbx|model.gltf|model.glb] [--shadow 1024] [--warp] [--no-audio]
astra.exe --game scene.astscene [--warp] [--no-audio]
```

- `--model <file.obj|file.fbx|file.gltf|file.glb>` — загрузить центральную модель; при ошибке используется процедурный куб.
- `--game <file.astscene>` — загрузить сцену и запустить game loop без editor UI. Exported `Game.exe` делает это автоматически по соседнему `game.launch`.
- `--shadow <512..2048>` — размер shadow map, по умолчанию 1024.
- `--warp` — software adapter для проверки без аппаратного GPU.
- `--no-audio` — не инициализировать audio device.

После запуска editor simulation находится на pause. **Scene** — редакторская камера; **Game** во время Play передаёт WASD/мышь/Space Lua demo. Автоматическое вращение и вызов `play_anim` находятся в `scripts/demo.lua`. Если audio device недоступен, editor продолжает работать без звука.

## Editor и управление

При старте открывается одно тёмное OS-окно с docking-панелями: **Toolbar** сверху, **Hierarchy** слева, **Scene / Game** в центре, **Inspector** справа, **Asset Browser** и **Preview** снизу рядом в отдельных dock nodes. Preview не скрыт за tab Asset Browser. Панели можно перетаскивать внутри этого окна; Scene и Game — tabs одной viewport-панели, поэтому обе используют один offscreen SRV без конфликта. Layout создаётся автоматически при первом кадре; `imgui.ini` не пишется.

- **Play** первый раз вызывает Lua `on_start()`, затем запускает fixed simulation steps. **Stop** — pause с сохранением scene/Lua/Jolt state; повторный Play продолжает, а не reset-ит демо. Rendering, editor camera и ImGui продолжают работать. Вне Play physics step не выполняется даже при ошибочном caller; New/Open/script reset явно освобождают Jolt world.
- В **Scene**: **WASD** — move, **Q/E** — down/up, **Shift** — fast, **RMB drag** — fly/look, **Alt+LMB drag** — orbit вокруг Target, **MMB drag** — pan, **wheel** — zoom/dolly, **F** — instant focus selection. **Double-click object** в Scene или Hierarchy запускает smooth fly-to; manual camera input отменяет анимацию. Движение транслирует Position и Target вместе, поэтому камера не разворачивается к старой точке.
- В **Game** во время Play кликните viewport: WASD/мышь/Space читаются Lua только при game input ownership. Клики и ввод в Hierarchy/Inspector не управляют демо. Editor и Lua используют общие held keys, но Lua имеет отдельные enable flags и не очищает физический input редактора.
- **Hierarchy → + Cube / + Plane / + Model** создаёт объект перед Scene camera. Модель нормализуется по bounds; **Asset Browser** позволяет перетащить OBJ/FBX/glTF/GLB прямо в Scene; drop ray пересекает ground plane и ставит нормализованную модель под cursor. **Duplicate** клонирует object, material overrides и physics properties, **Delete** удаляет выбранный object/light. Position/Rotation/Scale редактируются в Inspector.
- **F** и fly-to используют conservative world bounds всех mesh nodes, включая offset pivot и иерархию FBX. Grid имеет near-plane clipping, minor/major lines и цветные X/Z axes; grid и selection marker — editor overlays, не отдельный depth-tested render pass.
- **Inspector** редактирует name, transforms, tint, visibility/shadows, animation clip/time, PBR factors и albedo/normal/ORM/emissive texture pickers с Choose/Clear, lights, cameras, skybox и audio. Секция **Physics** включает simulation только для выбранного object, выбирает Static/Dynamic и Box/Sphere, задаёт local half extents/radius, mass/friction/restitution/damping/sleeping и показывает scale/validation errors. Box использует component-wise absolute scale; sphere требует uniform scale. Dynamic Position/Rotation во время Play driven by Jolt, static collider следует за editor/script transforms. Model metadata показывает source/file size, nodes, meshes/primitives, vertices/triangles, materials, skins/joints, clip durations/channels, world bounds и mesh GPU memory. Sun → Skybox поддерживает procedural gradient или equirectangular PNG/JPG/BMP/TGA/DDS, intensity и rotation.
- При выборе **asset** Inspector показывает type/name/path/file size и preview metadata: model counts/bounds/clips, image dimensions/mips, audio duration/transport. Здесь же находятся Open/Reload Preview, Place in Scene, Set as Skybox, Open Scene и общий Status; бывшие нижние strips Asset Browser и Preview убраны.
- **Asset Browser** имеет Refresh, Up, recursive search, kind filters, grid tiles с type icons и actual image thumbnails с preserved aspect ratio. **Single click** model/image/audio открывает общую docked **Preview** и выбирает asset в Inspector; double-click остаётся для папок и `.astscene`. Model Preview сохраняет responsive offscreen renderer, correct aspect ratio, orbit drag, wheel zoom, Reset view, clip selection, Play/Pause/Restart и timeline. Image display сохраняет aspect ratio; audio предоставляет отдельные Play/Pause/Stop, seek, time/duration и volume. Switch asset или Clear останавливает только preview audio, не scene music.
- **Script Editor** открывается double-click `.lua` или Inspector → Edit Script и dock-ится tab-ом рядом с Preview. Ctrl+S сохраняет открытый script; Open/Close не теряют dirty text молча, а `Discard & Reload` явно отбрасывает правки. Кнопка Reload Scene Script доступна только для сохранённого файла, уже назначенного сцене. Это простой text editor без completion/debugger; portable tests проверяют document I/O, dirty baseline, exact bytes, limits и atomic failure, не интерактивный Win32 widget.
- **New/Open/Save/Save As** работают с versioned binary `.astscene` (текущий format v3 с physics properties, v1/v2 читаются с disabled physics defaults). Save пишет temporary file и atomically заменяет destination; Open строит replacement scene transactionally, поэтому ошибка model path не очищает текущую сцену. Texture clear flags отличают явно удалённый map от embedded/generated map, который наследуется из модели при повторной загрузке. Ctrl+S / Ctrl+Shift+S / Ctrl+D / Delete дублируют основные actions.
- Ambient hum/music **не включается автоматически**. В Inspector → Audio есть явные Play/Restart music, Stop music, volume и positional test sound. Stop simulation приостанавливает effects на текущем PCM cursor; intentional music и asset-preview audio управляются отдельно и не паузятся simulation Stop. Pause preview сохраняет PCM cursor, Stop перематывает его в ноль.

Dear ImGui зафиксирован в `third_party/imgui` как stable tag `v1.92.9b-docking`, commit `b48d1afbe8ee8b238e2961dc363a949dd7304e23` (MIT). Используются Win32/D3D11 backends; platform multi-viewports и gamepad отключены. Подробности — в `third_party/imgui/README.md`.

## Build Game / runnable export

Кнопка **Toolbar → Build Game** просит выбрать output folder и создаёт там:

```text
Game.exe                 тот же engine binary, но game mode без editor UI
scene.astscene           exported copy сцены с portable relative paths
game.launch              scene.astscene; автоматический вход в game mode
assets/                  shaders, models, textures, audio и другие project assets
scripts/                 Lua scripts
*.dll                    runtime DLL, уже deployed рядом с editor executable
runtime-dependencies.txt исходный PE dependency report, если он есть
third_party/joltphysics-LICENSE.txt MIT notice статически linked Jolt Physics
README.txt               краткая инструкция запуска
```

Export копирует project `assets/` и `scripts/`, referenced external files помещает в `assets/imported/...` и переписывает пути **только в exported scene**. Physics properties сохраняются в exported v3 scene, а обязательный MIT notice статически linked Jolt копируется в `third_party/joltphysics-LICENSE.txt`; его отсутствие прерывает export. Локальные texture references модели сохраняют относительную layout. Для OBJ/MTL, FBX и glTF/GLB CPU validator проверяет external references до копирования: отсутствующий MTL, texture, image или buffer даёт ошибку с referenced path. Внутренние references модели должны быть relative и оставаться внутри её directory; absolute, Windows drive и parent-escaping (`../`) references отклоняются, поскольку export не переписывает binary model. Percent-encoded glTF URI декодируются одинаково в validator и runtime loader. Recognized malformed FBX/glTF, unsupported data-URI images и references через symbolic links прерывают export; только opaque FBX fixtures без распознанной signature сохраняют byte-copy fallback без semantic validation. Local sidecar scan ограничен 256 candidate files; превышение лимита, ошибки сканирования и копирования прерывают export.

Отсутствующий primary scene dependency, path вне project root (`../`) или export внутрь `assets/`/`scripts/` даёт ошибку вместо вида успешного неполного build. Существующий output folder не очищается рекурсивно; известные файлы перезаписываются.

Запуск: держите папку целиком и откройте `Game.exe`. `--game scene.astscene` также работает для явного запуска. Exported game изолирует asset lookup в каталоге `Game.exe` (включая сцены в его подпапках) и не подхватывает source/current directories разработчика; absolute paths, `..` и symbolic-link escapes проверяются против lexical и canonical deployed root. Для явно указанной developer scene вне каталога executable используется nearest project ancestor, а не cwd. Это folder-based export, **не single-file executable** и не доказательство standalone-запуска на другом ПК: PE imports, compiler redist и `D3DCOMPILER_47.dll` нужно проверить на целевой Windows-машине. Portable exporter tests проверяют copy/rewrite/verification logic на fixture files, не загрузку настоящего PE или D3D.

## Rendering и память

Порядок кадра:

1. Directional shadow pass.
2. Skybox fullscreen ray pass (procedural gradient or equirectangular panorama) в HDR target, затем Opaque Forward pass в `R16G16B16A16_FLOAT` и transparent back-to-front с depth-read.
3. Quarter-resolution bright pass + 13-tap bloom.
4. Composite: bloom + ACES + color grade + gamma в offscreen `R8G8B8A8_UNORM` texture.
5. Editor: ImGui displays that SRV in Scene/Game and renders UI into the window backbuffer. Game: отдельный `PresentPS` копирует offscreen output в backbuffer без editor UI. Только затем происходит `Present`. Viewport target resize is deferred until after UI submission to protect the SRV lifetime.

Ориентировочная память только render targets (без swap chain и мешей):

| Разрешение | HDR color | Depth | LDR output | Bloom 1/4 | Shadow 1024² R32 | Итого |
|---|---:|---:|---:|---:|---:|---:|
| 1280×720 | 7.03 MiB | 3.52 MiB | 3.52 MiB | 0.44 MiB | 4 MiB | **≈18.5 MiB** |
| 1920×1080 | 15.82 MiB | 7.91 MiB | 7.91 MiB | 0.99 MiB | 4 MiB | **≈36.6 MiB** |

Shadow 2048² добавляет ещё 12 MiB. Демо-текстуры и меши занимают единицы MiB. Для cached textures/meshes задан soft budget **512 MiB**; current/peak значения учитываются через RAII, превышение логируется. Это не гарантирует лимит для произвольной пользовательской сцены — размер ассетов нужно контролировать.

Runtime загружает уже подготовленные DDS BC textures и не перекодирует PNG/JPG в BC; встроенного BC compressor в редакторе/exporter пока нет. Для DDS нужно заранее включить нужные mip levels; PNG/JPG получают полную mip chain через `GenerateMips`. ORM channels: **R = AO, G = roughness multiplier, B = metallic multiplier**.

Для GT 630 начинайте с Release, 720p и shadow 1024. Стабильные 60 FPS зависят от сцены и драйвера; репозиторий не содержит выдуманный hardware benchmark.

## Материалы

Формат `key=value`, комментарии начинаются с `#`. Пути текстур относительны material-файла.

```ini
name=Example
baseColor=1.0 1.0 1.0 1.0       # linear factor
metallic=0.5
roughness=0.6
normalStrength=1.0
occlusionStrength=1.0
emission=0.0 0.0 0.0            # linear RGB
emissiveIntensity=1.0
uvScale=1.0 1.0
uvOffset=0.0 0.0
alphaMode=opaque                # opaque | mask | blend
alphaCutoff=0.5
doubleSided=false
albedoTexture=../textures/albedo.png   # sRGB
normalTexture=../textures/normal.png   # linear
ormTexture=../textures/orm.png         # linear, packed ORM
emissiveTexture=../textures/emissive.png # sRGB
```

Для glTF separate occlusion и metallic-roughness images упаковываются в одну ORM texture. При различающихся размерах используется nearest-neighbor resampling.

## Lua API

| Функция | Назначение |
|---|---|
| `on_start()` | Вызывается один раз при первом Play после загрузки chunk |
| `on_update(dt)` | Вызывается на каждом fixed logic step |
| `set_position(name, x, y, z)` | Позиция объекта |
| `get_position(name)` | Возвращает `x, y, z` или `nil` |
| `rotate(name, axisX, axisY, axisZ, degrees)` | Поворот вокруг axis в parent space |
| `play_anim(name, clip)` | Клип по имени; пустая строка выбирает первый |
| `has_anim(name, clip)` | Проверка наличия клипа |
| `play_sound(name [, x, y, z])` | 2D звук или 3D звук в позиции |
| `is_key_down(vk)` / `was_key_pressed(vk)` | Состояние и latched press по Win32 virtual-key code |
| `is_mouse_down(button)` | 0 = left, 1 = right, 2 = middle |
| `get_mouse_delta()` | Возвращает `dx, dy` с прошлого logic step |

Press latches переживают render frames без fixed step, поэтому Space не теряется при высоком FPS. Во время Play keyboard/mouse bindings читают input только когда viewport имеет input ownership; активный текстовый/widget capture в Inspector блокирует gameplay input. На pause latched presses очищаются. Lua open libraries ограничены base/math/string/table; OS и filesystem libraries не подключаются.

## Ограничения базового каркаса

- Только triangle primitives; Draco, meshopt, BasisU/WebP, data-URI images и morph targets не применяются.
- Morph-weight animation пропускается. UV rotation игнорируется; scale/offset поддержаны. Пользовательские glTF sampler wrap/filter modes пока не переносятся.
- Skinning ограничен 64 joints на skin; более крупный rig отклоняется с ошибкой вместо out-of-bounds обращения к palette.
- Skinned primitives не инстанцируются между разными bone palettes. Transparent objects не инстанцируются, чтобы сохранить back-to-front порядок. В mixed glTF mesh node transform сохраняется только у unskinned primitives.
- Bounding sphere skinned mesh консервативно расширен, но экстремальная анимация может потребовать пользовательских bounds.
- Это Forward renderer, не полноценный Forward+ с clustered light grids; нет SSR/SSAO/TAA и tessellation. Первая Jolt integration ограничена box/sphere colliders и static/dynamic rigid bodies: mesh colliders, constraints, character controller, CCD и physics debug drawing пока отсутствуют. Native editor simulation нужно проверить на Windows.
- Базовый placement доступен через Create/drag-and-drop, numeric Inspector и world-axis Translate/Rotate gizmo; scale gizmo и undo/redo пока нет. Native mouse-feel и visual placement gizmo нужно проверить на Windows.
- Skybox рисует background, но не заменяет полноценный prefiltered IBL/probe baking.
- Embedded FBX texture decoding, GPU-результат новых OBJ/FBX/skybox/model/material Preview pass и interactive gizmo placement нужно проверить на реальном D3D11 device; CPU import, gizmo math и procedural-sphere fixtures не доказывают визуальную корректность или native mouse-feel.

## Проверки

В текущем Linux sandbox выполнено:

- Cross-сборка и линковка текущей ревизии для **x86_64-windows-gnu** через Zig/Clang успешно собрала `astra.exe` уже со static Jolt/ScenePhysicsRuntime и Windows physics test executable; post-build PE scan завершился с `OK`. Windows tests скомпилированы, но в Linux sandbox не запускались.
- Portable и sanitized builds проходят `ctest`: **17/17** test executables — math/frustum, animation, input, audio transport, FileSystem isolation, OBJ/FBX AssetImport, EditorCamera, ViewportMath, GizmoMath, ProceduralSphere, AssetCatalog, ScriptDocument, SceneSerializer, SceneRuntime, PhysicsWorld, ScenePhysicsRuntime и GameExporter. Audio tests используют real WAV и miniaudio null backend для silent load, Play/Pause/Stop/restart, pause cursor, seek, duration/volume и независимости от music/simulation pause; AssetCatalog tests проверяют one-click Preview routing, включая `.material` и отказ от standalone `.mtl`. GizmoMath tests проверяют RH projection/screen-ray round trip, ray/plane failures, screen-segment hit testing, off-axis translate, world-axis rotation composition, непрерывность через ±180° и сохранность transform при failed update. PhysicsWorld tests запускают real Jolt simulation: gravity, static floor и dynamic–dynamic collision, transform/velocity readback, step validation, capacity, Clear, stale generation handles и независимость simultaneous worlds. ScenePhysicsRuntime tests проверяют lazy Play gate, pause/resume, scene readback, static/dynamic contacts, user transform edits с сохранением velocity, moved sleeping support, uniform scale validation, delete/disable/re-enable, Reset и capacity failures. ProceduralSphere tests проверяют unit positions/normals, orthonormal tangents, UV seam/poles, index bounds, nondegenerate triangles и outward winding. ScriptDocument tests проверяют exact text/CRLF bytes, dirty baseline, Open/Reload failure preservation, NUL/size limits, atomic save и сохранность original file при failure. Остальные tests покрывают camera movement/focus/fly-to, NDC/depth/frustum order, near-plane grid clipping и thumbnail aspect fit, recursive catalog, atomic/bounds-checked scene v3 round-trip, real legacy v1/v2 physics-default loading, invalid physics rejection, texture overrides, skinning transforms, deployed-root isolation, export dependency rewriting/failure cases, physics-preserving v3 export и required Jolt license notice. Та же ревизия прошла **17/17** с ASan/UBSan и leak detection. Null backend, GizmoMath, ProceduralSphere и SceneRuntime tests не создают D3D resources, не доказывают слышимый вывод на физическом device, правильный sphere shading или native gizmo mouse-feel и не заменяют native rendering/interaction validation.
- Все **10 текущих HLSL entry points** (`Pbr`, `Shadow`, `Post` включая `PresentPS`, `Skybox`) прошли glslang HLSL→SPIR-V compilation. Ранее также выполнялись Lua syntax/mock API test и ImGui DockBuilder smoke test. Ни static shader compilation, ни старые smoke tests **не заменяют native D3D11/D3DCompileFromFile runtime validation** текущей ревизии.
- PE scanner запущен на реальном cross-built `astra.exe`; ранее recursive mock chain и missing-DLL fault injection проверяли `OK`/`INCOMPLETE` поведение. Ранее portable export smoke с real cross-built PE payload создал **22 файла без warnings**, а exported **scene v2** успешно прочитан обратно с двумя procedural objects; текущий v3 round-trip и v1/v2 compatibility проверены SceneSerializer/GameExporter tests. Сам Windows PE в Linux не запускался.
- PNG signatures/dimensions и WAV format/sample ranges проверены скриптом для base assets.

Preset `vs2026-x64` успешно разбирается CMake 4.5.1, но фактическая генерация и компиляция VS 2026 18.6/MSVC 14.51 в Linux sandbox не запускались: cross-сборка выше использует **Zig/Clang с windows-gnu target**, а не MSVC и не native GNU MinGW. Native GNU MinGW compiler и Windows runtime в sandbox отсутствуют. Это не заменяет запуск на Windows, не доказывает standalone DLL loading и не является измерением FPS на физической GT 630. Runtime-компиляцию именно через Microsoft `D3DCompileFromFile`, визуальный результат editor, direct launch вне MSYS2 и производительность нужно проверить на целевой машине.

Portable tests на любой host:

```bash
cmake -S . -B build-tests -DASTRA_BUILD_TESTS=ON
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```
