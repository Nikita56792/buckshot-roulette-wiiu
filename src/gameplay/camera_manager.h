#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "../math/math.h"

struct CameraSocketData {
    std::string socketName;
    Vec3 pos = {0.0f, 0.0f, 0.0f};
    Vec3 rot = {0.0f, 0.0f, 0.0f}; // degrees
    float fov = 65.5f;              // degrees
};

class CameraManagerRuntime {
public:
    std::vector<CameraSocketData> socketArray;

    float dur = 0.7f;
    bool isPlayingSound = false;
    bool moving = false;
    float elapsed = 0.0f;

    Vec3 currentPos = {0.0f, 0.0f, 0.0f};
    Vec3 currentRot = {0.0f, 0.0f, 0.0f};
    float currentFov = 65.5f;

    std::string activeSocket;
    int activeIndex = -1;

    Vec3 pos_previous = {0.0f, 0.0f, 0.0f};
    Vec3 rot_previous = {0.0f, 0.0f, 0.0f};

    Vec3 camPos = {0.0f, 0.0f, 0.0f};
    Vec3 camRot = {0.0f, 0.0f, 0.0f};
    float camFov = 65.5f;

    std::function<void(const Vec3& pos, const Vec3& rotDeg, float fovDeg)> onApplyCamera;
    std::function<void(float pitch)> onPanSound;
    std::function<void()> onCutOutBackground;
    std::function<void()> onFadeInBackground;

    void setSockets(const std::vector<CameraSocketData>& sockets) {
        socketArray = sockets;
    }

    bool hasSocket(const std::string& socketName) const {
        for (const auto& s : socketArray) {
            if (s.socketName == socketName) return true;
        }
        return false;
    }

    bool applySocketPose(const std::string& socketName) {
        for (std::size_t i = 0; i < socketArray.size(); ++i) {
            const CameraSocketData& socket = socketArray[i];
            if (socket.socketName != socketName) {
                continue;
            }
            activeSocket = socketName;
            activeIndex = static_cast<int>(i);
            moving = false;
            elapsed = 0.0f;
            currentPos = socket.pos;
            currentRot = socket.rot;
            currentFov = socket.fov;
            applyPose(socket.pos, socket.rot, socket.fov);
            return true;
        }
        return false;
    }

    void process(float dt) {
        LerpMovement(dt);
    }

    void CutOutBackground() {
        if (onCutOutBackground) onCutOutBackground();
    }

    void FadeInBackground() {
        if (onFadeInBackground) onFadeInBackground();
    }

    void BeginLerp(const std::string& lerpName) {
        PanSound();
        activeSocket = lerpName;

        for (std::size_t i = 0; i < socketArray.size(); ++i) {
            if (lerpName == socketArray[i].socketName) {
                activeIndex = static_cast<int>(i);
                currentPos = camPos;
                currentRot = camRot;
                currentFov = camFov;
                elapsed = 0.0f;
                moving = true;
                return;
            }
        }
    }

    void BeginLerpCutSegment() {
        PanSound();
        activeSocket = "dealer cut shotgun";
        for (std::size_t i = 0; i < socketArray.size(); ++i) {
            if (activeSocket == socketArray[i].socketName) {
                activeIndex = static_cast<int>(i);
                currentPos = camPos;
                currentRot = camRot;
                currentFov = camFov;
                elapsed = 0.0f;
                moving = true;
                return;
            }
        }
    }

    void BeginLerpEnemy() {
        PanSound();
        activeSocket = "enemy";
        for (std::size_t i = 0; i < socketArray.size(); ++i) {
            if (activeSocket == socketArray[i].socketName) {
                activeIndex = static_cast<int>(i);
                currentPos = camPos;
                currentRot = camRot;
                currentFov = camFov;
                elapsed = 0.0f;
                moving = true;
                return;
            }
        }
    }

    void SavePrevious() {
        rot_previous = camRot;
        pos_previous = camPos;
    }

private:
    void PanSound() {
        static std::mt19937 rng(std::random_device{}());
        std::uniform_real_distribution<float> pitchDist(0.5f, 1.0f);
        const float pitch = pitchDist(rng);
        if (isPlayingSound && onPanSound) {
            onPanSound(pitch);
        }
    }

    static float clamp01(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    static float godotEase(float x, float curve) {
        x = clamp01(x);
        if (curve > 0.0f) {
            if (curve < 1.0f) {
                return 1.0f - std::pow(1.0f - x, 1.0f / curve);
            }
            return std::pow(x, curve);
        }
        if (curve < 0.0f) {
            if (x < 0.5f) {
                return std::pow(x * 2.0f, -curve) * 0.5f;
            }
            return (1.0f - std::pow((1.0f - x) * 2.0f, -curve)) * 0.5f + 0.5f;
        }
        return 0.0f;
    }

    void LerpMovement(float dt) {
        if (!moving) return;
        if (activeIndex < 0 || activeIndex >= static_cast<int>(socketArray.size())) return;

        elapsed += dt;
        float c = clamp01(elapsed / std::max(0.0001f, dur));
        c = godotEase(c, 0.2f);

        const CameraSocketData& target = socketArray[activeIndex];
        Vec3 pos = vec3_lerp(currentPos, target.pos, c);
        Vec3 rot = vec3_lerp(currentRot, target.rot, c);
        float fov = currentFov + (target.fov - currentFov) * c;
        applyPose(pos, rot, fov);
    }

    void applyPose(const Vec3& pos, const Vec3& rotDeg, float fovDeg) {
        camPos = pos;
        camRot = rotDeg;
        camFov = fovDeg;
        if (onApplyCamera) {
            onApplyCamera(camPos, camRot, camFov);
        }
    }

    const CameraSocketData* findSocket(const std::string& socketName) const {
        for (const auto& s : socketArray) {
            if (s.socketName == socketName) return &s;
        }
        return nullptr;
    }
};
