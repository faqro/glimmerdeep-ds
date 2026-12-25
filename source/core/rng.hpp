#pragma once
#include <cstdint>
#include <ctime>
#include <algorithm>

class SeededRandom {
public:
    explicit SeededRandom(uint32_t seed) : state_(seed ? seed : 0x6d2b79f5u) {}

    // Exact Mulberry32 matching SeededGenerator.ts next() in [0, 1)
    double next() {
        uint32_t t = (state_ += 0x6D2B79F5u);
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        uint32_t res = t ^ (t >> 14);
        return (double)res / 4294967296.0;
    }

    uint32_t nextU32() {
        uint32_t t = (state_ += 0x6D2B79F5u);
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return t ^ (t >> 14);
    }

    // Always consumes one value, like SeededRandom.int (even when min == max)
    // floor(next() * n) == (res * n) >> 32 exactly (res / 2^32 is exact in a double), so the hot integer helpers avoid soft-float.
    int range(int minIncl, int maxIncl) {
        const int n = maxIncl - minIncl + 1;
        if (n <= 0) return (int)(next() * (double)n) + minIncl;
        return (int)(((uint64_t)nextU32() * (uint32_t)n) >> 32) + minIncl;
    }

    bool chance(double prob) {
        return next() < prob;
    }

    bool chance(int num, int den) {
        if (den <= 0) return false;
        return next() < ((double)num / (double)den);
    }

    template <typename T>
    void shuffle(T* arr, int count) {
        for (int i = count - 1; i > 0; i--) {
            int j = (int)(((uint64_t)nextU32() * (uint32_t)(i + 1)) >> 32);
            std::swap(arr[i], arr[j]);
        }
    }

    template <typename T, size_t N>
    const T& pick(const T (&arr)[N], int count = (int)N) {
        int c = count > 0 ? count : 1;
        return arr[(int)(((uint64_t)nextU32() * (uint32_t)c) >> 32)];
    }

private:
    uint32_t state_;
};

// JS multiplies these as doubles (no 32-bit wrap), so large factors such as the daily
// seed's 0x9e3779b9 lose low bits to double rounding; replicate that for exact parity.
inline uint32_t jsMulToU32(uint32_t a, uint32_t k) {
    double p = (double)a * (double)k;
    return (uint32_t)(uint64_t)p;
}

inline uint32_t deriveSeed(uint32_t baseSeed, int a, int b = 0) {
    uint32_t h = baseSeed ^ jsMulToU32((uint32_t)a, 374761393u) ^ jsMulToU32((uint32_t)b, 668265263u);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

inline uint32_t getDailyDateNum() {
    std::time_t now = std::time(nullptr);
    std::tm* tm = std::localtime(&now);
    return tm
        ? (uint32_t)((tm->tm_year + 1900) * 10000 + (tm->tm_mon + 1) * 100 + tm->tm_mday)
        : 20260101u;
}

inline uint32_t getSeedForDate(uint32_t dateNum, int levelIndex = 0) {
    return deriveSeed(dateNum, levelIndex + 1, (int)0x9e3779b9u);
}

inline uint32_t getDailySeed(int levelIndex = 0) {
    return getSeedForDate(getDailyDateNum(), levelIndex);
}
