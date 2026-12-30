#include "render.h"
#include "default_environment.h"

#include <string_view>
#include "noise.h"

#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <thread>

namespace ap {

using glm::vec2;
using glm::vec3;
using glm::vec4;
static constexpr float kPi = 3.14159265358979f;

vec3 Camera::position() const {
    const float y = glm::radians(yaw), p = glm::radians(pitch);
    return target + distance * vec3(std::cos(p) * std::sin(y), std::sin(p), std::cos(p) * std::cos(y));
}

glm::mat4 Camera::view() const { return glm::lookAt(position(), target, vec3(0, 1, 0)); }

glm::mat4 Camera::projection(float aspect) const {
    const float zNear = std::max(distance * 0.01f, 0.001f), zFar = distance * 20 + 100;
    if (ortho) {
        const float h = distance * std::tan(glm::radians(fov) * 0.5f);
        return glm::ortho(-h * aspect, h * aspect, -h, h, -zFar, zFar);
    }
    return glm::perspective(glm::radians(fov), aspect, zNear, zFar);
}

void Camera::ray(vec2 ndc, float aspect, vec3& o, vec3& d) const {
    const vec3 eye = position(), f = glm::normalize(target - eye);
    const vec3 r = glm::normalize(glm::cross(f, vec3(0, 1, 0))), u = glm::cross(r, f);
    const float h = std::tan(glm::radians(fov) * 0.5f);
    if (ortho) {
        o = eye + (r * (ndc.x * aspect) + u * ndc.y) * (h * distance) - f * (distance * 4);
        d = f;
    } else {
        o = eye;
        d = glm::normalize(f + r * (ndc.x * h * aspect) + u * (ndc.y * h));
    }
}

void Camera::frame(const Mesh& m) {
    vec3 lo, hi;
    m.bounds(lo, hi);
    target = (lo + hi) * 0.5f;
    distance = std::max(glm::length(hi - lo) * 0.5f / std::sin(glm::radians(fov) * 0.5f) * 1.05f, 0.01f);
}

const std::vector<std::string>& environmentPresetNames() {
    static const std::vector<std::string> n = {"Studio", "Daylight Sky", "Sunset", "Night", "Sunflowers Puresky"};
    return n;
}

void Environment::load() {
    if (!hdrPath.empty()) {
        image = std::make_shared<ImageF>(loadHdr(pathFromUtf8(hdrPath)));
        return;
    }
    if (preset == 4) {
        static const std::vector<uint8_t> embedded = [] {
            constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::vector<uint8_t> out;
            uint32_t value = 0;
            int bits = -8;
            for (unsigned char c : detail::kSunflowersHdrBase64) {
                if (c == '=') break;
                const size_t at = alphabet.find(char(c));
                if (at == std::string_view::npos) continue;
                value = (value << 6) | uint32_t(at);
                bits += 6;
                if (bits >= 0) {
                    out.push_back(uint8_t((value >> bits) & 255u));
                    bits -= 8;
                }
            }
            return out;
        }();
        image = std::make_shared<ImageF>(loadHdrMemory(embedded.data(), embedded.size()));
        return;
    }
    auto img = std::make_shared<ImageF>(256, 128);
    for (int y = 0; y < img->h; ++y)
        for (int x = 0; x < img->w; ++x) {
            const float th = (y + 0.5f) / img->h * kPi, ph = (x + 0.5f) / img->w * 2 * kPi - kPi;
            const vec3 d(std::sin(th) * std::sin(ph), std::cos(th), -std::sin(th) * std::cos(ph));
            auto spot = [&](vec3 dir, float sharp) { return std::pow(std::max(0.f, glm::dot(d, glm::normalize(dir))), sharp); };
            const float t = glm::smoothstep(-0.15f, 0.35f, d.y);
            vec3 c;
            switch (preset) {
            case 1:
                c = glm::mix(vec3(0.23f, 0.19f, 0.15f), glm::mix(vec3(0.75f, 0.85f, 1.f), vec3(0.18f, 0.36f, 0.85f), std::max(d.y, 0.f)), t);
                c += vec3(1, 0.93f, 0.8f) * spot({0.5f, 0.7f, 0.4f}, 600) * 25.f;
                break;
            case 2:
                c = glm::mix(vec3(0.08f, 0.05f, 0.06f), glm::mix(vec3(1.f, 0.42f, 0.16f), vec3(0.12f, 0.12f, 0.32f), glm::clamp(d.y * 2.5f, 0.f, 1.f)), t);
                c += vec3(1, 0.5f, 0.15f) * spot({-0.8f, 0.12f, -0.4f}, 300) * 20.f;
                break;
            case 3:
                c = glm::mix(vec3(0.008f), vec3(0.015f, 0.025f, 0.06f), t);
                c += vec3(0.6f, 0.7f, 1.f) * spot({-0.4f, 0.6f, 0.6f}, 900) * 8.f;
                break;
            default: // studio: grey dome with three soft boxes
                c = glm::mix(vec3(0.12f), vec3(0.42f, 0.44f, 0.47f), t);
                c += vec3(1.f) * spot({0.6f, 0.6f, 0.6f}, 30) * 3.5f;
                c += vec3(0.8f, 0.87f, 1.f) * spot({-0.9f, 0.2f, 0.2f}, 14) * 1.2f;
                c += vec3(1.f, 0.92f, 0.82f) * spot({0.1f, 0.3f, -1.f}, 60) * 3.f;
            }
            img->px[size_t(y) * img->w + x] = c;
        }
    image = img;
}

vec3 Environment::sample(vec3 d) const {
    if (!image) return vec3(0);
    float u = std::atan2(d.x, -d.z) / (2 * kPi) + 0.5f + rotation / 360.f;
    u -= std::floor(u);
    const float v = std::acos(glm::clamp(d.y, -1.f, 1.f)) / kPi;
    const float x = u * image->w - 0.5f, y = v * image->h - 0.5f;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    auto at = [&](int i, int j) {
        return image->px[size_t(glm::clamp(j, 0, image->h - 1)) * image->w + ((i % image->w) + image->w) % image->w];
    };
    return glm::mix(glm::mix(at(x0, y0), at(x0 + 1, y0), x - x0), glm::mix(at(x0, y0 + 1), at(x0 + 1, y0 + 1), x - x0), y - y0) * intensity;
}

MaterialMaps flattenMaterial(const TextureSet& s) {
    return {s.composite(BaseColor), s.composite(Roughness), s.composite(Metallic), s.finalNormal(),
            s.composite(AmbientOcclusion), s.composite(Opacity), s.composite(Emissive)};
}

static vec3 toLinear(vec3 c) { return glm::pow(c, vec3(2.2f)); }

namespace {
struct Shade {
    vec3 n, base, emissive;
    float rough, metal, ao, opacity;
};

Shade surface(const RenderScene& sc, const Hit& h, vec3 rd) {
    const Mesh& m = sc.mesh;
    const MaterialMaps& mm = sc.materials[m.triMat[h.tri]];
    auto tex = [&](const Image8& i) { return i.sample(h.uv.x, h.uv.y); };
    Shade s;
    s.base = toLinear(vec3(tex(mm.base)));
    s.emissive = toLinear(vec3(tex(mm.emissive))) * 3.f;
    s.rough = std::max(tex(mm.rough).r, 0.045f);
    s.metal = tex(mm.metal).r;
    s.ao = tex(mm.ao).r;
    s.opacity = tex(mm.opacity).r;
    vec3 n = h.n;
    const vec4 t = m.vert(h.tri, 0).t * h.bary.x + m.vert(h.tri, 1).t * h.bary.y + m.vert(h.tri, 2).t * h.bary.z;
    const vec3 T = glm::normalize(vec3(t) - n * glm::dot(n, vec3(t)) + vec3(1e-9f));
    const vec3 B = glm::cross(n, T) * m.vert(h.tri, 0).t.w;
    const vec3 ts = vec3(tex(mm.normal)) * 2.f - 1.f;
    n = glm::normalize(T * ts.x + B * ts.y + n * std::max(ts.z, 0.01f));
    if (glm::dot(n, -rd) < 0) n = glm::normalize(n - 2.f * glm::dot(n, -rd) * -rd); // keep facing the viewer
    s.n = n;
    return s;
}

float ggxD(float nh, float a) {
    const float a2 = a * a, d = nh * nh * (a2 - 1) + 1;
    return a2 / (kPi * d * d);
}
float smithG1(float nv, float a) {
    const float a2 = a * a;
    return 2 * nv / (nv + std::sqrt(a2 + (1 - a2) * nv * nv));
}

// Cook-Torrance GGX + Lambert, times cos(theta).
vec3 brdfCos(const Shade& s, vec3 v, vec3 l, float& pdfSpec, float& pdfDiff) {
    pdfSpec = pdfDiff = 0;
    const float nl = glm::dot(s.n, l), nv = std::max(glm::dot(s.n, v), 1e-4f);
    if (nl <= 0) return vec3(0);
    const vec3 h = glm::normalize(v + l);
    const float nh = std::max(glm::dot(s.n, h), 0.f), vh = std::max(glm::dot(v, h), 1e-4f);
    const float a = s.rough * s.rough;
    const vec3 f0 = glm::mix(vec3(0.04f), s.base, s.metal);
    const vec3 F = f0 + (1.f - f0) * std::pow(1 - vh, 5.f);
    const float D = ggxD(nh, a);
    const vec3 spec = F * (D * smithG1(nv, a) * smithG1(nl, a) / (4 * nv * nl));
    const vec3 diff = (1.f - F) * (1 - s.metal) * s.base / kPi;
    pdfSpec = D * nh / (4 * vh);
    pdfDiff = nl / kPi;
    return (spec + diff) * nl;
}

vec3 toWorld(vec3 n, vec3 local) {
    const vec3 up = std::abs(n.z) < 0.99f ? vec3(0, 0, 1) : vec3(1, 0, 0);
    const vec3 t = glm::normalize(glm::cross(up, n)), b = glm::cross(n, t);
    return t * local.x + b * local.y + n * local.z;
}

vec3 trace(const RenderScene& sc, const Bvh& bvh, const RenderSettings& set, vec3 o, vec3 d, Rng& rng, float eps, float& alpha) {
    vec3 L(0), beta(1);
    int bounce = 0;
    for (int step = 0; step < set.bounces + 8 && bounce <= set.bounces; ++step) {
        Hit h;
        if (!bvh.raycast(o, d, h)) {
            if (bounce == 0) {
                alpha = 0;
                L += beta * (sc.env.visible ? sc.env.sample(d) : toLinear(set.background));
            } else L += beta * sc.env.sample(d);
            break;
        }
        const Shade s = surface(sc, h, d);
        if (rng.next() > s.opacity) { o = h.pos + d * eps; continue; } // cut-out / glass-like
        L += beta * s.emissive;
        const vec3 v = -d;
        const vec3 p = h.pos + h.n * (glm::dot(h.n, v) >= 0 ? eps : -eps);
        for (const Light& li : sc.lights) { // direct lighting with shadow rays
            vec3 l;
            float dist = 1e30f, falloff = 1;
            if (li.type == LightType::Directional) l = glm::normalize(li.pos);
            else {
                const vec3 dv = li.pos - p;
                dist = glm::length(dv);
                l = dv / dist;
                falloff = 10.f / (dist * dist + 0.01f); // normalised so intensity 1 suits ~3 units
                if (li.type == LightType::Spot) {
                    const float c = glm::dot(-l, glm::normalize(-li.pos));
                    const float outer = std::cos(glm::radians(li.angle)), inner = std::cos(glm::radians(li.angle * 0.75f));
                    falloff *= glm::smoothstep(outer, inner, c);
                }
            }
            float ps, pd;
            const vec3 f = brdfCos(s, v, l, ps, pd);
            if (falloff <= 0 || (f.x + f.y + f.z) <= 0) continue;
            Hit sh;
            if (set.shadows && bvh.raycast(p, l, sh, dist)) continue;
            L += beta * f * li.color * (li.intensity * falloff);
        }
        // Indirect bounce: mix of GGX and cosine sampling.
        const float pSpec = glm::mix(0.35f, 0.95f, s.metal);
        const float u1 = rng.next(), u2 = rng.next(), phi = 2 * kPi * u2;
        vec3 l;
        if (rng.next() < pSpec) {
            const float a = s.rough * s.rough;
            const float ct = std::sqrt((1 - u1) / (1 + (a * a - 1) * u1)), st = std::sqrt(std::max(0.f, 1 - ct * ct));
            const vec3 hv = toWorld(s.n, {st * std::cos(phi), st * std::sin(phi), ct});
            l = glm::reflect(-v, hv);
        } else {
            const float r = std::sqrt(u1);
            l = toWorld(s.n, {r * std::cos(phi), r * std::sin(phi), std::sqrt(1 - u1)});
        }
        float ps, pd;
        const vec3 f = brdfCos(s, v, l, ps, pd);
        const float pdf = pSpec * ps + (1 - pSpec) * pd;
        if (pdf < 1e-6f) break;
        beta *= f / pdf * (bounce == 0 ? s.ao : 1.f);
        o = p;
        d = l;
        ++bounce;
    }
    return L;
}
} // namespace

RenderResult renderScene(const RenderScene& sc, const RenderSettings& s, std::atomic<bool>& cancel,
                         const std::function<void(const RenderResult&, int)>& progress) {
    if (s.width < 1 || s.height < 1 || s.width > 8192 || s.height > 8192) throw std::runtime_error("Render size must be 1 to 8192 px");
    if (sc.materials.size() < sc.mesh.materials.size()) throw std::runtime_error("Scene is missing materials");
    Bvh bvh;
    bvh.build(sc.mesh);
    vec3 lo, hi;
    sc.mesh.bounds(lo, hi);
    const float eps = std::max(glm::length(hi - lo) * 2e-5f, 1e-5f);

    RenderResult res;
    res.hdr = ImageF(s.width, s.height);
    res.alpha.assign(size_t(s.width) * s.height, 0);
    ImageF sum(s.width, s.height);
    std::vector<float> asum(res.alpha.size(), 0);

    const float aspect = float(s.width) / s.height;
    const vec3 eye = sc.camera.position(), fwd = glm::normalize(sc.camera.target - eye);
    const vec3 right = glm::normalize(glm::cross(fwd, vec3(0, 1, 0))), up = glm::cross(right, fwd);
    const float focus = s.focus > 0 ? s.focus : sc.camera.distance;
    // Keep one logical core free for the UI/driver on low-end machines.
    // A small cap avoids oversubscribing older dual/quad-core laptops and
    // reduces memory-bandwidth contention during interactive painting.
    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    const unsigned threads = std::min(4u, std::max(1u, hw > 1 ? hw - 1 : 1u));
    for (int pass = 0; pass < s.samples && !cancel; ++pass) {
        std::atomic<int> nextRow{0};
        auto work = [&] {
            for (int y; (y = nextRow++) < s.height && !cancel;)
                for (int x = 0; x < s.width; ++x) {
                    const size_t i = size_t(y) * s.width + x;
                    Rng rng{(uint64_t(i) * 0x9E3779B97F4A7C15ull + uint64_t(pass + 1) * 0xBF58476D1CE4E5B9ull) | 1};
                    rng.next();
                    rng.next();
                    const vec2 ndc((x + rng.next()) / s.width * 2 - 1, 1 - (y + rng.next()) / s.height * 2);
                    vec3 o, d;
                    sc.camera.ray(ndc, aspect, o, d);
                    if (s.aperture > 0 && !sc.camera.ortho) {
                        const vec3 fp = o + d * (focus / std::max(glm::dot(d, fwd), 0.1f));
                        const float r = s.aperture * std::sqrt(rng.next()), a = 2 * kPi * rng.next();
                        o += (right * std::cos(a) + up * std::sin(a)) * r;
                        d = glm::normalize(fp - o);
                    }
                    float alpha = 1;
                    vec3 c = trace(sc, bvh, s, o, d, rng, eps, alpha);
                    if (!(std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z))) c = vec3(0);
                    sum.px[i] += glm::min(c, vec3(60)); // firefly clamp
                    asum[i] += alpha;
                }
        };
        std::vector<std::thread> pool;
        for (unsigned t = 1; t < threads; ++t) pool.emplace_back(work);
        work();
        for (auto& t : pool) t.join();
        if (cancel) break;
        for (size_t i = 0; i < asum.size(); ++i) {
            res.hdr.px[i] = sum.px[i] / float(pass + 1);
            res.alpha[i] = asum[i] / float(pass + 1);
        }
        res.samples = pass + 1;
        if (progress) progress(res, pass + 1);
    }
    return res;
}

// Edge-aware HDR denoising for low-sample path-traced renders. This is a
// lightweight CPU bilateral filter, not a neural/OIDN denoiser; it preserves
// strong luminance edges while suppressing isolated Monte-Carlo noise.
static std::vector<vec3> denoiseHdr(const std::vector<vec3>& input, int w, int h) {
    if (w < 3 || h < 3) return input;
    std::vector<vec3> output(input.size());
    constexpr int radius = 2;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const vec3 center = input[size_t(y) * w + x];
        vec3 sum(0); float weights = 0;
        for (int oy = -radius; oy <= radius; ++oy) for (int ox = -radius; ox <= radius; ++ox) {
            const int sx = glm::clamp(x + ox, 0, w - 1), sy = glm::clamp(y + oy, 0, h - 1);
            const vec3 sample = input[size_t(sy) * w + sx];
            const float spatial = std::exp(-float(ox * ox + oy * oy) / 4.0f);
            const float delta = glm::length(sample - center);
            const float range = std::exp(-delta / (0.08f + 0.12f * glm::length(center)));
            const float weight = spatial * range;
            sum += sample * weight; weights += weight;
        }
        output[size_t(y) * w + x] = weights > 1e-6f ? sum / weights : center;
    }
    return output;
}

Image8 tonemap(const RenderResult& r, const RenderSettings& s) {
    const int w = r.hdr.w, h = r.hdr.h;
    std::vector<vec3> c(r.hdr.px);
    if (s.denoise) c = denoiseHdr(c, w, h);
    const float ev = std::pow(2.f, s.exposure);
    for (auto& p : c) p *= ev;
    if (s.bloom > 0) { // separable blur of the over-bright part, on a quarter-size buffer
        const int bw = std::max(1, w / 4), bh = std::max(1, h / 4), rad = std::max(2, bw / 40);
        std::vector<vec3> a(size_t(bw) * bh, vec3(0)), b = a;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                a[size_t(std::min(y / 4, bh - 1)) * bw + std::min(x / 4, bw - 1)] += glm::max(c[size_t(y) * w + x] - 1.f, vec3(0)) / 16.f;
        for (int axis = 0; axis < 2; ++axis) {
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x) {
                    vec3 sum(0);
                    float ws = 0;
                    for (int k = -rad * 2; k <= rad * 2; ++k) {
                        const float g = std::exp(-float(k * k) / (2.f * rad * rad));
                        const int xx = glm::clamp(x + (axis ? 0 : k), 0, bw - 1), yy = glm::clamp(y + (axis ? k : 0), 0, bh - 1);
                        sum += a[size_t(yy) * bw + xx] * g;
                        ws += g;
                    }
                    b[size_t(y) * bw + x] = sum / ws;
                }
            a.swap(b);
        }
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) c[size_t(y) * w + x] += a[size_t(std::min(y / 4, bh - 1)) * bw + std::min(x / 4, bw - 1)] * s.bloom;
    }
    Image8 out(w, h);
    for (size_t i = 0; i < c.size(); ++i) {
        vec3 v = c[i];
        if (s.filmic) v = (v * (2.51f * v + 0.03f)) / (v * (2.43f * v + 0.59f) + 0.14f); // ACES fit
        v = glm::pow(glm::clamp(v, 0.f, 1.f), vec3(1 / 2.2f));
        out.px[i] = toRgba(vec4(v, s.transparent ? r.alpha[i] : 1.f));
    }
    return out;
}

} // namespace ap
