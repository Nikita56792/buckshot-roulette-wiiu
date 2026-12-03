#pragma once

#include <algorithm>
#include <functional>
#include <random>

#include "../math/math.h"

class CameraShakerRuntime {
public:
    std::function<float()> getHOffset;
    std::function<float()> getVOffset;
    std::function<void(float, float)> setOffsets;

    float intensity = 1.0f;
    float duration = 0.3f;
    float shake_timer = 0.0f;
    float initial_h_offset = 0.0f;
    float initial_v_offset = 0.0f;

    void ready() {
        if (!setOffsets) return;
        if (getHOffset) initial_h_offset = getHOffset();
        if (getVOffset) initial_v_offset = getVOffset();
    }

    void Shake() {
        if (!setOffsets) return;
        shake_timer = duration;
    }

    void process(float delta) {
        if (!setOffsets) return;

        if (shake_timer > 0.0f) {
            static std::mt19937 rng(std::random_device{}());
            std::uniform_real_distribution<float> unit(0.0f, 1.0f);

            const float h_offset = unit(rng) * intensity - intensity / 2.0f;
            const float v_offset = unit(rng) * intensity - intensity / 2.0f;
            setOffsets(initial_h_offset + h_offset, initial_v_offset + v_offset);
            shake_timer = std::max(0.0f, shake_timer - delta);
        } else {
            setOffsets(initial_h_offset, initial_v_offset);
        }
    }
};

class ObjectShakerRuntime {
public:
    std::function<Vec3()> getPosition;
    std::function<void(const Vec3&)> setPosition;

    float delay = 0.05f;
    float offset_1 = 0.015f;
    float offset_2 = 0.0f;

    Vec3 originalPos = {0.0f, 0.0f, 0.0f};
    bool shaking = false;

    void StartShaking() {
        if (!getPosition || !setPosition) return;
        originalPos = getPosition();
        shaking = true;
        phase = Phase::RANDOM;
        phaseTimer = safeDelay();
        applyRandomPosition();
    }

    void StopShaking() {
        if (!setPosition) return;
        shaking = false;
        phase = Phase::RANDOM;
        phaseTimer = 0.0f;
        setPosition(originalPos);
    }

    void process(float dt) {
        if (!shaking || !setPosition || !getPosition) return;

        phaseTimer -= dt;
        while (phaseTimer <= 0.0f && shaking) {
            if (phase == Phase::RANDOM) {
                setPosition(originalPos);
                phase = Phase::ORIGINAL;
                phaseTimer += safeDelay();
            } else {
                applyRandomPosition();
                phase = Phase::RANDOM;
                phaseTimer += safeDelay();
            }
        }
    }

private:
    enum class Phase { RANDOM, ORIGINAL };
    Phase phase = Phase::RANDOM;
    float phaseTimer = 0.0f;

    float safeDelay() const {
        return std::max(0.0001f, delay);
    }

    float randomRange(float a, float b) {
        static std::mt19937 rng(std::random_device{}());
        const float lo = std::min(a, b);
        const float hi = std::max(a, b);
        std::uniform_real_distribution<float> dist(lo, hi);
        return dist(rng);
    }

    void applyRandomPosition() {
        const float val = randomRange(offset_1, offset_2);
        const Vec3 cur = getPosition();
        setPosition({cur.x + val, cur.y + val, cur.z + val});
    }
};

class TextShakerRuntime {
public:
    std::function<Vec2()> getPosition;
    std::function<void(const Vec2&)> setPosition;

    float delay = 0.03f;
    float offset1 = 0.0f;
    float offset2 = 1.0f;
    bool looping = false;
    Vec2 origpos = {0.0f, 0.0f};

    void ready() {
        if (!getPosition || !setPosition) return;
        origpos = getPosition();
        looping = true;
        Shake();
    }

    void Shake() {
        if (!looping || !setPosition) return;
        phase = Phase::RANDOM;
        phaseTimer = safeDelay();
        applyRandomPosition();
    }

    void stop() {
        looping = false;
        phaseTimer = 0.0f;
        phase = Phase::RANDOM;
        if (setPosition) {
            setPosition(origpos);
        }
    }

    void process(float dt) {
        if (!looping || !setPosition) return;

        phaseTimer -= dt;
        while (phaseTimer <= 0.0f && looping) {
            if (phase == Phase::RANDOM) {
                setPosition(origpos);
                phase = Phase::ORIGINAL;
                phaseTimer += safeDelay();
            } else {
                applyRandomPosition();
                phase = Phase::RANDOM;
                phaseTimer += safeDelay();
            }
        }
    }

private:
    enum class Phase { RANDOM, ORIGINAL };
    Phase phase = Phase::RANDOM;
    float phaseTimer = 0.0f;

    float safeDelay() const {
        return std::max(0.0001f, delay);
    }

    float randomRange(float a, float b) {
        static std::mt19937 rng(std::random_device{}());
        const float lo = std::min(a, b);
        const float hi = std::max(a, b);
        std::uniform_real_distribution<float> dist(lo, hi);
        return dist(rng);
    }

    void applyRandomPosition() {
        const float randx = randomRange(offset1, offset2);
        const float randy = randomRange(offset1, offset2);
        setPosition({randx, randy});
    }
};
