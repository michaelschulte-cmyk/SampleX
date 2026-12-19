#include "samplex/core/StemUNet.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

namespace samplex::core::stems
{
namespace
{
using Size = std::size_t;

constexpr Size sz (int v) noexcept { return static_cast<Size> (v); }

//==============================================================================
/** A small fork-join pool: parallelFor runs fn(0..count-1) on the workers and the caller. */
class Pool
{
public:
    explicit Pool (int threads)
    {
        for (int i = 1; i < threads; ++i)
            workers.emplace_back ([this] { loop(); });
    }

    ~Pool()
    {
        {
            const std::lock_guard<std::mutex> lock (mutex);
            quit = true;
        }
        wake.notify_all();
        for (auto& w : workers)
            w.join();
    }

    void parallelFor (int count, const std::function<void (int)>& fn)
    {
        if (count <= 0)
            return;
        if (workers.empty() || count == 1)
        {
            for (int i = 0; i < count; ++i)
                fn (i);
            return;
        }
        {
            const std::lock_guard<std::mutex> lock (mutex);
            job = &fn;
            jobCount = count;
            next.store (0);
            active = static_cast<int> (workers.size());
            ++generation;
        }
        wake.notify_all();
        work (fn, count);
        std::unique_lock<std::mutex> lock (mutex);
        done.wait (lock, [this] { return active == 0; });
        job = nullptr;
    }

private:
    void work (const std::function<void (int)>& fn, int count)
    {
        for (int i = next.fetch_add (1); i < count; i = next.fetch_add (1))
            fn (i);
    }

    void loop()
    {
        std::uint64_t seen = 0;
        for (;;)
        {
            const std::function<void (int)>* fn = nullptr;
            int count = 0;
            {
                std::unique_lock<std::mutex> lock (mutex);
                wake.wait (lock, [&] { return quit || generation != seen; });
                if (quit)
                    return;
                seen = generation;
                fn = job;
                count = jobCount;
            }
            work (*fn, count);
            {
                const std::lock_guard<std::mutex> lock (mutex);
                if (--active == 0)
                    done.notify_one();
            }
        }
    }

    std::vector<std::thread> workers;
    std::mutex mutex;
    std::condition_variable wake, done;
    const std::function<void (int)>* job = nullptr;
    int jobCount = 0, active = 0;
    std::atomic<int> next { 0 };
    std::uint64_t generation = 0;
    bool quit = false;
};

//==============================================================================
// Matrix product C[M][N] = A[M][K] * B[K][N] (+ bias). Both operands are packed so the kernel
// reads them sequentially: A (the weights, packed once at load) in panels of MR rows,
// a[(p*K + k)*MR + r]; B in panels of NR columns, b[(p*K + k)*NR + j]; zero padded.
// Sizes chosen so compilers keep the accumulators in vector registers (checked in the
// generated code for x86-64 and arm64).
#if defined(__aarch64__) || defined(_M_ARM64)
constexpr int MR = 8, NR = 8;
#else
constexpr int MR = 4, NR = 8;
#endif

inline void kernel (int K, const float* a, const float* b, float* c, int ldc, int rows, int cols, const float* bias)
{
    float acc[MR][NR] = {};
    for (int k = 0; k < K; ++k)
    {
        const float* ak = a + sz (k) * MR;
        const float* bk = b + sz (k) * NR;
        for (int r = 0; r < MR; ++r)
            for (int j = 0; j < NR; ++j)
                acc[r][j] += ak[r] * bk[j];
    }
    for (int r = 0; r < rows; ++r)
    {
        const float add = bias != nullptr ? bias[r] : 0.0f;
        float* row = c + sz (r) * sz (ldc);
        for (int j = 0; j < cols; ++j)
            row[j] = acc[r][j] + add;
    }
}

std::vector<float> packRows (const std::vector<float>& a, int M, int K)
{
    const int panels = (M + MR - 1) / MR;
    std::vector<float> packed (sz (panels) * sz (K) * MR, 0.0f);
    for (int m = 0; m < M; ++m)
        for (int k = 0; k < K; ++k)
            packed[(sz (m / MR) * sz (K) + sz (k)) * MR + sz (m % MR)] = a[sz (m) * sz (K) + sz (k)];
    return packed;
}

void gemm (Pool& pool, int M, int N, int K, const float* packedA, const float* packedB, float* C, int ldc, const float* bias)
{
    const int rowPanels = (M + MR - 1) / MR;
    const int colPanels = (N + NR - 1) / NR;
    constexpr int rowGroup = 64 / MR;
    const int rowTasks = (rowPanels + rowGroup - 1) / rowGroup;
    const int colGroup = std::max (1, std::min (16, colPanels / 8));
    const int colTasks = (colPanels + colGroup - 1) / colGroup;

    pool.parallelFor (rowTasks * colTasks, [&] (int task)
    {
        const int rp0 = (task % rowTasks) * rowGroup;
        const int rp1 = std::min (rowPanels, rp0 + rowGroup);
        const int cp0 = (task / rowTasks) * colGroup;
        const int cp1 = std::min (colPanels, cp0 + colGroup);
        for (int cp = cp0; cp < cp1; ++cp)
        {
            const float* b = packedB + sz (cp) * sz (K) * NR;
            const int col0 = cp * NR;
            const int cols = std::min (NR, N - col0);
            for (int rp = rp0; rp < rp1; ++rp)
            {
                const int m = rp * MR;
                kernel (K, packedA + sz (rp) * sz (K) * MR, b, C + sz (m) * sz (ldc) + sz (col0), ldc,
                        std::min (MR, M - m), cols, bias != nullptr ? bias + m : nullptr);
            }
        }
    });
}

//==============================================================================
struct Tensor
{
    std::vector<float> data;
    std::vector<int> dims;
};

float halfToFloat (std::uint16_t h)
{
    const std::uint32_t sign = (static_cast<std::uint32_t> (h) & 0x8000u) << 16;
    std::uint32_t exponent = (h >> 10) & 0x1fu;
    std::uint32_t mantissa = h & 0x3ffu;
    std::uint32_t bits = 0;
    if (exponent == 0)
    {
        if (mantissa != 0)
        {
            exponent = 127 - 15 + 1;
            while ((mantissa & 0x400u) == 0)
            {
                mantissa <<= 1;
                --exponent;
            }
            mantissa &= 0x3ffu;
            bits = sign | (exponent << 23) | (mantissa << 13);
        }
        else
        {
            bits = sign;
        }
    }
    else if (exponent == 31)
    {
        bits = sign | 0x7f800000u | (mantissa << 13);
    }
    else
    {
        bits = sign | ((exponent + 127 - 15) << 23) | (mantissa << 13);
    }
    float f;
    std::memcpy (&f, &bits, sizeof f);
    return f;
}

struct Reader
{
    const std::vector<char>& bytes;
    Size pos = 0;
    bool failed = false;

    bool take (void* dst, Size n)
    {
        if (failed || n > bytes.size() - pos)
        {
            failed = true;
            return false;
        }
        std::memcpy (dst, bytes.data() + pos, n);
        pos += n;
        return true;
    }

    std::uint32_t u32()
    {
        unsigned char b[4] = {};
        take (b, 4);
        return static_cast<std::uint32_t> (b[0]) | (static_cast<std::uint32_t> (b[1]) << 8)
             | (static_cast<std::uint32_t> (b[2]) << 16) | (static_cast<std::uint32_t> (b[3]) << 24);
    }

    std::string str()
    {
        const auto n = u32();
        if (n > 4096)
        {
            failed = true;
            return {};
        }
        std::string s (n, '\0');
        take (s.data(), n);
        return s;
    }
};

struct Layer
{
    std::vector<float> w, b, bn; // bn: scale and shift per channel (folded)
    int in = 0, out = 0;
};

struct StemNet
{
    Layer enc[6], dec[6];
    std::vector<float> finalW, finalB;
};

constexpr int encChannels[6] = { 16, 32, 64, 128, 256, 512 };
constexpr int decChannels[6] = { 256, 128, 64, 32, 16, 1 };

void elu (float* x, Size n)
{
    for (Size i = 0; i < n; ++i)
        if (x[i] < 0.0f)
            x[i] = std::expm1 (x[i]);
}

} // namespace

//==============================================================================
struct UNetMaskNetwork::Impl
{
    std::vector<std::string> names;
    std::vector<StemNet> nets;
    Pool pool;

    explicit Impl (int threads) : pool (threads) {}

    // Scratch, reused between runs.
    std::vector<float> packed, tile, act, encOut[6], cat[5], last;

    /** 5x5 stride-2 convolution, TF "SAME" (1 before, 2 after). in [cin][H][W] -> out [cout][H/2][W/2]. */
    void conv (const Layer& l, const float* in, int H, int W, float* out)
    {
        const int Ho = H / 2, Wo = W / 2, K = l.in * 25;
        const int total = Ho * Wo;
        int Nt = std::max (NR, std::min (total, (4 << 20) / K) / NR * NR);
        Nt = std::min (Nt, (total + NR - 1) / NR * NR);
        const int panelsPerTile = Nt / NR;
        packed.resize (sz (K) * sz (Nt));

        for (int n0 = 0; n0 < total; n0 += Nt)
        {
            const int N = std::min (Nt, total - n0);
            pool.parallelFor (panelsPerTile, [&] (int p)
            {
                float* dst = packed.data() + sz (p) * sz (K) * NR;
                int oy[NR], ox[NR];
                bool valid[NR];
                for (int j = 0; j < NR; ++j)
                {
                    const int n = p * NR + j;
                    valid[j] = n < N;
                    oy[j] = (n0 + n) / Wo;
                    ox[j] = (n0 + n) % Wo;
                }
                for (int c = 0; c < l.in; ++c)
                {
                    const float* plane = in + sz (c) * sz (H) * sz (W);
                    for (int ky = 0; ky < 5; ++ky)
                        for (int kx = 0; kx < 5; ++kx)
                        {
                            float* d = dst + sz ((c * 25 + ky * 5 + kx) * NR);
                            for (int j = 0; j < NR; ++j)
                            {
                                const int y = 2 * oy[j] + ky - 1, x = 2 * ox[j] + kx - 1;
                                d[j] = (valid[j] && y >= 0 && y < H && x >= 0 && x < W) ? plane[sz (y) * sz (W) + sz (x)] : 0.0f;
                            }
                        }
                }
            });
            gemm (pool, l.out, N, K, l.w.data(), packed.data(), out + sz (n0), total, l.b.data());
        }
    }

    /** 5x5 stride-2 transposed convolution, output cropped 1 before / 2 after (2x the input).
        in [cin][H][W] -> out [cout][2H][2W]. Computed as tile = W^T * in, then added into place. */
    void deconv (const Layer& l, const float* in, int H, int W, float* out)
    {
        const int Ho = H * 2, Wo = W * 2, K = l.in, M = l.out * 25;
        const int total = H * W;
        for (int c = 0; c < l.out; ++c)
            std::fill_n (out + sz (c) * sz (Ho) * sz (Wo), sz (Ho) * sz (Wo), l.b[sz (c)]);

        const int rowsPerTile = std::clamp ((4 << 20) / (M * W), 1, H); // whole input rows
        const int Nt = rowsPerTile * W;
        packed.resize (sz (K) * sz ((Nt + NR - 1) / NR) * NR);
        tile.resize (sz (M) * sz (Nt));

        for (int r0 = 0; r0 < H; r0 += rowsPerTile)
        {
            const int rows = std::min (rowsPerTile, H - r0);
            const int N = rows * W, n0 = r0 * W;
            pool.parallelFor ((N + NR - 1) / NR, [&] (int p)
            {
                float* d = packed.data() + sz (p) * sz (K) * NR;
                const int cols = std::min (NR, N - p * NR);
                for (int c = 0; c < K; ++c, d += NR)
                {
                    std::memcpy (d, in + sz (c) * sz (total) + sz (n0 + p * NR), sz (cols) * sizeof (float));
                    std::fill (d + cols, d + NR, 0.0f);
                }
            });
            gemm (pool, M, N, K, l.w.data(), packed.data(), tile.data(), Nt, nullptr);

            // Each task owns one output row: y = 2 * iy + ky - 1, x = 2 * ix + kx - 1.
            const int y0 = std::max (0, 2 * r0 - 1), y1 = std::min (Ho, 2 * (r0 + rows) + 3);
            pool.parallelFor (l.out * (y1 - y0), [&] (int task)
            {
                const int c = task / (y1 - y0), y = y0 + task % (y1 - y0);
                float* row = out + (sz (c) * sz (Ho) + sz (y)) * sz (Wo);
                for (int ky = (y + 1) % 2; ky < 5; ky += 2)
                {
                    const int iy = (y + 1 - ky) / 2;
                    if (iy < r0 || iy >= r0 + rows)
                        continue;
                    for (int kx = 0; kx < 5; ++kx)
                    {
                        const float* src = tile.data() + sz (c * 25 + ky * 5 + kx) * sz (Nt) + sz ((iy - r0) * W);
                        const int ix0 = kx == 0 ? 1 : 0;                       // x >= 0
                        const int ix1 = std::min (W, (Wo - kx) / 2 + 1);        // x < Wo
                        for (int ix = ix0; ix < ix1; ++ix)
                            row[2 * ix + kx - 1] += src[ix];
                    }
                }
            });
        }
    }

    static void batchNorm (const Layer& l, float* x, Size plane, bool eluFirst)
    {
        for (int c = 0; c < l.out; ++c)
        {
            float* p = x + sz (c) * plane;
            if (eluFirst)
                elu (p, plane);
            const float scale = l.bn[sz (c)], shift = l.bn[sz (l.out + c)];
            for (Size i = 0; i < plane; ++i)
                p[i] = p[i] * scale + shift;
            if (! eluFirst)
                elu (p, plane);
        }
    }

    /** One stem for one input [2][T][F]; writes mask * input to `result`. */
    void runStem (const StemNet& net, const float* input, int T, int F, float* result)
    {
        int H = T, W = F;
        const float* x = input;
        for (int i = 0; i < 6; ++i)
        {
            const int Ho = H / 2, Wo = W / 2;
            const Size plane = sz (Ho) * sz (Wo);
            encOut[i].resize (sz (net.enc[i].out) * plane);
            conv (net.enc[i], x, H, W, encOut[i].data());
            if (i < 5)
            {
                // Activation for the next layer; the skip connection keeps the raw output.
                act.assign (encOut[i].begin(), encOut[i].end());
                batchNorm (net.enc[i], act.data(), plane, false);
                x = act.data();
            }
            H = Ho;
            W = Wo;
        }

        x = encOut[5].data(); // 8 x 24 for 512 x 1536
        for (int i = 0; i < 6; ++i)
        {
            const Layer& l = net.dec[i];
            const int Ho = H * 2, Wo = W * 2;
            const Size plane = sz (Ho) * sz (Wo);
            float* dst = nullptr;
            if (i < 5)
            {
                // Concatenation [skip (raw encoder output) | decoded].
                const auto& skip = encOut[4 - i];
                cat[i].resize (skip.size() + sz (l.out) * plane);
                std::copy (skip.begin(), skip.end(), cat[i].begin());
                dst = cat[i].data() + skip.size();
            }
            else
            {
                last.resize (plane);
                dst = last.data();
            }
            deconv (l, x, H, W, dst);
            batchNorm (l, dst, plane, true);
            x = i < 5 ? cat[i].data() : last.data();
            H = Ho;
            W = Wo;
        }

        // 4x4 convolution, dilation 2, padding 3; sigmoid mask times the input.
        const float* h = last.data();
        pool.parallelFor (2 * T, [&] (int task)
        {
            const int o = task / T, y = task % T;
            float* out = result + (sz (o) * sz (T) + sz (y)) * sz (F);
            const float* in = input + (sz (o) * sz (T) + sz (y)) * sz (F);
            for (int xx = 0; xx < F; ++xx)
            {
                float s = net.finalB[sz (o)];
                for (int ky = 0; ky < 4; ++ky)
                {
                    const int yy = y + 2 * ky - 3;
                    if (yy < 0 || yy >= T)
                        continue;
                    const float* row = h + sz (yy) * sz (F);
                    for (int kx = 0; kx < 4; ++kx)
                    {
                        const int xi = xx + 2 * kx - 3;
                        if (xi >= 0 && xi < F)
                            s += net.finalW[sz (o * 16 + ky * 4 + kx)] * row[xi];
                    }
                }
                out[xx] = in[xx] / (1.0f + std::exp (-s));
            }
        });
    }
};

//==============================================================================
std::unique_ptr<UNetMaskNetwork> UNetMaskNetwork::load (const std::string& path, std::string& error, int threads)
{
    std::ifstream file (path, std::ios::binary);
    if (! file)
    {
        error = "cannot open " + path;
        return nullptr;
    }
    std::vector<char> bytes ((std::istreambuf_iterator<char> (file)), std::istreambuf_iterator<char>());

    Reader r { bytes };
    char magic[8] = {};
    r.take (magic, 8);
    if (r.failed || std::memcmp (magic, "SXUNET01", 8) != 0)
    {
        error = "not a SampleX stem model: " + path;
        return nullptr;
    }

    if (threads <= 0)
        threads = std::max (1, static_cast<int> (std::thread::hardware_concurrency()) - 1);
    auto impl = std::make_unique<Impl> (threads);

    const auto stemCount = r.u32();
    if (stemCount == 0 || stemCount > 16)
    {
        error = "broken stem model (stem count)";
        return nullptr;
    }
    for (std::uint32_t i = 0; i < stemCount && ! r.failed; ++i)
        impl->names.push_back (r.str());

    std::map<std::string, Tensor> tensors;
    const auto tensorCount = r.u32();
    for (std::uint32_t t = 0; t < tensorCount && ! r.failed; ++t)
    {
        Tensor tensor;
        const auto name = r.str();
        const auto dtype = r.u32();
        const auto ndims = r.u32();
        if (ndims == 0 || ndims > 4 || dtype > 1)
        {
            r.failed = true;
            break;
        }
        Size count = 1;
        for (std::uint32_t d = 0; d < ndims; ++d)
        {
            const auto dim = r.u32();
            if (dim == 0 || dim > (1u << 24))
                r.failed = true;
            tensor.dims.push_back (static_cast<int> (dim));
            count *= dim;
        }
        if (r.failed || count > (Size (1) << 28))
        {
            r.failed = true;
            break;
        }
        tensor.data.resize (count);
        if (dtype == 0)
        {
            for (Size i = 0; i < count && ! r.failed; ++i)
            {
                const auto bits = r.u32();
                std::memcpy (&tensor.data[i], &bits, sizeof (float));
            }
        }
        else
        {
            const Size bytesNeeded = count * 2;
            if (bytesNeeded > bytes.size() - r.pos)
            {
                r.failed = true;
                break;
            }
            const auto* p = reinterpret_cast<const unsigned char*> (bytes.data() + r.pos);
            for (Size i = 0; i < count; ++i)
                tensor.data[i] = halfToFloat (static_cast<std::uint16_t> (p[2 * i] | (p[2 * i + 1] << 8)));
            r.pos += bytesNeeded;
        }
        tensors[name] = std::move (tensor);
    }
    if (r.failed)
    {
        error = "broken stem model (truncated or malformed): " + path;
        return nullptr;
    }

    auto fetch = [&] (const std::string& name, std::initializer_list<int> dims, std::vector<float>& dst) -> bool
    {
        const auto it = tensors.find (name);
        if (it == tensors.end() || it->second.dims != std::vector<int> (dims))
        {
            error = "broken stem model (tensor " + name + ")";
            return false;
        }
        dst = std::move (it->second.data);
        return true;
    };

    auto foldNorm = [] (Layer& l)
    {
        // [gamma, beta, mean, variance] -> scale, shift (Keras epsilon 1e-3).
        std::vector<float> folded (sz (2 * l.out));
        for (int c = 0; c < l.out; ++c)
        {
            const float gamma = l.bn[sz (c)], beta = l.bn[sz (l.out + c)];
            const float mean = l.bn[sz (2 * l.out + c)], var = l.bn[sz (3 * l.out + c)];
            const float scale = gamma / std::sqrt (var + 1.0e-3f);
            folded[sz (c)] = scale;
            folded[sz (l.out + c)] = beta - mean * scale;
        }
        l.bn = std::move (folded);
    };

    impl->nets.resize (stemCount);
    for (std::uint32_t n = 0; n < stemCount; ++n)
    {
        auto& net = impl->nets[n];
        const std::string s = "s" + std::to_string (n) + "/";
        int in = 2;
        for (int i = 0; i < 6; ++i)
        {
            Layer& l = net.enc[i];
            l.in = in;
            l.out = encChannels[i];
            const std::string p = s + "enc" + std::to_string (i) + "/";
            if (! fetch (p + "w", { l.out, l.in * 25 }, l.w) || ! fetch (p + "b", { l.out }, l.b))
                return nullptr;
            if (i < 5)
            {
                if (! fetch (p + "bn", { 4, l.out }, l.bn))
                    return nullptr;
                foldNorm (l);
            }
            l.w = packRows (l.w, l.out, l.in * 25);
            in = l.out;
        }
        for (int i = 0; i < 6; ++i)
        {
            Layer& l = net.dec[i];
            l.in = i == 0 ? encChannels[5] : 2 * decChannels[i - 1];
            l.out = decChannels[i];
            const std::string p = s + "dec" + std::to_string (i) + "/";
            if (! fetch (p + "w", { l.out * 25, l.in }, l.w) || ! fetch (p + "b", { l.out }, l.b)
                || ! fetch (p + "bn", { 4, l.out }, l.bn))
                return nullptr;
            foldNorm (l);
            l.w = packRows (l.w, l.out * 25, l.in);
        }
        if (! fetch (s + "final/w", { 2, 16 }, net.finalW) || ! fetch (s + "final/b", { 2 }, net.finalB))
            return nullptr;
    }

    return std::unique_ptr<UNetMaskNetwork> (new UNetMaskNetwork (std::move (impl)));
}

UNetMaskNetwork::UNetMaskNetwork (std::unique_ptr<Impl> i) : impl (std::move (i)) {}
UNetMaskNetwork::~UNetMaskNetwork() = default;

int UNetMaskNetwork::numStems() const { return static_cast<int> (impl->nets.size()); }
std::vector<std::string> UNetMaskNetwork::stemNames() const { return impl->names; }

bool UNetMaskNetwork::run (const std::vector<float>& input, int batch, int frames, int bins,
                           std::vector<std::vector<float>>& outputs)
{
    if (batch < 1 || frames < 64 || bins < 64 || frames % 64 != 0 || bins % 64 != 0
        || input.size() != sz (batch) * 2 * sz (frames) * sz (bins))
    {
        lastError = "unsupported input shape (frames and bins must be multiples of 64)";
        return false;
    }
    const Size item = 2 * sz (frames) * sz (bins);
    outputs.resize (impl->nets.size());
    for (Size s = 0; s < impl->nets.size(); ++s)
    {
        outputs[s].resize (input.size());
        for (int b = 0; b < batch; ++b)
            impl->runStem (impl->nets[s], input.data() + sz (b) * item, frames, bins, outputs[s].data() + sz (b) * item);
    }
    lastError.clear();
    return true;
}

} // namespace samplex::core::stems
