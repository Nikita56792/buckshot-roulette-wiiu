#pragma once

#include <vector>
#include <string>
#include <functional>
#include "../core/sequence.h"
#include "../audio/audio_engine.h"
#include "shell_manager.h"
#include "global_vars.h"

// Данные одного раунда (аналог RoundClass.gd ресурса)
struct RoundData {
    int  roundIndex = 0;
    int  startingHealth = 3;           // -1 = random (2..4)
    int  amountLive = 2;
    int  amountBlank = 2;
    int  numberOfItemsToGrab = 0;
    bool usingItems = false;
    bool shufflingArray = false;       // перемешивать очередь
    bool insertingInRandomOrder = false;
    bool bootingUpCounter = true;      // показывать HP counter при старте
    bool showingIndicator = true;      // показывать круглый индикатор
    bool hasIntroductoryText = false;  // первый раунд первой сессии
    int  indicatorNumber = 0;          // индекс позиции индикатора
};

// Состояние здоровья
struct Health {
    int player = 3;
    int dealer = 3;
    
    bool playerDead() const { return player <= 0; }
    bool dealerDead() const { return dealer <= 0; }
};

// Возможные состояния хода
enum class TurnState {
    IDLE,
    LOADING_SHELLS,
    PLAYER_TURN,
    DEALER_TURN,
    BETWEEN_ROUNDS,
    GAME_OVER_WIN,
    GAME_OVER_LOSE,
};

// Аналог NativeRoundManager.gd — главная state machine игры
class NativeRoundManager {
public:
    // Ссылки на подсистемы (заполняются при инициализации)
    ShellManager*   shells = nullptr;
    AudioEngine*    audio  = nullptr;
    
    // Данные раундов (загружаются из game data / GlobalVars)
    std::vector<RoundData> roundArray;
    int currentRound = 0;
    int currentBatchIndex = 0;     // 0 = раунд 1, 1 = раунд 2, 2 = финал
    
    // Состояние игры
    Health health;
    TurnState state = TurnState::IDLE;
    bool playerCuffed = false;
    bool dealerCuffed = false;
    bool playerAboutToBreakFree = false;
    bool barrelSawedOff = false;
    int  currentShotgunDamage = 1;
    bool dealerAtTable = false;
    bool dealerHasGreeted = false;
    bool endless = false;
    
    // Звуки
    int sfx_roundHum = -1;
    int sfx_roundShutdown = -1;
    int sfx_winner = -1;
    
    Sequence currentSeq; // Текущая выполняемая последовательность
    
    // Callback'и для внешних систем (вместо Godot signals)
    std::function<void()>          onPlayerTurnBegin;
    std::function<void()>          onDealerTurnBegin;
    std::function<void(bool win)>  onGameOver;
    std::function<void(int, int)>  onHealthChanged; // (player, dealer)
    
    void init(ShellManager* s, AudioEngine* a) {
        shells = s;
        audio = a;
        setupDefaultRounds();
    }
    
    void process(float dt) {
        currentSeq.update(dt);
    }
    
    // === StartGame (аналог MainBatchSetup) ===
    void beginGame() {
        currentRound = 0;
        currentBatchIndex = GlobalVars::get().currentBatchIndex;
        health.player = roundArray[0].startingHealth;
        health.dealer = roundArray[0].startingHealth;
        
        if (onHealthChanged) onHealthChanged(health.player, health.dealer);
        
        beginRound();
    }
    
    // === Начало раунда (аналог StartRound) ===  
    void beginRound() {
        state = TurnState::LOADING_SHELLS;
        auto& rd = roundArray[currentRound];
        
        shells->spawnShells(rd.amountLive, rd.amountBlank, rd.shufflingArray);
        
        currentSeq = Sequence();
        shells->buildLoadingSequence(currentSeq, *audio, 
            rd.amountLive + rd.amountBlank, shells->speedLoading);
        shells->buildIndicatorSequence(currentSeq, *audio);
        
        currentSeq.thenCall([this]() {
            beginPlayerTurn();
        });
        currentSeq.start();
    }
    
    // === Ход игрока ===
    void beginPlayerTurn() {
        if (playerCuffed) {
            // Игрок закован — пропускаем ход
            if (!playerAboutToBreakFree) {
                playerAboutToBreakFree = true;
                currentSeq = Sequence();
                currentSeq.thenWait(1.4f);
                currentSeq.thenCall([this]() { beginDealerTurn(); });
                currentSeq.start();
            } else {
                playerCuffed = false;
                playerAboutToBreakFree = false;
                // Анимация освобождения — потом продолжаем
                currentSeq = Sequence();
                currentSeq.thenWait(1.4f);
                currentSeq.thenCall([this]() { enablePlayerInteraction(); });
                currentSeq.start();
            }
            return;
        }
        
        state = TurnState::PLAYER_TURN;
        if (onPlayerTurnBegin) onPlayerTurnBegin();
        enablePlayerInteraction();
    }
    
    void enablePlayerInteraction() {
        // Разрешаем курсор и кнопки
        state = TurnState::PLAYER_TURN;
        if (onPlayerTurnBegin) onPlayerTurnBegin();
    }
    
    // === Ход дилера ===
    void beginDealerTurn() {
        state = TurnState::DEALER_TURN;
        if (dealerCuffed) {
            // Дилер закован — проверяем наручники
            currentSeq = Sequence();
            currentSeq.thenWait(1.8f);
            currentSeq.thenCall([this]() {
                dealerCuffed = false;
                beginPlayerTurn();
            });
            currentSeq.start();
            return;
        }
        
        if (onDealerTurnBegin) onDealerTurnBegin();
    }
    
    // === Завершение хода (аналог EndTurn) ===
    void endTurn(bool playerGoesAgain) {
        // Восстановить ствол (если был отпилен)
        auto afterBarrel = [this, playerGoesAgain]() {
            if (shells->isEmpty()) {
                // Магазин пуст → следующий раунд
                advanceRound();
            } else {
                if (playerGoesAgain) {
                    beginPlayerTurn();
                } else {
                    beginDealerTurn();
                }
            }
        };
        
        if (barrelSawedOff) {
            currentShotgunDamage = 1;
            barrelSawedOff = false;
            currentSeq = Sequence();
            currentSeq.thenWait(0.6f);
            currentSeq.thenCall(afterBarrel);
            currentSeq.start();
        } else {
            afterBarrel();
        }
    }
    
    // === Нанесение урона ===
    bool applyDamage(bool toPlayer, int dmg) {
        if (toPlayer) health.player = std::max(0, health.player - dmg);
        else          health.dealer = std::max(0, health.dealer - dmg);
        
        if (onHealthChanged) onHealthChanged(health.player, health.dealer);
        
        if (health.playerDead()) {
            currentSeq = Sequence();
            currentSeq.thenWait(0.8f);
            currentSeq.thenCall([this]() {
                state = TurnState::GAME_OVER_LOSE;
                if (onGameOver) onGameOver(false);
            });
            currentSeq.start();
            return true;
        }
        if (health.dealerDead()) {
            currentSeq = Sequence();
            currentSeq.thenWait(0.8f);
            currentSeq.thenCall([this]() { advanceBatch(); });
            currentSeq.start();
            return true;
        }
        return false;
    }
    
public:
    // Публичный — вызывается из DealerAI при пустом магазине
    void advanceRound() {
        state = TurnState::BETWEEN_ROUNDS;
        int nextRound = currentRound + 1;
        if (nextRound < (int)roundArray.size()) {
            currentRound = nextRound;
            // Сброс наручников и следующий раунд
            playerCuffed = false;
            dealerCuffed = false;
            barrelSawedOff = false;
            currentShotgunDamage = 1;
            beginRound();
        } else {
            advanceBatch();
        }
    }
    
    void advanceBatch() {
        currentBatchIndex++;
        GlobalVars::get().currentBatchIndex = currentBatchIndex;
        
        if (currentBatchIndex >= 3) {
            // Игрок победил!
            state = TurnState::GAME_OVER_WIN;
            if (onGameOver) onGameOver(true);
        } else {
            // Следующая группа раундов
            currentSeq = Sequence();
            currentSeq.thenWait(2.0f);
            currentSeq.thenCall([this]() {
                setupDefaultRounds(); // перезагрузить данные раундов для следующего батча
                currentRound = 0;
                beginRound();
            });
            currentSeq.start();
        }
    }
    
    // Создаем стандартные раунды, как в оригинале (3 батча × 4 сегмента)
    // В финальной версии они должны читаться из файла данных
    void setupDefaultRounds() {
        roundArray.clear();
        
        // Батч 0 (Batch Index 0 — первый сет)
        if (currentBatchIndex == 0) {
            roundArray.push_back({0, 2, 2, 3, 2, true, false, false, true, true, true, 0});
            roundArray.push_back({1, 3, 3, 4, 4, true, false, false, false, true, false, 1});
            roundArray.push_back({2, 3, 4, 5, 4, true, true, false, false, true, false, 2});
        }
        // Батч 1
        else if (currentBatchIndex == 1) {
            roundArray.push_back({0, 3, 3, 4, 4, true, true, false, false, true, false, 3});
            roundArray.push_back({1, 4, 4, 5, 5, true, true, true,  false, true, false, 4});
            roundArray.push_back({2, 4, 4, 6, 6, true, true, true,  false, true, false, 5});
        }
        // Батч 2 — Финал
        else {
            roundArray.push_back({0, 4, 4, 6, 6, true,  true,  true, false, true, false, 6});
            roundArray.push_back({1, 5, 5, 7, 6, true,  true,  true, false, true, false, 7});
            roundArray.push_back({2, 5, 6, 8, 6, true,  true,  true, false, true, false, 8});
        }
        
        // HP для первого раунда батча
        if (!roundArray.empty()) {
            health.player = roundArray[0].startingHealth;
            health.dealer = roundArray[0].startingHealth;
        }
    }
};
