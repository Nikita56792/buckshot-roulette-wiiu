#pragma once

#include <string>
#include <vector>
#include <random>
#include <algorithm>
#include <functional>
#include "../core/sequence.h"
#include "../audio/audio_engine.h"
#include "shell_manager.h"
#include "round_manager.h"

// =========================================================
// Лимиты предметов (аналог AmountResource.gd / Amounts.gd)
// =========================================================
struct ItemLimit {
    std::string name;
    int maxPerPlayer;   // max_per_player
    int maxOnTable;     // max_on_table
    int countPlayer = 0; // сколько у игрока сейчас
    int countDealer = 0; // сколько у дилера сейчас
    bool inGame = true;
};

// =========================================================
// Слот предмета на столе
// =========================================================
struct ItemSlot {
    std::string name;   // "handsaw", "beer", etc.
    bool isPlayerSide;
    int gridIndex;      // 0..7
    bool used = false;
};

// =========================================================
// NativeItemManager — перевод NativeItemManager.gd
// Управляет инвентарём игрока и дилера, раздачей и применением
// =========================================================
class NativeItemManager {
public:
    NativeRoundManager*  round  = nullptr;
    ShellManager*  shells = nullptr;
    AudioEngine*   audio  = nullptr;

    // Слоты предметов на столе (макс 8 игрок + 8 дилер)
    std::vector<ItemSlot> playerItems;
    std::vector<ItemSlot> dealerItems;

    // Счётчики
    int grabbedByPlayer = 0;
    int grabbedByDealer = 0;
    bool newBatchHasBegun = false;

    // Лимиты предметов для текущего раунда
    std::vector<ItemLimit> limits = {
        {"handsaw",         2, 32, 0, 0, true},
        {"magnifying glass",2, 32, 0, 0, true},
        {"handcuffs",       1,  1, 0, 0, true},
        {"cigarettes",      1, 32, 0, 0, true},
        {"beer",            8, 32, 0, 0, true},
        {"burner phone",    8, 32, 0, 0, true},
        {"adrenaline",      4, 32, 0, 0, true},
        {"inverter",        4, 32, 0, 0, true},
        {"remote",          1,  2, 0, 0, true},
        {"expired medicine",8, 32, 0, 0, true},
    };

    // Callback'и
    std::function<void()> onItemGrabBegin;
    std::function<void()> onItemGrabEnd;
    std::function<void(const std::string&, bool)> onItemUsed; // имя, isPlayer

    // SFX
    int sfx_grab   = -1;
    int sfx_place  = -1;
    int sfx_beer   = -1;
    int sfx_cigs   = -1;
    int sfx_saw    = -1;
    int sfx_glass  = -1;
    int sfx_cuffs  = -1;
    int sfx_phone  = -1;
    int sfx_adrena = -1;
    int sfx_invert = -1;

    Sequence currentSeq;

    void init(NativeRoundManager* r, ShellManager* s, AudioEngine* a) {
        round = r; shells = s; audio = a;
    }

    void loadSFX(AudioEngine& aud) {
        sfx_grab   = aud.loadSFX("content/audio/item_grab.wav");
        sfx_place  = aud.loadSFX("content/audio/item_place.wav");
        sfx_beer   = aud.loadSFX("content/audio/beer_rack.wav");
        sfx_cigs   = aud.loadSFX("content/audio/cigarettes_light.wav");
        sfx_saw    = aud.loadSFX("content/audio/handsaw.wav");
        sfx_glass  = aud.loadSFX("content/audio/magnifying_glass.wav");
        sfx_cuffs  = aud.loadSFX("content/audio/handcuffs.wav");
        sfx_phone  = aud.loadSFX("content/audio/burner_phone.wav");
        sfx_adrena = aud.loadSFX("content/audio/adrenaline.wav");
        sfx_invert = aud.loadSFX("content/audio/inverter.wav");
    }

    void process(float dt) {
        currentSeq.update(dt);
    }

    // -------------------------------------------------------
    // Сброс лимитов для нового батча
    // -------------------------------------------------------
    void resetLimits(const std::vector<ItemLimit>& newLimits) {
        limits = newLimits;
    }

    void resetCounts() {
        for (auto& l : limits) { l.countPlayer = 0; l.countDealer = 0; }
        playerItems.clear();
        dealerItems.clear();
        grabbedByPlayer = 0;
        grabbedByDealer = 0;
    }

    // -------------------------------------------------------
    // Раздача предметов игроку (аналог GrabItem × N)
    // -------------------------------------------------------
    void distributeItems(int count, bool forPlayer) {
        std::mt19937 rng{std::random_device{}()};

        int& grabbed = forPlayer ? grabbedByPlayer : grabbedByDealer;
        auto& inv    = forPlayer ? playerItems     : dealerItems;

        for (int i = 0; i < count; i++) {
            if ((int)inv.size() >= 8) break;

            // Доступные предметы (не превышен лимит, in_game)
            std::vector<std::string> available;
            for (auto& lim : limits) {
                if (!lim.inGame) continue;
                int used = forPlayer ? lim.countPlayer : lim.countDealer;
                if (used < lim.maxPerPlayer) available.push_back(lim.name);
            }
            // Убираем пилу в первом раунде с HP=2
            if (round->currentRound == 0 && !round->roundArray.empty()
                && round->roundArray[0].startingHealth == 2) {
                available.erase(std::remove(available.begin(), available.end(), "handsaw"), available.end());
            }
            if (available.empty()) break;

            // Случайный выбор
            std::uniform_int_distribution<int> dist(0, (int)available.size()-1);
            std::string chosen = available[dist(rng)];

            // Инкремент счётчика
            for (auto& lim : limits) {
                if (lim.name == chosen) {
                    if (forPlayer) lim.countPlayer++; else lim.countDealer++;
                    break;
                }
            }

            ItemSlot slot;
            slot.name = chosen;
            slot.isPlayerSide = forPlayer;
            slot.gridIndex = (int)inv.size();
            inv.push_back(slot);
            grabbed++;

            if (audio) audio->playSFX(sfx_grab);
        }
    }

    // -------------------------------------------------------
    // Применение предмета игроком (аналог ItemInteraction.gd)
    // -------------------------------------------------------
    bool playerUseItem(const std::string& name) {
        for (int i = 0; i < (int)playerItems.size(); i++) {
            if (playerItems[i].name == name && !playerItems[i].used) {
                playerItems[i].used = true;
                applyItem(name, true);
                if (onItemUsed) onItemUsed(name, true);
                return true;
            }
        }
        return false;
    }

    // -------------------------------------------------------
    // Применение предмета дилером
    // -------------------------------------------------------
    bool dealerUseItem(const std::string& name) {
        for (int i = 0; i < (int)dealerItems.size(); i++) {
            if (dealerItems[i].name == name && !dealerItems[i].used) {
                dealerItems[i].used = true;
                applyItem(name, false);
                if (onItemUsed) onItemUsed(name, false);
                return true;
            }
        }
        return false;
    }

    // -------------------------------------------------------
    // Вся игровая логика предметов
    // (аналог ItemInteraction.gd + NativeItemManager использование каждого предмета)
    // -------------------------------------------------------
    void applyItem(const std::string& name, bool byPlayer) {
        if (name == "handsaw") {
            // Удваивает урон следующего выстрела
            if (!round->barrelSawedOff) {
                round->barrelSawedOff = true;
                round->currentShotgunDamage = 2;
                if (audio) audio->playSFX(sfx_saw);
            }
        }
        else if (name == "magnifying glass") {
            // Показывает следующий патрон
            if (!shells->isEmpty()) {
                Shell* s = shells->peekNext();
                // В реальной игре показываем текстуру/диалог
                // Здесь помечаем что игрок/дилер знает следующий патрон
                if (byPlayer) {
                    // playerKnowsNextShell = true; (добавится в NativeShotgunShooting)
                }
                if (audio) audio->playSFX(sfx_glass);
            }
        }
        else if (name == "handcuffs") {
            // Следующий ход оппонента пропускается
            if (byPlayer) {
                round->dealerCuffed = true;
            } else {
                round->playerCuffed = true;
            }
            if (audio) audio->playSFX(sfx_cuffs);
        }
        else if (name == "cigarettes") {
            // +1 HP (не выше макс)
            if (byPlayer) {
                int maxHP = round->roundArray[round->currentRound].startingHealth;
                round->health.player = std::min(maxHP, round->health.player + 1);
            } else {
                int maxHP = round->roundArray[round->currentRound].startingHealth;
                round->health.dealer = std::min(maxHP, round->health.dealer + 1);
            }
            if (round->onHealthChanged)
                round->onHealthChanged(round->health.player, round->health.dealer);
            if (audio) audio->playSFX(sfx_cigs);
        }
        else if (name == "beer") {
            // Выброс текущего патрона из магазина
            if (!shells->isEmpty()) {
                shells->consumeNext(); // выбросить
                if (audio) audio->playSFX(sfx_beer);
            }
        }
        else if (name == "burner phone") {
            // Раскрывает случайный патрон (не первый)
            if (shells->totalRemaining() > 1) {
                std::mt19937 rng{std::random_device{}()};
                std::uniform_int_distribution<int> dist(
                    shells->currentIndex + 1,
                    (int)shells->sequence.size() - 1);
                int revealIdx = dist(rng);
                if (revealIdx < (int)shells->sequence.size()) {
                    shells->sequence[revealIdx].knownToDealer = true;
                    // В реальной игре — показываем UI с позицией и типом
                }
                if (audio) audio->playSFX(sfx_phone);
            }
        }
        else if (name == "adrenaline") {
            // Позволяет украсть предмет дилера
            // Логика воровства реализуется через InteractionManager
            // Здесь просто играем звук
            if (audio) audio->playSFX(sfx_adrena);
        }
        else if (name == "inverter") {
            // Инвертирует следующий патрон
            if (!shells->isEmpty()) {
                Shell* s = shells->peekNext();
                s->type = (s->type == ShellType::LIVE) ? ShellType::BLANK : ShellType::LIVE;
                if (audio) audio->playSFX(sfx_invert);
            }
        }
        else if (name == "remote") {
            // Доп. хранение аттрибута — реализация в FinalizeShooting
            // Здесь просто регистрируем факт
        }
        else if (name == "expired medicine") {
            // 50% шанс: +2 HP или -1 HP
            std::mt19937 rng{std::random_device{}()};
            std::uniform_real_distribution<float> prob(0.0f, 1.0f);
            bool heal = prob(rng) >= 0.5f;
            if (byPlayer) {
                if (heal) {
                    int maxHP = round->roundArray[round->currentRound].startingHealth;
                    round->health.player = std::min(maxHP + 1, round->health.player + 2);
                } else {
                    round->health.player = std::max(0, round->health.player - 1);
                }
            } else {
                if (heal) {
                    int maxHP = round->roundArray[round->currentRound].startingHealth;
                    round->health.dealer = std::min(maxHP + 1, round->health.dealer + 2);
                } else {
                    round->health.dealer = std::max(0, round->health.dealer - 1);
                }
            }
            if (round->onHealthChanged)
                round->onHealthChanged(round->health.player, round->health.dealer);
        }
    }

    // -------------------------------------------------------
    // Список предметов одной стороны (для HUD и AI)
    // -------------------------------------------------------
    std::vector<std::string> getPlayerItemNames() const {
        std::vector<std::string> out;
        for (auto& s : playerItems) if (!s.used) out.push_back(s.name);
        return out;
    }

    std::vector<std::string> getDealerItemNames() const {
        std::vector<std::string> out;
        for (auto& s : dealerItems) if (!s.used) out.push_back(s.name);
        return out;
    }

    // -------------------------------------------------------
    // Очистка стола (между раундами/батчами)
    // -------------------------------------------------------
    void clearTable() {
        playerItems.clear();
        dealerItems.clear();
        grabbedByPlayer = 0;
        grabbedByDealer = 0;
        for (auto& l : limits) { l.countPlayer = 0; l.countDealer = 0; }
    }
};
