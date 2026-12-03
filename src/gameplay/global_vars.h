#pragma once
#include <string>

// Аналог GlobalVariables.gd — синглтон глобального состояния игры
// Доступ через GlobalVars::get()

struct GlobalVars {
    // === Версия ===
    static constexpr const char* VERSION = "v0.3.3 (COMMUNITY)";
    
    // === Игровые флаги ===
    bool musicEnabled = true;
    bool colorblind = false;
    bool usingController = false;
    bool greyscaleDeath = true;
    bool windowed = false;
    std::string language = "EN";
    
    // === Палитра цветов ===
    struct Color4 { float r, g, b, a; };
    Color4 colorLive  = {1.0f, 0.28f, 0.29f, 1.0f};
    Color4 colorBlank = {0.29f, 0.5f,  1.0f,  1.0f};
    Color4 colorblindLive  = {1.0f, 1.0f, 1.0f, 1.0f};
    Color4 colorblindBlank = {0.34f,0.34f,0.34f,1.0f};
    
    // === Состояние текущей игры (runtime) ===
    int currentBatchIndex = 0;  // 0, 1, 2 — три сегмента (раунда-группы)
    bool hasSignedWaiver = false;
    std::string playerName = "PLAYER";
    bool hasReadIntroduction = false;
    bool playerEnteringFromDeath = false;
    bool enteringFromTrueDeath = false;
    bool cutterDialogueRead = false;
    
    bool hasReadItemSwapIntroduction = false;
    bool hasReadItemDistributionIntro = false;
    bool hasReadItemDistributionIntro2 = false;
    int testValue = 0;
    int numberOfDialogueRead = 0;
    bool skippingShellDescription = false;
    bool indicatorShown = false;
    bool seenHint = false;
    bool seenGod = false;
    int stat_shotsFired = 0;
    int stat_shellsEjected = 0;
    int stat_doorsKicked = 0;
    int stat_cigSmoked = 0;
    int stat_beerDrank = 0;
    bool doubleOrNothingUnlocked = false;
    int pillsSelected = 0;

    // === Аудио ===
    float volumeMusic = 1.0f;
    float volumeSFX = 1.0f;
    
    // === Бесконечный режим ===
    bool endlessMode = false;
    int endlessScore = 0;
    int endlessRoundsBeat = 0;
    
    // === Синглтон ===
    static GlobalVars& get() {
        static GlobalVars instance;
        return instance;
    }
    
    // Запрет копирования
    GlobalVars(const GlobalVars&) = delete;
    void operator=(const GlobalVars&) = delete;

private:
    GlobalVars() = default;
};
