# Nintendo Wii U — Technical Specifications
### Для разработчиков портов игр

---

## CPU — IBM Espresso

**Архитектура:** PowerPC 750CXe (Broadway × 3), SMP  
**Ядра:** 3 — игре доступны Core 0 и Core 2, Core 1 занят ядром Cafe OS  
**Частота:** 1.24 ГГц  
**ISA:** PowerPC 32-bit, out-of-order execution  
**Шина:** IBM 60x bus (64-bit), cache coherency аппаратно через MERSI  
**TDP всей системы:** ~35 Вт  

### Кэш

| Ядро | L1 I+D | L2 (eDRAM) | Ассоциативность |
|---|---|---|---|
| Core 0 | 32 + 32 КБ | 512 КБ | 4-way |
| Core 1 (ОС) | 32 + 32 КБ | 2 МБ | 4-way |
| Core 2 | 32 + 32 КБ | 512 КБ | 4-way |

### Важно для портирования

- Система **не cache-coherent** между CPU и внешним I/O. DMA от периферии не инвалидирует кэш автоматически — требуется ручной `DCFlushRange` / `DCInvalidateRange`
- Atomic-инструкции `lwarx` / `stwcx` требуют принудительного flush кэша
- CPU — главный **bottleneck** системы: слабая SIMD-производительность по сравнению с Cell (PS3) и Xenon (Xbox 360)
- В vWii-режиме два ядра отключаются — консоль имитирует оригинальный Wii

---

## Память

| Блок | Тип | Размер | Доступ | Пропускная способность |
|---|---|---|---|---|
| MEM2 | DDR3 SDRAM | 2 ГБ | CPU + GPU (shared) | ~12.8 ГБ/с |
| MEM1 | EDRAM (on-chip) | 32 МБ | только GPU | ~140 ГБ/с (оценочно) |
| MEM0 | 1T-SRAM | 3 МБ | только ОС | — |

- ОС (Cafe OS + IOSU) потребляет **~1 ГБ** из MEM2
- Игре реально доступно: **~1 ГБ MEM2 + 32 МБ MEM1**
- Foreground-приложение может запросить **+40 МБ**, пока активно на экране
- MEM2 — конкурентная шина CPU/GPU, при высокой нагрузке возникает contention

---

## GPU — AMD GPU7 (внутри чипа Latte)

**Код устройства:** GPU7 (аппаратура), GX2 (API)  
**Чип:** Latte (45 нм, AMD + IBM + Renesas + Nintendo)  
**Архитектура:** AMD TeraScale (R700 / Radeon HD 4000, 2008), VLIW  
**Частота:** 550 МГц  

### Вычислительные блоки

| Параметр | Значение |
|---|---|
| SIMD-процессоров | 2 |
| ALU на SIMD | 16 |
| Sub-ALU (stream processors) на ALU | 4 |
| **Итого stream processors** | **128** |
| L1 кэш на SIMD | 8 КБ |
| Texture Pipe блоков | 2 |
| L1 кэш на Texture Pipe | 8 КБ |
| L2 кэш (общий для Texture Pipe) | 32 КБ |
| Render backends | 2 |

### Производительность

| Метрика | Значение |
|---|---|
| **Пиковые GFLOPS (FP32)** | **~352 GFLOPS** |
| Texture Fill Rate | ~29.44 млрд текселей/с |
| Triangle throughput (пик) | ~550M треугольников/с (теория) |
| MEM1 пропускная способность | ~140 ГБ/с |

### Сравнение с конкурентами

| Консоль | GPU GFLOPS |
|---|---|
| PS3 (RSX) | ~192 |
| Xbox 360 (Xenos) | ~240 |
| **Wii U (GPU7)** | **~352** |
| Xbox One | ~1 310 |
| PS4 | ~1 840 |

> Wii U превосходит PS3 и Xbox 360 по сырым GFLOPS и имеет более современную архитектуру (DX10+ feature set, Compute Shader 4.0, 32 МБ EDRAM против 10 МБ у Xbox 360). Однако CPU-bottleneck ограничивал реализацию этого преимущества в сложных портах.

### Графический пайплайн

- **Unified shaders** — единый пул для vertex, pixel, geometry, compute шейдеров
- **Geometry Shader** — поддерживается (реализован через повторный vertex-проход с промежуточным буфером в MEM2)
- **Compute Shader** — поддерживается, позволяет выгружать часть CPU-логики на GPU
- **MSAA до 16x** — без tiled rendering (MEM1 достаточно большой)
- **Анизотропная фильтрация:** до 16x
- **Cube maps:** поддерживаются (environment mapping / reflections)
- **Максимальное разрешение рендера:** 8192 × 8192, 128-bit формат (HDR)
- **Рабочее разрешение большинства игр:** 1280 × 720 (720p)
- **H.264 аппаратный декодер:** встроен, не нагружает CPU и shader units
- **Видеовыход:** HDMI 1.4 (до 1080p60) + AV Multi Out (аналог)

### Организация памяти GPU

- **MEM1 (32 МБ EDRAM):** рендер-таргеты, depth/stencil буферы, MSAA — ультравысокая полоса, минимальные задержки
- **MEM2 (2 ГБ DDR3):** текстуры, геометрия, geometry shader буферы — разделяется с CPU
- GPU взаимодействует с CPU через **memory-mapped I/O регистры** (не PCIe)
- DMA-контроллер GPU работает **асинхронно** — синхронизация через семафоры и cache flush

---

## Audio — DSP (внутри Latte)

Встроенный кастомный **аппаратный DSP**. Микширование и секвенсирование — аппаратно. Фильтры и эффекты — программно на Espresso.

| Выход | Каналов |
|---|---|
| Телевизор | до 6 (обычно stereo) |
| GamePad | до 4 (surround) |
| Wii Remote (×4) | по 1 каждый |

- При перегрузке DSP задачи автоматически переходят на CPU
- Баланс нагрузки контролируется через аудио-профилировщик в Cafe SDK
- ADPCM потребляет больше ресурсов DSP, чем PCM — выбор кодека влияет на CPU-бюджет

---

## API для разработчиков

| Параметр | Значение |
|---|---|
| Графический API | **GX2** (над OpenGL 3.3) |
| Шейдерный язык | **GLSL 3.3** + **OpenGL ESSL** |
| Geometry Shaders | ✅ |
| Compute Shaders | ✅ |
| OpenCL | ❌ |
| Direct3D | ❌ |
| SDK | **Cafe SDK** |
| IDE / компилятор | **Green Hills MULTI** |
| Бинарный формат | RPX (исполняемые) / RPL (библиотеки) |
| Линковка | Динамическая через `Loader` |

- Шейдерные языки компилируются **проприетарным компилятором** из SDK — нативно GLSL GPU не исполняет
- GX2 содержит **расширения** для функций, уникальных для GPU7 (не входят в стандарт OpenGL 3.3)
- GamePad получает отдельный H.264-сжатый видеопоток от GPU через выделенный блок — основной рендер-пайплайн не затрагивается

---

## Краткая сводка 

| | |
|---|---|
| CPU-ядер для игры | 2 из 3 |
| RAM для игры | ~1 ГБ MEM2 + 32 МБ MEM1 |
| GPU GFLOPS | ~352 (выше PS3/Xbox 360) |
| Главный bottleneck | CPU (слабый SIMD, устаревшая ISA) |
| Cache coherency | Ручная (flush при DMA) |
| Atomic ops | Требуют flush кэша |
| Шейдерный API | GX2 / GLSL 3.3 (без D3D, без OpenCL) |
| Видеовыход | HDMI 1.4, до 1080p60 |

---

## Как используются возможности GPU7 в этом порту

### Rendering pipeline (GX2, активирован 2026-04-10)

| Компонент | Реализация | Расположение |
|---|---|---|
| Инициализация | WHBGfxInit() + GX2DepthBuffer в MEM1 | `gfx/gx2_renderer.h::init()` |
| Шейдеры | GLSL 3.3 → latte-assembler → .gsh | `gfx/shaders/mesh.vert+frag`, `ui.vert+frag` |
| Vertex buffer | `memalign(256) + GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER` | `gfx/mesh_gpu_buffer.h` |
| Index buffer | `memalign(4) + GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER` | `gfx/mesh_gpu_buffer.h` |
| Draw call | `GX2DrawIndexedEx(TRIANGLES, ...)` | `gfx/gx2_renderer.h::drawMesh()` |
| Depth test | GX2DepthBuffer D24S8 в MEM1, LESS_EQUAL | `gfx/gx2_renderer.h::createDepthBuffer()` |
| Texture | GX2Texture RGBA8, LINEAR_ALIGNED в MEM2 | `gfx/gx2_texture_cache.h` |
| Sampler | Bilinear + Anisotropic ×4 (3D), Point (UI) | `gfx/gx2_texture_cache.h::init()` |
| TV вывод | WHBGfxBeginRenderTV в scene-pass, FinishRenderTV после UI-pass | `gfx/gx2_renderer.h::beginSceneTV()/endUITV()` |
| DRC вывод | WHBGfxBeginRenderDRC в scene-pass, FinishRenderDRC после UI-pass | `gfx/gx2_renderer.h::beginSceneDRC()/endUIDRC()` |
| Vsync | WHBGfxFinishRender() | `gfx/gx2_renderer.h::endFrame()` |

### Использование памяти GPU

| Буфер | Размер | Местонахождение |
|---|---|---|
| Color buffer TV (1280×720 RGBA8) | 3.7 МБ | MEM1 (WHBGfx) |
| Color buffer DRC (854×480 RGBA8) | 1.6 МБ | MEM1 (WHBGfx) |
| Depth buffer TV (1280×720 D24S8) | 3.7 МБ | MEM1 (GX2Renderer) |
| Scan buffers (double-buffered) | ~6 МБ | MEM2 (WHBGfx) |
| Текстуры (суммарно) | до ~200 МБ | MEM2 |
| VBO+IBO (862 мешей main scene) | ~50 МБ | MEM2 |
| Audio buffers PCM16 | до ~100 МБ | MEM2 |

Итого MEM1: ~9 МБ из 32 МБ. Остаток (~23 МБ) свободен под MSAA или будущие render targets.

### Audio pipeline (AX/sndcore2, активирован 2026-04-10)

| Компонент | Реализация |
|---|---|
| Инициализация | AXInitWithParams(32kHz, SINGLE pipeline) |
| SFX voices | AXAcquireVoice(priority=30) + AXVoiceOffsets LPCM16 |
| Музыка | 2 voices (L+R), SRC ratio=44100/32000=1.378 |
| Mixing | Hardware DSP (без CPU overhead) |
| Выход TV | AX_DEVICE_TYPE_TV (6 каналов, stereo используем 2) |
| Выход DRC | AX_DEVICE_TYPE_DRC (4 канала, stereo используем 2) |
| Volume | Q1.15 fixed-point, 0x8000 = full scale |
| Fade | Линейная интерполяция в update() по кадрам |

### Шейдеры — vertex format (GX2 fetch shader)

Структура `Vertex` (36 байт, stride):

| Attrib | Имя | Формат GX2 | Offset | Bytes |
|---|---|---|---|---|
| 0 | aPosition | FLOAT_32_32_32 | 0 | 12 |
| 1 | aUV | FLOAT_32_32 | 12 | 8 |
| 2 | aColor | UNORM_8_8_8_8 | 32 | 4 |
| 3 | aNormal | FLOAT_32_32_32 | 20 | 12 |

Uniforms:
- Vertex: `uMVP` (mat4, column-major, 16 float32), `uModulate` (vec4)
- Pixel: `uHasTexture` (float, 0.0/1.0), `uTexture` (sampler2D slot 0)

### Compile-time checklist для devkitPro

```
$DEVKITPRO/tools/bin/latte-assembler assemble \
    --vert ports/wiiu/src/gfx/shaders/mesh.vert \
    --frag ports/wiiu/src/gfx/shaders/mesh.frag \
    --gsh  ports/wiiu/content/shaders/mesh.gsh

$DEVKITPRO/tools/bin/latte-assembler assemble \
    --vert ports/wiiu/src/gfx/shaders/ui.vert \
    --frag ports/wiiu/src/gfx/shaders/ui.frag \
    --gsh  ports/wiiu/content/shaders/ui.gsh
```

Линковка (добавлена в CMakeLists.txt):
```
-lgx2 -lsndcore2 -lcoreinit -lvpad -lpadscore -lnsyshid -lwhb
```
