# Решение проблемы бесконечной загрузки Wii U Menu при выходе (ProcUI / GX2 Shutdown)

Зафиксировано по итогам **Build 104 / v32** (подтверждено на реальной консоли Wii U, `2026-11-26`).

## Симптом

При выходе из игры (как через кнопку **HOME → Close Software**, так и через игровой пункт **EXIT**) консоль переходила на экран загрузки **Wii U Menu** с воспроизводимой музыкой/звуком меню, но крутилась бесконечно и никогда не догружалась до Wii U Menu Plaza — приходилось принудительно выключать консоль удержанием кнопки Power.

При этом эталонное приложение на WUT выходило в Wii U Menu полностью корректно.

---

## Первопричины (4 взаимосвязанные ошибки)

1. **Повторный вызов `WHBProcIsRunning()` после возврата `FALSE` (главная причина зависания при HOME → Close Software)**
   - В WUT (`libwhb`) при первом же получении `PROCUI_STATUS_EXITING` функция `WHBProcIsRunning()` немедленно вызывает `ProcUIShutdown()` и возвращает `FALSE`.
   - Повторный вызов `WHBProcIsRunning()` после выхода из главного цикла (например, в общем цикле дожигания выхода `while (WHBProcIsRunning()) {}`) обращается к `ProcUIProcessMessages(TRUE)` на уже остановленном ProcUI и **блокируется навечно**, не давая приложению завершить `main()` и передать управление Wii U Menu.

2. **Вызовы `GX2DrawDone()` / `GX2CopySurface()` при завершении после освобождения переднего плана (foreground release)**
   - К моменту выхода из главного цикла `PROCUI_STATUS_RELEASE_FOREGROUND` уже выполнен, а обработчик WHB (`GfxProcCallbackReleased`) освободил MEM1/foreground GPU-контекст.
   - Вызовы `GX2DrawDone()` и `GX2CopySurface()` внутри `GX2TextureCache::cancelBackgroundPreload()`, `GX2TextureCache::releaseAll()` и `GX2Renderer::destroyPostColorBuffers()` при выгрузке зависали на неактивном GPU.

3. **Жизненный цикл MEM1-буферов постобработки (`postColor_[0..1]`) без ProcUI-коллбэков**
   - Буферы `postColor_[0..1]` выделяются в MEM1 (`MEMAllocFromFrmHeapEx`). Без освобождения в `PROCUI_CALLBACK_RELEASE` (приоритет **200**, строго до WHB-коллбэка с приоритетом 100) и пересоздания в `PROCUI_CALLBACK_ACQUIRE` (приоритет **50**, строго после WHB-коллбэка с приоритетом 100) выход/возврат из HOME-меню нарушает целостность MEM1 frame heap.

4. **Небезопасный порядок остановки потоков и файлов до `WHBProcShutdown()`**
   - Фоновые потоки на Core 2 (стриминг аудио, фоновая предзагрузка текстур, отложенная запись сохранений `deferred_files`) и открытый файл отладочного лога на SD (`/vol/external01/openbr_debug.txt`) должны быть полностью остановлены, синхронизированы и закрыты до `WHBGfxShutdown()`, `SDL_Quit()`, `WHBLogCafeDeinit()` и `WHBProcShutdown()`.

---

## Реализованное решение

### 1. Контракт однократного выхода из `WHBProcIsRunning()` (`ports/wiiu/src/main.cpp`)
- В главном цикле фиксируется состояние `bool whbRunning = true;`:
  ```cpp
  while (isRunning && !requestExit && (whbRunning = (WHBProcIsRunning() != 0))) {
      ...
  }
  ```
- После выхода из цикла:
  - Если `whbRunning == true` (выход инициирован самой игрой: пункт **EXIT** в меню или `SDL_QUIT`), сначала выполняется `deferred_files::flush()`, затем вызывается `SYSLaunchMenu()`, и только после этого прокручивается `while (WHBProcIsRunning()) {}` до штатного `PROCUI_STATUS_RELEASE_FOREGROUND → PROCUI_STATUS_EXITING`.
  - Если `whbRunning == false` (выход через **HOME → Close Software**), `WHBProcIsRunning()` **больше ни разу не вызывается**.

### 2. Запрет GPU-синхронизации после освобождения foreground (`ports/wiiu/src/gfx/gx2_renderer.h`, `ports/wiiu/src/gfx/gx2_texture_cache.h`)
- В `GX2Renderer::shutdown(bool gpuActive)`, `destroyPostTargets(bool gpuActive)`, `destroyPostColorBuffers(bool gpuActive)`, `GX2TextureCache::releaseAll(bool gpuActive)` и `cancelBackgroundPreload(bool gpuActive)` передаётся `gpuActive = false` при финальном завершении процесса.
- При `gpuActive == false` выполняется `discardPendingUploadsAfterGpuReset()` вместо `flushHardwareTiling()` / `GX2DrawDone()` / `GX2CopySurface()`.

### 3. Регистрация ProcUI-коллбэков для MEM1-буферов (`ports/wiiu/src/gfx/gx2_renderer.h`)
- При инициализации `GX2Renderer` регистрируются:
  - `PROCUI_CALLBACK_RELEASE` с приоритетом `200` (освобождает `postColor_[0..1]` до того, как WHB сбрасывает MEM1).
  - `PROCUI_CALLBACK_ACQUIRE` с приоритетом `50` (пересоздаёт `postColor_[0..1]` после того, как WHB восстановил MEM1).

### 4. Строгий порядок завершения подсистем (`ports/wiiu/src/main.cpp`)
1. Сброс сцены и менеджеров (`g_managerRuntime.reset()`, `sceneManager.currentScene.reset()`).
2. `uiRend.shutdown()`.
3. `audio.shutdown()` (сначала остановка и `OSJoinThread` воркера Core 2, очистка очереди предзагрузки, освобождение голосов AX).
4. `gfx.shutdown(/*gpuActive=*/false)` (без `GX2DrawDone()`, завершается `WHBGfxShutdown()`).
5. `content::AssetPackRegistry::instance().closeAll()`.
6. `deferred_files::shutdown()` (дописывает отложенные сохранения и джойнит поток Core 2).
7. `SDL_Quit()`.
8. `network_diagnostics::shutdown()`.
9. `debugLogClose()` (закрывает `openbr_debug.txt` на SD до деинициализации devoptab).
10. `WHBLogCafeDeinit()` → `WHBProcShutdown()`.

---

## Проверка на реальной Wii U (Build 104 / v32)

По логу `/Volumes/SD/openbr_debug.txt` с реальной консоли:
```text
Shutdown begin (whbRunning=0 requestExit=0)
Shutdown: scene/managers released
Shutdown: uiRend released
Shutdown: audio released
Shutdown: gfx (WHBGfx) released
Shutdown: deferred saves committed
Shutdown: SDL_Quit done; calling WHBProcShutdown next
```
Подтверждено пользователем: консоль стабильно и полностью догружается в Wii U Menu Plaza без зависания.

---

## Инварианты на будущее (не ломать!)

- **Никогда** не вызывать `WHBProcIsRunning()` повторно после того, как она вернула `FALSE`.
- **Никогда** не вызывать `GX2DrawDone()`, `GX2CopySurface()` или `GX2Flush()` после `PROCUI_STATUS_RELEASE_FOREGROUND` / на пути выхода.
- Любые новые MEM1-ресурсы обязаны освобождаться в `PROCUI_CALLBACK_RELEASE` (приоритет > 100) и пересоздаваться в `PROCUI_CALLBACK_ACQUIRE` (приоритет < 100).
- Все фоновые потоки (`OSCreateThread`) обязаны быть завершены через `OSJoinThread` до `WHBProcShutdown()`.
