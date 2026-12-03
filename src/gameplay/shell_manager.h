#pragma once

#include <vector>
#include <string>
#include <algorithm>
#include <random>
#include "../core/sequence.h"
#include "../audio/audio_engine.h"

// Аналог ShellSpawner.gd + ShellLoader.gd
// Управляет патронным магазином дробовика

enum class ShellType { LIVE, BLANK };

struct Shell {
    ShellType type;
    bool knownToDealer = false; // DealerIntelligence видел ли он этот патрон
};

class ShellManager {
public:
    std::vector<Shell> sequence;      // текущая очередь патронов в дробовике
    int currentIndex = 0;             // индекс следующего патрона

    int dialogueIndex = 0;
    bool speedLoading = false;
    bool skippingShellDescription = false;
    
    // Звуки
    int sfx_loadShell = -1;
    int sfx_latchOpen = -1;
    int sfx_latchClose = -1;
    int sfx_indicatorLive = -1;
    int sfx_indicatorBlank = -1;
    
    void loadSFX(AudioEngine& audio) {
        sfx_loadShell    = audio.loadSFX("content/audio/load_shell.wav");
        sfx_latchOpen    = audio.loadSFX("content/audio/latch_open.wav");
        sfx_latchClose   = audio.loadSFX("content/audio/latch_close.wav");
        sfx_indicatorLive  = audio.loadSFX("content/audio/indicator_live.wav");
        sfx_indicatorBlank = audio.loadSFX("content/audio/indicator_blank.wav");
    }
    
    // Спавн и перемешивание патронов (аналог SpawnShells)
    void spawnShells(int numLive, int numBlank, bool shuffle) {
        sequence.clear();
        currentIndex = 0;
        
        for (int i = 0; i < numLive; i++)  sequence.push_back({ShellType::LIVE,  false});
        for (int i = 0; i < numBlank; i++) sequence.push_back({ShellType::BLANK, false});
        
        if (shuffle) {
            std::random_device rd;
            std::mt19937 rng(rd());
            std::shuffle(sequence.begin(), sequence.end(), rng);
        }
    }
    
    // Взять следующий патрон
    Shell* peekNext() {
        if (currentIndex < (int)sequence.size())
            return &sequence[currentIndex];
        return nullptr;
    }
    
    // Извлечь патрон из ствола
    Shell consumeNext() {
        Shell s = sequence[currentIndex];
        currentIndex++;
        return s;
    }
    
    bool isEmpty() const {
        return currentIndex >= (int)sequence.size();
    }
    
    int liveCount() const {
        int n = 0;
        for (int i = currentIndex; i < (int)sequence.size(); i++)
            if (sequence[i].type == ShellType::LIVE) n++;
        return n;
    }
    
    int blankCount() const {
        int n = 0;
        for (int i = currentIndex; i < (int)sequence.size(); i++)
            if (sequence[i].type == ShellType::BLANK) n++;
        return n;
    }
    
    int totalRemaining() const {
        return (int)sequence.size() - currentIndex;
    }
    
    // Строит Sequence для анимации загрузки патронов (аналог LoadShells + ShellLoader.LoadShells)
    void buildLoadingSequence(Sequence& seq, AudioEngine& audio, int totalShells, bool spedUp) {
        float shellDelay = spedUp ? 0.17f : 0.32f;
        
        // grab shotgun анимация
        seq.thenWait(spedUp ? 0.4f : 0.8f);
        
        // загрузка каждого патрона
        for (int i = 0; i < totalShells; i++) {
            seq.thenCall([&audio, this]() {
                audio.playSFX(sfx_loadShell);
            });
            seq.thenWait(shellDelay);
        }
        
        // rack shotgun
        seq.thenWait(spedUp ? 0.17f : 0.42f);
    }
    
    // Строит Sequence для звуковых индикаторов (pip-pip-pip при показе патронов)
    void buildIndicatorSequence(Sequence& seq, AudioEngine& audio) {
        bool latched = false;
        seq.thenCall([&audio, &latched, this]() {
            latched = !latched;
            audio.playSFX(latched ? sfx_latchOpen : sfx_latchClose);
        });
        seq.thenWait(0.37f);
        
        for (auto& shell : sequence) {
            const ShellType t = shell.type;
            seq.thenCall([&audio, t, this]() {
                if (t == ShellType::BLANK)
                    audio.playSFX(sfx_indicatorBlank);
                else
                    audio.playSFX(sfx_indicatorLive);
            });
            seq.thenWait(0.07f);
        }
    }
};
