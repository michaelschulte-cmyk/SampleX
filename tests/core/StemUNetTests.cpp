#include <catch2/catch_test_macros.hpp>

#include "samplex/core/StemUNet.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>

using namespace samplex::core::stems;

namespace
{
// A one-stem model with random weights in the .sxunet layout, and a direct (slow, obvious)
// implementation of the same network to check the fast one against.
struct Net
{
    struct L { std::vector<float> w, b, bn; int in = 0, out = 0; };
    L enc[6], dec[6];
    std::vector<float> fw, fb;
};

constexpr int encCh[6] = { 16, 32, 64, 128, 256, 512 };
constexpr int decCh[6] = { 256, 128, 64, 32, 16, 1 };

std::uint16_t toHalf (float f)
{
    std::uint32_t x;
    std::memcpy (&x, &f, 4);
    const std::uint32_t sign = (x >> 16) & 0x8000u;
    const int exp = static_cast<int> ((x >> 23) & 0xff) - 127 + 15;
    if (exp <= 0)
        return static_cast<std::uint16_t> (sign); // tiny -> 0 (fine for test weights)
    const std::uint32_t mant = (x >> 13) & 0x3ffu;
    return static_cast<std::uint16_t> (sign | (static_cast<std::uint32_t> (exp) << 10) | mant);
}

float fromHalf (std::uint16_t h)
{
    const std::uint32_t sign = (static_cast<std::uint32_t> (h) & 0x8000u) << 16;
    const std::uint32_t exp = (h >> 10) & 0x1fu, mant = h & 0x3ffu;
    const std::uint32_t bits = exp == 0 ? sign : (sign | ((exp + 112) << 23) | (mant << 13));
    float f;
    std::memcpy (&f, &bits, 4);
    return f;
}

Net makeNet (std::uint32_t seed)
{
    std::mt19937 rng (seed);
    auto fill = [&] (std::vector<float>& v, std::size_t n, float scale, bool half)
    {
        std::uniform_real_distribution<float> d (-scale, scale);
        v.resize (n);
        for (auto& x : v)
            x = half ? fromHalf (toHalf (d (rng))) : d (rng);
    };
    auto norm = [&] (std::vector<float>& v, int out)
    {
        std::uniform_real_distribution<float> d (0.5f, 1.5f), s (-0.2f, 0.2f);
        v.resize (static_cast<std::size_t> (4 * out));
        for (int c = 0; c < out; ++c)
        {
            v[static_cast<std::size_t> (c)] = d (rng);                 // gamma
            v[static_cast<std::size_t> (out + c)] = s (rng);           // beta
            v[static_cast<std::size_t> (2 * out + c)] = s (rng);       // mean
            v[static_cast<std::size_t> (3 * out + c)] = d (rng);       // variance
        }
    };
    Net n;
    int in = 2;
    for (int i = 0; i < 6; ++i)
    {
        auto& l = n.enc[i];
        l.in = in;
        l.out = encCh[i];
        fill (l.w, static_cast<std::size_t> (l.out * l.in * 25), std::sqrt (3.0f / static_cast<float> (l.in * 25)), true);
        fill (l.b, static_cast<std::size_t> (l.out), 0.1f, false);
        if (i < 5)
            norm (l.bn, l.out);
        in = l.out;
    }
    for (int i = 0; i < 6; ++i)
    {
        auto& l = n.dec[i];
        l.in = i == 0 ? 512 : 2 * decCh[i - 1];
        l.out = decCh[i];
        fill (l.w, static_cast<std::size_t> (l.out * 25 * l.in), std::sqrt (3.0f / static_cast<float> (l.in * 6)), true);
        fill (l.b, static_cast<std::size_t> (l.out), 0.1f, false);
        norm (l.bn, l.out);
    }
    fill (n.fw, 32, 0.5f, false);
    fill (n.fb, 2, 0.1f, false);
    return n;
}

void writeModel (const Net& n, const std::string& path)
{
    std::ofstream f (path, std::ios::binary);
    auto u32 = [&] (std::uint32_t v) { const unsigned char b[4] = { static_cast<unsigned char> (v), static_cast<unsigned char> (v >> 8), static_cast<unsigned char> (v >> 16), static_cast<unsigned char> (v >> 24) }; f.write (reinterpret_cast<const char*> (b), 4); };
    auto str = [&] (const std::string& s) { u32 (static_cast<std::uint32_t> (s.size())); f.write (s.data(), static_cast<std::streamsize> (s.size())); };
    std::vector<std::pair<std::string, std::pair<std::vector<int>, std::pair<const std::vector<float>*, bool>>>> t;
    for (int i = 0; i < 6; ++i)
    {
        const auto p = "s0/enc" + std::to_string (i) + "/";
        t.push_back ({ p + "w", { { n.enc[i].out, n.enc[i].in * 25 }, { &n.enc[i].w, true } } });
        t.push_back ({ p + "b", { { n.enc[i].out }, { &n.enc[i].b, false } } });
        if (i < 5)
            t.push_back ({ p + "bn", { { 4, n.enc[i].out }, { &n.enc[i].bn, false } } });
    }
    for (int i = 0; i < 6; ++i)
    {
        const auto p = "s0/dec" + std::to_string (i) + "/";
        t.push_back ({ p + "w", { { n.dec[i].out * 25, n.dec[i].in }, { &n.dec[i].w, true } } });
        t.push_back ({ p + "b", { { n.dec[i].out }, { &n.dec[i].b, false } } });
        t.push_back ({ p + "bn", { { 4, n.dec[i].out }, { &n.dec[i].bn, false } } });
    }
    t.push_back ({ "s0/final/w", { { 2, 16 }, { &n.fw, false } } });
    t.push_back ({ "s0/final/b", { { 2 }, { &n.fb, false } } });

    f.write ("SXUNET01", 8);
    u32 (1);
    str ("only");
    u32 (static_cast<std::uint32_t> (t.size()));
    for (const auto& [name, rest] : t)
    {
        const auto& [dims, data] = rest;
        str (name);
        u32 (data.second ? 1 : 0);
        u32 (static_cast<std::uint32_t> (dims.size()));
        for (int d : dims)
            u32 (static_cast<std::uint32_t> (d));
        for (float v : *data.first)
        {
            if (data.second)
            {
                const auto h = toHalf (v);
                const char b[2] = { static_cast<char> (h & 0xff), static_cast<char> (h >> 8) };
                f.write (b, 2);
            }
            else
            {
                std::uint32_t bits;
                std::memcpy (&bits, &v, 4);
                u32 (bits);
            }
        }
    }
}

using Map = std::vector<float>; // [c][h][w]
float elu (float x) { return x > 0.0f ? x : std::expm1 (x); }

void norm (const Net::L& l, Map& x, int plane, bool eluFirst)
{
    for (int c = 0; c < l.out; ++c)
        for (int i = 0; i < plane; ++i)
        {
            float& v = x[static_cast<std::size_t> (c * plane + i)];
            if (eluFirst)
                v = elu (v);
            const auto u = static_cast<std::size_t> (c);
            const auto o = static_cast<std::size_t> (l.out);
            v = (v - l.bn[2 * o + u]) / std::sqrt (l.bn[3 * o + u] + 1.0e-3f) * l.bn[u] + l.bn[o + u];
            if (! eluFirst)
                v = elu (v);
        }
}

std::vector<float> reference (const Net& n, const std::vector<float>& input, int T, int F)
{
    auto at = [] (const Map& m, int c, int y, int x, int H, int W) { return m[static_cast<std::size_t> ((c * H + y) * W + x)]; };
    std::vector<Map> raw;
    Map x = input;
    int H = T, W = F;
    for (int i = 0; i < 6; ++i)
    {
        const auto& l = n.enc[i];
        const int Ho = H / 2, Wo = W / 2;
        Map y (static_cast<std::size_t> (l.out * Ho * Wo));
        for (int o = 0; o < l.out; ++o)
            for (int oy = 0; oy < Ho; ++oy)
                for (int ox = 0; ox < Wo; ++ox)
                {
                    double s = l.b[static_cast<std::size_t> (o)];
                    for (int c = 0; c < l.in; ++c)
                        for (int ky = 0; ky < 5; ++ky)
                            for (int kx = 0; kx < 5; ++kx)
                            {
                                const int iy = 2 * oy + ky - 1, ix = 2 * ox + kx - 1;
                                if (iy >= 0 && iy < H && ix >= 0 && ix < W)
                                    s += static_cast<double> (l.w[static_cast<std::size_t> ((o * l.in + c) * 25 + ky * 5 + kx)]) * at (x, c, iy, ix, H, W);
                            }
                    y[static_cast<std::size_t> ((o * Ho + oy) * Wo + ox)] = static_cast<float> (s);
                }
        raw.push_back (y);
        if (i < 5)
            norm (l, y, Ho * Wo, false);
        x = y;
        H = Ho;
        W = Wo;
    }
    x = raw[5];
    for (int i = 0; i < 6; ++i)
    {
        const auto& l = n.dec[i];
        const int Ho = 2 * H, Wo = 2 * W;
        Map y (static_cast<std::size_t> (l.out * Ho * Wo));
        for (int o = 0; o < l.out; ++o)
            for (std::size_t k = 0; k < static_cast<std::size_t> (Ho * Wo); ++k)
                y[static_cast<std::size_t> (o * Ho * Wo) + k] = l.b[static_cast<std::size_t> (o)];
        for (int c = 0; c < l.in; ++c)
            for (int iy = 0; iy < H; ++iy)
                for (int ix = 0; ix < W; ++ix)
                    for (int o = 0; o < l.out; ++o)
                        for (int ky = 0; ky < 5; ++ky)
                            for (int kx = 0; kx < 5; ++kx)
                            {
                                const int oy = 2 * iy + ky - 1, ox = 2 * ix + kx - 1;
                                if (oy >= 0 && oy < Ho && ox >= 0 && ox < Wo)
                                    y[static_cast<std::size_t> ((o * Ho + oy) * Wo + ox)] += l.w[static_cast<std::size_t> (((o * 5 + ky) * 5 + kx) * l.in + c)] * at (x, c, iy, ix, H, W);
                            }
        norm (l, y, Ho * Wo, true);
        if (i < 5)
        {
            Map cat = raw[static_cast<std::size_t> (4 - i)];
            cat.insert (cat.end(), y.begin(), y.end());
            x = cat;
        }
        else
            x = y;
        H = Ho;
        W = Wo;
    }
    std::vector<float> out (input.size());
    for (int o = 0; o < 2; ++o)
        for (int y = 0; y < T; ++y)
            for (int xx = 0; xx < F; ++xx)
            {
                double s = n.fb[static_cast<std::size_t> (o)];
                for (int ky = 0; ky < 4; ++ky)
                    for (int kx = 0; kx < 4; ++kx)
                    {
                        const int iy = y + 2 * ky - 3, ix = xx + 2 * kx - 3;
                        if (iy >= 0 && iy < T && ix >= 0 && ix < F)
                            s += n.fw[static_cast<std::size_t> (o * 16 + ky * 4 + kx)] * at (x, 0, iy, ix, T, F);
                    }
                const auto idx = static_cast<std::size_t> ((o * T + y) * F + xx);
                out[idx] = static_cast<float> (input[idx] / (1.0 + std::exp (-s)));
            }
    return out;
}

std::string tempPath (const char* name)
{
    return (std::filesystem::temp_directory_path() / name).string();
}
} // namespace

TEST_CASE ("native U-Net matches a direct implementation of the network", "[stems]")
{
    const auto net = makeNet (7);
    const auto path = tempPath ("samplex-test.sxunet");
    writeModel (net, path);

    std::string error;
    auto model = UNetMaskNetwork::load (path, error, 3);
    REQUIRE (model != nullptr);
    CHECK (model->numStems() == 1);
    CHECK (model->stemNames() == std::vector<std::string> { "only" });

    const int T = 64, F = 128; // smallest sizes that cover tiles, panels and borders
    std::mt19937 rng (3);
    std::uniform_real_distribution<float> d (0.0f, 2.0f);
    std::vector<float> input (static_cast<std::size_t> (2 * T * F));
    for (auto& v : input)
        v = d (rng);

    std::vector<std::vector<float>> out;
    REQUIRE (model->run (input, 1, T, F, out));
    REQUIRE (out.size() == 1);
    const auto ref = reference (net, input, T, F);
    double err = 0.0, energy = 0.0;
    for (std::size_t i = 0; i < ref.size(); ++i)
    {
        err += (out[0][i] - ref[i]) * static_cast<double> (out[0][i] - ref[i]);
        energy += ref[i] * static_cast<double> (ref[i]);
    }
    const double db = 10.0 * std::log10 (err / energy);
    INFO ("error " << db << " dB");
    CHECK (db < -80.0);

    // A batch of two gives each item the result it gets alone.
    std::vector<float> two (input);
    two.insert (two.end(), input.begin(), input.end());
    REQUIRE (model->run (two, 2, T, F, out));
    CHECK (std::equal (out[0].begin() + static_cast<std::ptrdiff_t> (input.size()), out[0].end(), out[0].begin()));

    CHECK_FALSE (model->run (input, 1, T + 8, F, out)); // not a multiple of 64
    std::filesystem::remove (path);
}

TEST_CASE ("broken stem model files are rejected", "[stems]")
{
    std::string error;
    CHECK (UNetMaskNetwork::load (tempPath ("samplex-missing.sxunet"), error) == nullptr);
    CHECK_FALSE (error.empty());

    const auto path = tempPath ("samplex-broken.sxunet");
    {
        std::ofstream f (path, std::ios::binary);
        f << "NOTAMODEL";
    }
    error.clear();
    CHECK (UNetMaskNetwork::load (path, error) == nullptr);
    CHECK_FALSE (error.empty());

    // A valid model cut short.
    writeModel (makeNet (1), path);
    std::filesystem::resize_file (path, std::filesystem::file_size (path) / 2);
    error.clear();
    CHECK (UNetMaskNetwork::load (path, error) == nullptr);
    CHECK_FALSE (error.empty());
    std::filesystem::remove (path);
}
