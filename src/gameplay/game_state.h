#pragma once

#include <functional>
#include "../audio/audio_engine.h"
#include "../input/input_manager.h"
#include "global_vars.h"
#include "shell_manager.h"
#include "round_manager.h"
#include "dealer_ai.h"
#include "item_manager.h"
#include "shotgun_shooting.h"
#include "health_counter.h"

// =========================================================
// GameState — центральная точка сборки всей игровой логики.
// Аналог "main.gd" / корневого узла сцены gameplay.
// Создаётся один раз в main.cpp, живёт всю игровую сессию.
// =========================================================
class GameState {
public:
    // Подсистемы
    ShellManager    shells;
    NativeRoundManager    round;
    DealerAI        dealer;
    NativeItemManager     items;
    NativeShotgunShooting shotgun;
    NativeHealthCounter   hp;

    // Флаги фазы ввода
    bool awaitingPlayerShot   = false;  // true = ждём SHOOT_SELF / SHOOT_DEALER
    bool awaitingItemChoice   = false;  // true = ждём USE_ITEM или CONFIRM
    bool gameRunning          = false;

    std::function<void()> onPlayerTurnBegin;
    std::function<void()> onDealerTurnBegin;
    std::function<void(bool)> onGameOver;

    // -------------------------------------------------------
    // Инициализация — вызывается один раз после создания окна
    // -------------------------------------------------------
    void init(AudioEngine& audio) {
        // Связываем подсистемы
        round.init(&shells, &audio);
        dealer.init(&round, &shells, &audio);
        items.init(&round, &shells, &audio);
        shotgun.init(&round, &shells, &items, &audio);
        hp.init(&round, &audio);

        // Dealer AI получает инвентарь из NativeItemManager
        round.onDealerTurnBegin = [this]() {
            dealer.itemArray = items.getDealerItemNames();
            dealer.syncKnownShells();
            if (onDealerTurnBegin) onDealerTurnBegin();
            dealer.beginTurn();
        };

        // Ход игрока → разблокируем ввод
        round.onPlayerTurnBegin = [this]() {
            awaitingPlayerShot = true;
            awaitingItemChoice = true;
            if (onPlayerTurnBegin) onPlayerTurnBegin();
        };

        // Конец игры
        round.onGameOver = [this](bool win) {
            gameRunning = false;
            awaitingPlayerShot = false;
            awaitingItemChoice = false;
            if (onGameOver) onGameOver(win);
        };

        loadAllSFX(audio);
    }

    // -------------------------------------------------------
    // Начало игры (вызывается из MenuScene при нажатии Start)
    // -------------------------------------------------------
    void startGame() {
        gameRunning = true;
        awaitingPlayerShot = false;
        awaitingItemChoice = false;

        items.resetCounts();
        round.playerCuffed = false;
        round.dealerCuffed = false;
        round.playerAboutToBreakFree = false;
        round.barrelSawedOff = false;
        round.currentShotgunDamage = 1;

        GlobalVars::get().currentBatchIndex = 0;
        round.currentBatchIndex = 0;
        round.setupDefaultRounds();
        round.beginGame();
    }

    // -------------------------------------------------------
    // Главный update — вызывается каждый кадр из SceneManager
    // -------------------------------------------------------
    void update(float dt) {
        round.process(dt);
        dealer.process(dt);
        items.process(dt);
        shotgun.process(dt);
        hp.process(dt);
        shells.speedLoading = (round.currentBatchIndex > 0);
    }

    // -------------------------------------------------------
    // Обработка ввода игрока
    // Вызывается из InputManager на каждый кадр, когда есть новые нажатия
    // -------------------------------------------------------
    void handleInput(const InputState& input) {
        if (!gameRunning) return;

        // --- Выстрел ---
        if (awaitingPlayerShot) {
            if (input.isJustPressed(ACTION_SHOOT_SELF)) {
                awaitingPlayerShot = false;
                awaitingItemChoice = false;
                shotgun.grabShotgun();
                // Небольшая задержка, затем выстрел в себя
                shotgun.shoot(true);
            }
            else if (input.isJustPressed(ACTION_SHOOT_DEALER)) {
                awaitingPlayerShot = false;
                awaitingItemChoice = false;
                shotgun.grabShotgun();
                shotgun.shoot(false);
            }
        }

        // --- Использование предмета ---
        if (awaitingItemChoice && input.isJustPressed(ACTION_USE_ITEM)) {
            // Простейшая логика: используем первый неиспользованный предмет
            // В финальной версии — UI выбора предмета по курсору
            auto available = items.getPlayerItemNames();
            if (!available.empty()) {
                items.playerUseItem(available[0]);
                // Продолжаем ход (не сбрасываем awaitingPlayerShot)
            }
        }
    }

    // -------------------------------------------------------
    // Состояние для HUD
    // -------------------------------------------------------
    int  playerHP()    const { return round.health.player; }
    int  dealerHP()    const { return round.health.dealer; }
    int  shellsLeft()  const { return shells.totalRemaining(); }
    int  liveLeft()    const { return shells.liveCount(); }
    int  blankLeft()   const { return shells.blankCount(); }
    int  blankCount()  const { return shells.blankCount(); } // alias
    bool isPlayerTurn()const { return round.state == TurnState::PLAYER_TURN; }
    bool isDealerTurn()const { return round.state == TurnState::DEALER_TURN; }
    bool isSawedOff()  const { return round.barrelSawedOff; }

private:
    void loadAllSFX(AudioEngine& audio) {
        shells.loadSFX(audio);
        items.loadSFX(audio);
        shotgun.loadSFX(audio);
        hp.loadSFX(audio);
    }
};
