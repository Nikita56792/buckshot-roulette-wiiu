#pragma once

#include <algorithm>
#include <functional>
#include "../core/sequence.h"
#include "../audio/audio_engine.h"
#include "round_manager.h"

// Аналог NativeHealthCounter.gd
// Хранит и отображает HP обоих участников.
// На Wii U: отрисовка через HUD (SDL_RenderGeometry / SDL_RenderFillRect)

class NativeHealthCounter {
public:
    NativeRoundManager* round = nullptr;
    AudioEngine*  audio = nullptr;

    // SFX
    int sfx_beep      = -1;  // +HP / изменение в большую сторону
    int sfx_noise     = -1;  // -HP изменение в меньшую
    int sfx_bootup    = -1;  // первый показ счётчика
    int sfx_truedeath = -1;  // вдруг у HP<=2 в финале

    bool visible = false;

    // Callbacks для рендера HUD
    // HUD-рендерер подписывается сюда
    std::function<void(int playerHP, int dealerHP, int maxHP)> onDisplayUpdate;
    std::function<void(bool playerFlicker, bool dealerFlicker)> onFlicker;

    Sequence currentSeq;

    void init(NativeRoundManager* r, AudioEngine* a) {
        round = r; audio = a;
        // Подписываемся на изменения HP от NativeRoundManager
        round->onHealthChanged = [this](int p, int d) {
            scheduleDisplayUpdate(p, d, false, true);
        };
    }

    void loadSFX(AudioEngine& aud) {
        sfx_beep      = aud.loadSFX("content/audio/hp_beep.wav");
        sfx_noise     = aud.loadSFX("content/audio/hp_noise.wav");
        sfx_bootup    = aud.loadSFX("content/audio/hp_bootup.wav");
        sfx_truedeath = aud.loadSFX("content/audio/truedeath.wav");
    }

    void process(float dt) {
        currentSeq.update(dt);
    }

    // -------------------------------------------------------
    // Первый показ счётчика (аналог Bootup())
    // -------------------------------------------------------
    void bootup() {
        if (audio) audio->playSFX(sfx_bootup);
        visible = true;
        updateDisplay();

        currentSeq = Sequence();
        currentSeq.thenWait(0.85f);
        currentSeq.thenCall([this]() {
            if (audio) audio->playSFX(sfx_beep);
        });
        currentSeq.start();
    }

    // -------------------------------------------------------
    // Показ + звук при изменении HP  (аналог UpdateDisplayRoutine)
    // -------------------------------------------------------
    void scheduleDisplayUpdate(int newPlayerHP, int newDealerHP, bool raised, bool goHome) {
        currentSeq = Sequence();
        currentSeq.thenWait(0.8f); // камера едет к counter
        currentSeq.thenCall([this, newPlayerHP, newDealerHP, raised]() {
            updateDisplay();
            if (audio) {
                if (raised) audio->playSFX(sfx_beep);
                else        audio->playSFX(sfx_noise);
            }
            // Финальный батч + HP <= 2 → truedeath звук
            if (round && round->currentBatchIndex == 2 && !round->endless) {
                if ((newPlayerHP <= 2 || newDealerHP <= 2) && audio)
                    audio->playSFX(sfx_truedeath);
            }
        });
        currentSeq.thenWait(0.7f); // возврат камеры
        currentSeq.start();
    }

    // -------------------------------------------------------
    // Обновляет данные для рендера
    // -------------------------------------------------------
    void updateDisplay() {
        if (!round || !onDisplayUpdate) return;
        int maxHP = 5; // запас
        if (!round->roundArray.empty())
            maxHP = round->roundArray[round->currentRound].startingHealth;

        onDisplayUpdate(round->health.player, round->health.dealer, maxHP);

        // Мигание последней единицы HP
        bool pFlicker = (round->health.player == 1);
        bool dFlicker = (round->health.dealer == 1);
        if (onFlicker) onFlicker(pFlicker, dFlicker);
    }

    void disable() {
        visible = false;
        if (onDisplayUpdate) onDisplayUpdate(0, 0, 0); // очищаем HUD
    }

    void enable() { visible = true; }

    // -------------------------------------------------------
    // Простая версия обновления для сигаретного лечения
    // аналог UpdateDisplayRoutineCigarette_Player/Enemy
    // -------------------------------------------------------
    void updateForHeal(bool isPlayer) {
        int maxHP = round->roundArray[round->currentRound].startingHealth;
        if (isPlayer) {
            round->health.player = std::min(maxHP, round->health.player + 1);
        } else {
            round->health.dealer = std::min(maxHP, round->health.dealer + 1);
        }
        scheduleDisplayUpdate(round->health.player, round->health.dealer, true, !isPlayer);
    }
};
