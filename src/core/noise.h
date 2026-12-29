#pragma once
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

namespace ap {

struct Rng {
    uint64_t s;
    float next() { // xorshift, 0..1
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        return float(s >> 40) / float(1 << 24);
    }
};

inline float hash3(int x, int y, int z) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(z) * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xffffff) / float(0xffffff);
}

// Value noise in 0..1. 3D noise has no seams across UV islands.
inline float noise3(glm::vec3 p) {
    const glm::vec3 i = glm::floor(p);
    glm::vec3 f = p - i;
    f = f * f * (3.f - 2.f * f);
    const int x = int(i.x), y = int(i.y), z = int(i.z);
    auto h = [&](int a, int b, int c) { return hash3(x + a, y + b, z + c); };
    return glm::mix(glm::mix(glm::mix(h(0, 0, 0), h(1, 0, 0), f.x), glm::mix(h(0, 1, 0), h(1, 1, 0), f.x), f.y),
                    glm::mix(glm::mix(h(0, 0, 1), h(1, 0, 1), f.x), glm::mix(h(0, 1, 1), h(1, 1, 1), f.x), f.y), f.z);
}

inline float fbm(glm::vec3 p, int octaves = 4) {
    float a = 0.5f, sum = 0, norm = 0;
    for (int i = 0; i < octaves; ++i) {
        sum += a * noise3(p);
        norm += a;
        a *= 0.5f;
        p = p * 2.03f + glm::vec3(17.1f, 3.7f, 9.2f);
    }
    return sum / norm;
}

} // namespace ap
