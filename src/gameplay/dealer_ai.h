#pragma once

#include <string>
#include <vector>
#include <random>
#include "../core/sequence.h"
#include "../audio/audio_engine.h"
#include "shell_manager.h"
#include "round_manager.h"

// Аналог DealerIntelligence.gd
// "Although the class name suggests that the dealer has intelligence,
//  contrary to those this one is not. Here there is no intelligence.
//  Only layers, heaps and clumps of spaghetti jumble code."

enum class DealerTarget { NONE, SELF, PLAYER };

class DealerAI {
public:
    NativeRoundManager*  round  = nullptr;
    ShellManager*  shells = nullptr;
    AudioEngine*   audio  = nullptr;
    
    // Знание дилера о патронах
    std::vector<bool> knownShells; // true = дилер знает что это за патрон
    ShellType         knownNextShell = ShellType::BLANK;
    bool              dealerKnowsShell = false;
    
    // Состояние хода
    bool   mainLoopFinished = false;
    bool   usingHandsaw = false;
    bool   usingMedicine = false;
    bool   dealerAboutToBreakFree = false;
    bool   dealerCanGoAgain = false;
    bool   dealerHoldingShotgun = false;
    bool   dealerUsedItem = false;
    
    // Инвентарь дилера (строки совпадают с NativeItemManager)
    std::vector<std::string> itemArray;
    
    // SFX
    int sfx_handcrack = -1;
    int sfx_checkCuffs = -1;
    int sfx_breakCuffs = -1;
    
    Sequence currentSeq;
    
    void init(NativeRoundManager* r, ShellManager* s, AudioEngine* a) {
        round = r; shells = s; audio = a;
    }
    
    void process(float dt) {
        currentSeq.update(dt);
    }
    
    // === Начало хода дилера ===
    void beginTurn() {
        mainLoopFinished = false;
        usingHandsaw = false;
        usingMedicine = false;
        dealerUsedItem = false;
        dealerHoldingShotgun = false;
        makeChoice();
    }
    
    // === Главное решение дилера (аналог DealerChoice) ===
    void makeChoice() {
        if (shells->isEmpty()) {
            round->advanceRound();
            return;
        }
        
        // Если только 1 патрон — дилер знает его
        if (shells->totalRemaining() == 1) {
            dealerKnowsShell = true;
            knownNextShell = shells->peekNext()->type;
        }
        
        std::string wantToUse = decideItem();
        
        if (!wantToUse.empty()) {
            // Дилер использует предмет
            currentSeq = Sequence();
            currentSeq.thenWait(0.5f);
            currentSeq.thenCall([this, wantToUse]() {
                applyDealerItem(wantToUse);
            });
            currentSeq.start();
        } else {
            // Дилер стреляет
            currentSeq = Sequence();
            currentSeq.thenWait(0.5f);
            currentSeq.thenCall([this]() { grabShotgun(); });
            currentSeq.thenWait(1.0f);
            currentSeq.thenCall([this]() {
                DealerTarget t = chooseTarget();
                shoot(t);
            });
            currentSeq.start();
        }
    }
    
    // === Логика выбора предмета (перевод DealerChoice if-chain) ===
    std::string decideItem() {
        bool hasCigs = hasItem("cigarettes");
        bool hasHandsaw = hasItem("handsaw");
        
        for (auto& item : itemArray) {
            // Лупа — увидеть следующий патрон
            if (item == "magnifying glass" && !dealerKnowsShell && shells->totalRemaining() > 1) {
                dealerKnowsShell = true;
                knownNextShell = shells->peekNext()->type;
                if (knownNextShell == ShellType::LIVE) 
                    ; // цель = игрок
                return "magnifying glass";
            }
            // Сигареты — лечиться если HP неполный
            if (item == "cigarettes" && round->health.dealer < round->roundArray[round->currentRound].startingHealth) {
                return "cigarettes";
            }
            // Просроченные таблетки
            if (item == "expired medicine" && !hasCigs && !usingMedicine
                && round->health.dealer < round->roundArray[round->currentRound].startingHealth
                && round->health.dealer > 1) {
                usingMedicine = true;
                return "expired medicine";
            }
            // Пиво — выбросить патрон если не знаем что там или знаем что пустой
            if (item == "beer" && knownNextShell != ShellType::LIVE && shells->totalRemaining() > 1) {
                return "beer";
            }
            // Наручники — сковать игрока
            if (item == "handcuffs" && !round->playerCuffed && shells->totalRemaining() > 1) {
                round->playerCuffed = true;
                return "handcuffs";
            }
            // Пила — если знает что LIVE, удвоить урон
            if (item == "handsaw" && !round->barrelSawedOff && dealerKnowsShell && knownNextShell == ShellType::LIVE) {
                usingHandsaw = true;
                round->barrelSawedOff = true;
                round->currentShotgunDamage = 2;
                return "handsaw";
            }
            // Инвертор — если BLANK → превратить в LIVE и выстрелить в игрока
            if (item == "inverter" && dealerKnowsShell && knownNextShell == ShellType::BLANK) {
                knownNextShell = ShellType::LIVE;
                // В реальном инверторе нужно мутировать первый патрон очереди
                return "inverter";
            }
        }
        
        // Монетка — может пилой убить, если не знал что вылетит
        if (!usingHandsaw && hasHandsaw && !round->barrelSawedOff && knownNextShell != ShellType::BLANK) {
            if (coinFlip() == 1) {
                usingHandsaw = true;
                round->barrelSawedOff = true;
                round->currentShotgunDamage = 2;
                return "handsaw";
            }
        }
        
        return ""; // No item to use → стреляем
    }
    
    // === Выстрел дилера ===
    void shoot(DealerTarget target) {
        if (shells->isEmpty()) return;
        
        Shell shot = shells->consumeNext();
        bool live = (shot.type == ShellType::LIVE);
        
        if (target == DealerTarget::SELF) {
            if (live) {
                // Дилер ранит себя
                round->applyDamage(false, round->currentShotgunDamage);
                dealerCanGoAgain = false;
            } else {
                // Холостой в себя → ход снова у дилера
                dealerCanGoAgain = true;
            }
        } else {
            if (live) {
                round->applyDamage(true, round->currentShotgunDamage);
            }
            dealerCanGoAgain = false;
        }
        
        round->currentShotgunDamage = 1; // сброс пилы
        
        // После выстрела завершаем ход
        currentSeq = Sequence();
        currentSeq.thenWait(2.1f); // Время анимации выстрела
        currentSeq.thenCall([this]() { endTurn(); });
        currentSeq.start();
    }
    
    void endTurn() {
        if (dealerCanGoAgain && !shells->isEmpty()) {
            beginTurn();
        } else {
            round->endTurn(true); // Передаём ход игроку
        }
    }
    
    // === Утилиты ===
    bool hasItem(const std::string& name) const {
        for (auto& it : itemArray)
            if (it == name) return true;
        return false;
    }
    
    void removeItem(const std::string& name) {
        for (auto it = itemArray.begin(); it != itemArray.end(); ++it) {
            if (*it == name) { itemArray.erase(it); return; }
        }
    }
    
    void applyDealerItem(const std::string& item) {
        removeItem(item);
        // Продолжаем с этим же ходом (рекурсия через Sequence)
        currentSeq = Sequence();
        currentSeq.thenWait(0.8f);
        currentSeq.thenCall([this]() { makeChoice(); });
        currentSeq.start();
    }
    
    // Видит ли дилер что следующий патрон известен
    bool figureOutShell() const {
        if (shells->isEmpty()) return false;
        if (!knownShells.empty() && knownShells[shells->currentIndex]) return true;
        
        int live  = shells->liveCount();
        int blank = shells->blankCount();
        
        if (live == 0 || blank == 0) return true;
        
        // Проверям по известным ячейкам
        int kl = live, kb = blank;
        for (int i = shells->currentIndex; i < (int)shells->sequence.size(); i++) {
            if (i < (int)knownShells.size() && knownShells[i]) {
                if (shells->sequence[i].type == ShellType::LIVE) kl--;
                else kb--;
            }
        }
        return (kl == 0 || kb == 0);
    }
    
    DealerTarget chooseTarget() {
        if (!dealerKnowsShell) {
            int r = coinFlip();
            return (r == 0) ? DealerTarget::SELF : DealerTarget::PLAYER;
        }
        if (knownNextShell == ShellType::LIVE) return DealerTarget::PLAYER;
        return DealerTarget::SELF;
    }
    
    void grabShotgun() {
        dealerHoldingShotgun = true;
    }
    
    int coinFlip() {
        if (!round->endless) {
            std::random_device rd;
            std::mt19937 rng(rd());
            std::uniform_int_distribution<int> dist(0, 1);
            return dist(rng);
        } else {
            int live  = shells->liveCount();
            int blank = shells->blankCount();
            if (live == blank) {
                std::random_device rd;
                std::mt19937 rng(rd());
                return std::uniform_int_distribution<int>(0,1)(rng);
            }
            return (live > blank) ? 1 : 0;
        }
    }
    
    void syncKnownShells() {
        knownShells.assign(shells->sequence.size(), false);
    }
};
