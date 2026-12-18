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
- glTF 2.0 / GLB через `cgltf`: иерархия узлов, PBR materials, external/GLB-embedded PNG/JPG, skins до **64 joints**, GPU skinning, linear/step/cubic-spline animation.
- Независимые экземпляры сцены с собственными animation time, node worlds и bone palettes; общие Model/GPU resources кэшируются.
- Текстовые materials, weak-cache и `shared_ptr` для textures/shaders/meshes, RAII-учёт current/peak GPU asset memory.
- PNG/JPG с генерацией mipmaps; DDS BC1/BC3/BC5 (также BC2/BC4/BC6H/BC7 для DX10 DDS) с готовой mip chain.
- miniaudio: streaming music, decoded sound effects, 3D listener/position/attenuation.
- Lua 5.4 через чистый C API: объектные трансформации, анимация, звук, клавиатура и мышь.

## Структура

```text
src/
  core/        Math, Timer, Input, Window, Log, FileSystem
  graphics/    Device, Mesh, Texture, Shader, ResourceManager, Renderer
  scene/       Camera, Frustum, Material, Model/glTF, Animation, Scene
  audio/       miniaudio wrapper
  scripting/   Lua C API binding
  main.cpp     Демо-сцена и fixed/variable loop
assets/
  shaders/     Common.hlsli, Pbr.hlsl, Shadow.hlsl, Post.hlsl
  materials/   cube.material, plane.material
  textures/    Локальные демо-PNG
  audio/       Локальные демо-WAV
scripts/       demo.lua
tests/         Math/frustum, animation и input tests
third_party/   cgltf.h, stb_image.h, miniaudio.h и их лицензии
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

Для обеих версий Visual Studio первый configure скачивает только исходники Lua 5.4.7 через `FetchContent`; остальные зависимости уже лежат в `third_party`. CMake копирует `assets/` и `scripts/` рядом с executable. HLSL компилируется при запуске через `D3DCompileFromFile` (`vs_5_0`/`ps_5_0`), поэтому отдельный `fxc` для сборки не нужен. Нужен системный `d3dcompiler_47.dll` (обычно уже есть в поддерживаемой Windows). На другом ПК при отсутствии runtime DLL установите актуальный **x64 Microsoft Visual C++ Redistributable**.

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

Старый `build-mingw` содержит закэшированный прежний компилятор; не переиспользуйте его после смены toolchain. CMake теперь до компиляции проверяет наличие DirectX headers и возможность link с `d3d11`, `dxgi`, `d3dcompiler_47`, `dxguid`, `winmm`, поэтому неполный toolchain останавливается с понятным сообщением на configure. Если `d3dcompiler_47.dll` отсутствует в системе, положите его рядом с `astra.exe`. Include используется как `<windows.h>` в нижнем регистре, чтобы Linux-hosted cross-compilation также работал.

## Запуск демо

```text
astra.exe [--model model.glb] [--shadow 1024] [--warp] [--no-audio]
```

- `--model <file.gltf|file.glb>` — загрузить центральную модель; при ошибке используется процедурный куб.
- `--shadow <512..2048>` — размер shadow map, по умолчанию 1024.
- `--warp` — software adapter для проверки без аппаратного GPU.
- `--no-audio` — не инициализировать audio device.

Управление: **WASD** — перемещение, **left mouse drag** — дополнительное вращение, **Space** — позиционированный звук. Автоматическое вращение и вызов `play_anim` находятся в `scripts/demo.lua`. Если audio device недоступен, демо продолжает работать без звука.

## Rendering и память

Порядок кадра:

1. Directional shadow pass.
2. Opaque Forward pass в `R16G16B16A16_FLOAT`, затем transparent back-to-front с depth-read.
3. Quarter-resolution bright pass + 13-tap bloom.
4. Composite: bloom + ACES + color grade + gamma в backbuffer.

Ориентировочная память только render targets (без swap chain и мешей):

| Разрешение | HDR color | Depth | Bloom 1/4 | Shadow 1024² R32 | Итого |
|---|---:|---:|---:|---:|---:|
| 1280×720 | 7.03 MiB | 3.52 MiB | 0.44 MiB | 4 MiB | **≈15 MiB** |
| 1920×1080 | 15.82 MiB | 7.91 MiB | 0.99 MiB | 4 MiB | **≈29 MiB** |

Shadow 2048² добавляет ещё 12 MiB. Демо-текстуры и меши занимают единицы MiB. Для cached textures/meshes задан soft budget **512 MiB**; current/peak значения учитываются через RAII, превышение логируется. Это не гарантирует лимит для произвольной пользовательской сцены — размер ассетов нужно контролировать.

**BC-сжатие выполняется offline** в редакторе/утилите экспорта. Runtime не перекодирует PNG в BC. Для DDS нужно заранее включить нужные mip levels; PNG/JPG получают полную mip chain через `GenerateMips`. ORM channels: **R = AO, G = roughness multiplier, B = metallic multiplier**.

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
| `on_start()` | Вызывается один раз после загрузки chunk |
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

Press latches переживают render frames без fixed step, поэтому Space не теряется при высоком FPS. Lua open libraries ограничены base/math/string/table; OS и filesystem libraries не подключаются.

## Ограничения базового каркаса

- Только triangle primitives; Draco, meshopt, BasisU/WebP, data-URI images и morph targets не применяются.
- Morph-weight animation пропускается. UV rotation игнорируется; scale/offset поддержаны. Пользовательские glTF sampler wrap/filter modes пока не переносятся.
- Skinning ограничен 64 joints на skin; более крупный rig отклоняется с ошибкой вместо out-of-bounds обращения к palette.
- Скелетные объекты не инстанцируются между разными bone palettes. Transparent objects не инстанцируются, чтобы сохранить back-to-front порядок.
- Bounding sphere skinned mesh консервативно расширен, но экстремальная анимация может потребовать пользовательских bounds.
- Это Forward renderer, не полноценный Forward+ с clustered light grids; нет physics engine, SSR/SSAO/TAA и tessellation.

## Проверки

В текущем Linux sandbox выполнено:

- Полная cross-сборка и линковка `astra.exe` для **x86_64-windows-gnu** через Zig/Clang 19, включая Lua и deployment assets.
- `ctest`: **3/3** portable test executables — math/frustum, animation sampling, input latches; повторный прогон с ASan/UBSan также прошёл.
- Все **7 HLSL entry points** прошли glslang HLSL→SPIR-V validation.
- `demo.lua` прошёл syntax check и mock API test: WASD, rotation, animation request и один звук по Space.
- PNG signatures/dimensions и WAV format/sample ranges проверены скриптом.

Preset `vs2026-x64` успешно разбирается CMake 4.5.1, но фактическая генерация и компиляция VS 2026 18.6/MSVC 14.51 в Linux sandbox не запускались: cross-сборка выше использует MinGW, а не MSVC. Это также не заменяет запуск на Windows и не является измерением FPS на физической GT 630. Runtime-компиляцию именно через Microsoft `D3DCompileFromFile`, визуальный результат и производительность нужно проверить на целевой машине.

Portable tests на любой host:

```bash
cmake -S . -B build-tests -DASTRA_BUILD_TESTS=ON
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```
