#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string_view>

namespace ps4effects
{
    struct Color
    {
        uint8_t r, g, b;
        constexpr bool operator==(const Color&) const = default;
    };
    // First implementation: authored mission atmosphere, not screen readback
    // or guessed health. Conservative brightness; unknown missions use blue.
    constexpr Color MissionColor(std::string_view mission)
    {
        if (mission == "sp_ny_manhattan") return {48, 34, 16};
        if (mission == "sp_ny_harbor") return {12, 40, 56};
        if (mission == "sp_intro") return {30, 20, 44};
        if (mission == "sp_paris" || mission == "sp_paris_ac130") return {20, 44, 32};
        return {16, 28, 48};
    }
    constexpr uint32_t Pack(Color c) { return (uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | c.b; }
    constexpr Color Unpack(uint32_t c) { return {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)}; }
    constexpr Color Step(Color from, Color to)
    {
        const auto channel = [](uint8_t a, uint8_t b) -> uint8_t {
            return a < b ? a + 1 : a > b ? a - 1 : a;
        };
        return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b)};
    }
    inline std::atomic<uint32_t> target{Pack(MissionColor(""))};
    // Publish one coherent timestamp/value pair, never guest pointers across
    // threads. Low word: 1..1001 represents 0..1000 permille; zero is unknown.
    inline std::atomic<uint64_t> healthSample{0};
    inline uint32_t NowMs()
    {
        return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    constexpr Color HealthColor(uint32_t health)
    {
        health = health > 1000 ? 1000 : health;
        // Critical <=25% stays red, 55% is yellow, full health is green.
        if (health <= 250) return {64, 0, 0};
        if (health <= 550) return {64, uint8_t((health - 250) * 52 / 300), 0};
        return {uint8_t((1000 - health) * 64 / 450), 52, 0};
    }
    constexpr bool Fresh(uint64_t sample, uint32_t now)
    {
        return uint32_t(sample) != 0 && uint32_t(now - uint32_t(sample >> 32)) <= 1500;
    }
    inline void NoteHealth(uint32_t permille)
    {
        if (permille > 1000) permille = 1000;
        healthSample.store((uint64_t(NowMs()) << 32) | (permille + 1), std::memory_order_relaxed);
    }
    inline Color Desired(uint32_t now)
    {
        const uint64_t sample = healthSample.load(std::memory_order_relaxed);
        return Fresh(sample, now) ? HealthColor(uint32_t(sample) - 1) :
            Unpack(target.load(std::memory_order_relaxed));
    }
    constexpr Color Approach(Color from, Color to, uint8_t speed)
    {
        const auto channel = [speed](uint8_t a, uint8_t b) -> uint8_t {
            return a < b ? a + (b - a < speed ? b - a : speed) :
                a - (a - b < speed ? a - b : speed);
        };
        return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b)};
    }
    inline void NoteMission(std::string_view name)
    {
        healthSample.store(0, std::memory_order_relaxed);
        target.store(Pack(MissionColor(name)), std::memory_order_relaxed);
    }
}
