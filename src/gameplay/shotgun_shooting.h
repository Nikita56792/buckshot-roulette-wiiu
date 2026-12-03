#pragma once

#include <functional>
#include <string>
#include "../core/sequence.h"
#include "../audio/audio_engine.h"
#include "shell_manager.h"
#include "round_manager.h"
#include "item_manager.h"

// Аналог NativeShotgunShooting.gd — логика выстрела игрока
class NativeShotgunShooting {
public:
    NativeRoundManager* round   = nullptr;
    ShellManager* shells  = nullptr;
    NativeItemManager*  items   = nullptr;
    AudioEngine*  audio   = nullptr;

    bool playerCanGoAgain = false;
    bool playerKnowsNextShell = false;

    // SFX
    int sfx_live    = -1;
    int sfx_blank   = -1;
    int sfx_grab    = -1;  // "player grab shotgun"
    int sfx_eject   = -1;
    int sfx_splatter = -1;

    Sequence currentSeq;

    // Callback для UI/анимаций
    std::function<void(bool isLive, bool toSelf)> onShotFired;
    std::function<void(bool playerGoesAgain)>      onShotFinalized;
    std::function<void()>                          onPlayerPickUpShotgun;

    void init(NativeRoundManager* r, ShellManager* s, NativeItemManager* it, AudioEngine* a) {
        round = r; shells = s; items = it; audio = a;
    }

    void loadSFX(AudioEngine& aud) {
        sfx_live    = aud.loadSFX("content/audio/shoot_live.wav");
        sfx_blank   = aud.loadSFX("content/audio/shoot_blank.wav");
        sfx_eject   = aud.loadSFX("content/audio/eject_shell.wav");
        sfx_splatter = aud.loadSFX("content/audio/blood_splatter.wav");
    }

    void process(float dt) {
        currentSeq.update(dt);
    }

    // -------------------------------------------------------
    // Игрок берёт дробовик (аналог GrabShotgun())
    // Запускает UI выбора: Стрелять в себя / в дилера
    // -------------------------------------------------------
    void grabShotgun() {
        if (onPlayerPickUpShotgun) onPlayerPickUpShotgun();
        // Дальше игра ждёт ввода: ACTION_SHOOT_SELF или ACTION_SHOOT_DEALER
    }

    // -------------------------------------------------------
    // Главный метод выстрела (аналог Shoot(who))
    // -------------------------------------------------------
    void shoot(bool atSelf) {
        if (shells->isEmpty()) return;

        playerCanGoAgain = false;

        currentSeq = Sequence();

        // Задержка анимации поднятия и прицеливания
        currentSeq.thenWait(0.25f);
        // 2 секунды "подъёма" (как в анимации)
        currentSeq.thenWait(2.0f);

        currentSeq.thenCall([this, atSelf]() {
            Shell shot = shells->consumeNext();
            bool live = (shot.type == ShellType::LIVE);

            // Сброс знания о патроне
            playerKnowsNextShell = false;

            // Звук
            if (audio) {
                if (live) audio->playSFX(sfx_live);
                else      audio->playSFX(sfx_blank);
            }

            // Уведомляем об анимациях (вспышка, дым, тряска)
            if (onShotFired) onShotFired(live, atSelf);

            // Урон
            if (live && atSelf) {
                // Игрок стреляет в себя живым патроном
                round->applyDamage(true, round->currentShotgunDamage);
                playerCanGoAgain = false;

            } else if (live && !atSelf) {
                // Игрок стреляет в дилера
                round->applyDamage(false, round->currentShotgunDamage);
                playerCanGoAgain = false;

            } else if (!live && atSelf) {
                // Холостой в себя → игрок ходит снова!
                playerCanGoAgain = true;

            } else {
                // Холостой в дилера → ход переходит
                playerCanGoAgain = false;
            }

            // Сброс пилы после выстрела
            round->currentShotgunDamage = 1;
            round->barrelSawedOff = false;

            // Запускаем фазу извлечения гильзы
            buildEjectPhase(atSelf, live);
        });

        currentSeq.start();
    }

    // -------------------------------------------------------
    // Фаза извлечения гильзы + финализация
    // -------------------------------------------------------
    void buildEjectPhase(bool atSelf, bool wasLive) {
        currentSeq = Sequence();

        // Задержка на анимацию перезарядки
        float ejectDelay = (atSelf && !wasLive) ? 0.85f : 2.0f;
        currentSeq.thenWait(0.3f);

        if (audio) {
            currentSeq.thenCall([this]() { audio->playSFX(sfx_eject); });
        }

        currentSeq.thenWait(ejectDelay);

        currentSeq.thenCall([this]() {
            finalizeShooting(playerCanGoAgain);
        });

        currentSeq.start();
    }

    // -------------------------------------------------------
    // Финализация выстрела (аналог FinalizeShooting)
    // -------------------------------------------------------
    void finalizeShooting(bool canGoAgain) {
        // Дробовик кладётся на стол
        currentSeq = Sequence();

        currentSeq.thenWait(0.6f);
        currentSeq.thenCall([this, canGoAgain]() {
            if (onShotFinalized) onShotFinalized(canGoAgain);

            // Передаём управление NativeRoundManager
            if (round->health.player > 0 && round->health.dealer > 0) {
                round->endTurn(canGoAgain);
            }
            // Если кто-то умер — round->applyDamage уже запустил цепочку смерти
        });

        currentSeq.start();
    }

    // -------------------------------------------------------
    // Воспроизведение звука выстрела (вызывается из анимации)
    // Аналог PlayShootingSound() в Godot
    // -------------------------------------------------------
    void playShootingSound() {
        if (!audio || shells->isEmpty()) {
            if (audio) audio->playSFX(sfx_blank);
            return;
        }
        Shell* next = shells->peekNext();
        if (next && next->type == ShellType::LIVE) {
            audio->playSFX(sfx_live);
        } else {
            audio->playSFX(sfx_blank);
        }
    }
};
