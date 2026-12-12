#include "samplex/core/Flip.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace samplex::core
{

const char* flipAlgorithmName (FlipAlgorithm a) noexcept
{
    switch (a)
    {
        case FlipAlgorithm::automatic:   return "Auto";
        case FlipAlgorithm::drumKit:     return "Drum kit";
        case FlipAlgorithm::melodicChop: return "Melodic chop";
        case FlipAlgorithm::reorder:     return "Chop & re-order";
    }
    return "Auto";
}

namespace
{
    int padCount (float density) { return std::clamp (4 + static_cast<int> (std::lround (std::clamp (density, 0.0f, 1.0f) * 12.0f)), 4, 16); }

    double rmsOf (const AudioAsset& a, SourceRange r)
    {
        r.end = std::min (r.end, a.framesAvailable());
        if (r.end <= r.start)
            return 0.0;
        double s = 0.0;
        const auto step = std::max<SamplePosition> (1, r.length() / 4096);
        SamplePosition n = 0;
        for (auto i = r.start; i < r.end; i += step, ++n)
            for (int c = 0; c < a.numChannels(); ++c)
            {
                const double x = a.channel (c)[i];
                s += x * x;
            }
        return std::sqrt (s / static_cast<double> (std::max<SamplePosition> (1, n) * a.numChannels()));
    }

    /** Nearest hit within +-tolerance, else the position itself. Cuts never move after a hit. */
    SamplePosition snapToHit (const SampleAnalysis& an, SamplePosition pos, SamplePosition tolerance)
    {
        SamplePosition best = pos, bestDist = tolerance + 1;
        for (const auto& h : an.hits)
        {
            const auto d = std::abs (h.position - pos);
            if (d < bestDist)
            {
                best = h.position;
                bestDist = d;
            }
        }
        return best;
    }

    std::string numbered (const char* base, int n)
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), "%s %d", base, n);
        return buf;
    }

    float pickPitch (FlipRandom& rng, float variation)
    {
        if (rng.uniform() >= variation * 0.6f)
            return 0.0f;
        static const float steps[] = { 5.0f, 7.0f, -5.0f, -7.0f, 12.0f, -12.0f, 3.0f, -2.0f };
        return steps[rng.below (8)];
    }

    // ---------------------------------------------------------------- drum kit
    void drumKit (const AudioAsset& a, const SampleAnalysis& an, const FlipSettings& s, FlipResult& out)
    {
        FlipRandom rng (s.seed);
        const int perRow = std::clamp ((padCount (s.density) + 3) / 4, 1, 4);
        const double rate = a.sampleRate();

        struct Row { HitClass cls; const char* name; double maxMs; int colour; int choke; };
        const Row rows[] = {
            { HitClass::kick,  "KICK",  450.0, 0,  0 },
            { HitClass::snare, "SNARE", 400.0, 4,  0 },
            { HitClass::hat,   "HAT",   180.0, 3,  1 },
            { HitClass::perc,  "PERC",  350.0, 10, 0 },
        };

        for (int row = 0; row < 4; ++row)
        {
            const auto& r = rows[row];
            std::vector<size_t> idx;
            for (size_t i = 0; i < an.hits.size(); ++i)
            {
                auto cls = an.hits[i].cls;
                if (cls == HitClass::tonal)
                    cls = HitClass::perc;
                if (cls == r.cls)
                    idx.push_back (i);
            }

            // Strongest first; variation lets weaker hits move up.
            std::vector<std::pair<float, size_t>> ranked;
            for (const auto i : idx)
                ranked.push_back ({ an.hits[i].strength * (1.0f - s.variation * 0.8f * rng.uniform()), i });
            std::sort (ranked.begin(), ranked.end(), [] (auto& x, auto& y) { return x.first > y.first; });

            // Skip near-duplicates (same level and brightness): a kit wants different hits.
            std::vector<size_t> chosen;
            for (const auto& [score, i] : ranked)
            {
                if (static_cast<int> (chosen.size()) >= perRow)
                    break;
                const auto& h = an.hits[i];
                const bool dup = std::any_of (chosen.begin(), chosen.end(), [&] (size_t j)
                {
                    const auto& o = an.hits[j];
                    return std::abs (o.centroidHz - h.centroidHz) < 0.04f * std::max (o.centroidHz, h.centroidHz)
                        && std::abs (o.strength - h.strength) < 0.05f * std::max (o.strength, h.strength);
                });
                if (! dup || ranked.size() <= static_cast<size_t> (perRow))
                    chosen.push_back (i);
            }
            std::sort (chosen.begin(), chosen.end(), [&] (size_t x, size_t y) { return an.hits[x].strength > an.hits[y].strength; });

            for (size_t k = 0; k < chosen.size(); ++k)
            {
                const auto i = chosen[k];
                const auto start = an.hits[i].position;
                const auto next = i + 1 < an.hits.size() ? an.hits[i + 1].position : an.range.end;
                const auto end = std::min ({ next, an.range.end, start + static_cast<SamplePosition> (rate * r.maxMs / 1000.0) });
                if (end - start < 64)
                    continue;

                FlipCue c;
                c.pad = row * 4 + static_cast<int> (k);
                c.range = { start, end };
                c.name = numbered (r.name, static_cast<int> (k) + 1);
                c.playback.mode = PlayMode::oneShot;
                c.playback.chokeGroup = r.choke;
                c.playback.releaseMs = 30.0f;
                c.colourIndex = r.colour + static_cast<int> (k);
                out.cues.push_back (std::move (c));
            }
        }

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Drum loop: %d kick, %d snare/clap, %d hat, %d perc hits found",
                       an.count (HitClass::kick), an.count (HitClass::snare), an.count (HitClass::hat),
                       an.count (HitClass::perc) + an.count (HitClass::tonal));
        out.summary = buf;
    }

    // ------------------------------------------------------------ melodic chop
    void melodicChop (const AudioAsset& a, const SampleAnalysis& an, const FlipSettings& s, FlipResult& out)
    {
        FlipRandom rng (s.seed);
        const int pads = padCount (s.density);
        const double rate = a.sampleRate();
        const auto total = an.range.length();

        // Candidate phrases: on the beat grid if there is a tempo, else from hit to hit.
        struct Cand { SourceRange r; double score; };
        std::vector<Cand> cands;

        if (an.beatFrames > 0.0)
        {
            const double lengthsInBeats[] = { 1.0, 2.0, 4.0 };
            const auto tol = static_cast<SamplePosition> (an.beatFrames / 8.0);
            for (const double beats : lengthsInBeats)
            {
                const auto len = static_cast<SamplePosition> (an.beatFrames * beats);
                if (len >= total)
                    continue;
                // Grid positions from the first beat, backwards to the start and forward to the end.
                double g = static_cast<double> (an.firstBeat);
                while (g - an.beatFrames >= static_cast<double> (an.range.start))
                    g -= an.beatFrames;
                for (; g + static_cast<double> (len) <= static_cast<double> (an.range.end); g += an.beatFrames)
                {
                    const auto st = std::max (an.range.start, snapToHit (an, static_cast<SamplePosition> (g), tol));
                    const auto en = std::min (an.range.end, st + len);
                    cands.push_back ({ { st, en }, 0.0 });
                }
            }
        }
        else
        {
            const auto maxLen = static_cast<SamplePosition> (rate * 2.0);
            for (size_t i = 0; i < an.hits.size(); ++i)
            {
                const auto st = an.hits[i].position;
                auto en = i + 1 < an.hits.size() ? an.hits[i + 1].position : an.range.end;
                // Join very short hits into phrases of at least 250 ms.
                for (size_t j = i + 1; en - st < static_cast<SamplePosition> (rate * 0.25) && j < an.hits.size(); ++j)
                    en = j + 1 < an.hits.size() ? an.hits[j + 1].position : an.range.end;
                cands.push_back ({ { st, std::min (en, st + maxLen) }, 0.0 });
            }
            if (cands.empty())
            {
                const auto len = std::max<SamplePosition> (64, total / pads);
                for (auto p = an.range.start; p + 64 <= an.range.end; p += len)
                    cands.push_back ({ { p, std::min (an.range.end, p + len) }, 0.0 });
            }
        }

        // Score: loudness (phrases that carry the sample) plus a small bonus for starting on a hit.
        double maxRms = 1e-9;
        for (auto& c : cands)
        {
            c.score = rmsOf (a, c.r);
            maxRms = std::max (maxRms, c.score);
        }
        for (auto& c : cands)
        {
            const bool onHit = std::any_of (an.hits.begin(), an.hits.end(), [&] (const Hit& h) { return h.position == c.r.start; });
            c.score = c.score / maxRms + (onHit ? 0.15 : 0.0) + s.variation * 0.6 * rng.uniform();
        }
        std::sort (cands.begin(), cands.end(), [] (const Cand& x, const Cand& y) { return x.score > y.score; });

        // Greedy pick with little overlap so the pads cover different parts of the sample.
        std::vector<SourceRange> picked;
        for (int pass = 0; pass < 2 && static_cast<int> (picked.size()) < pads; ++pass)
            for (const auto& c : cands)
            {
                if (static_cast<int> (picked.size()) >= pads || c.score < 0.05)
                    break;
                const bool clash = std::any_of (picked.begin(), picked.end(), [&] (SourceRange p)
                {
                    const auto overlap = std::min (p.end, c.r.end) - std::max (p.start, c.r.start);
                    return p == c.r || (pass == 0 && overlap > c.r.length() / 4);
                });
                if (! clash)
                    picked.push_back (c.r);
            }

        // Pads in time order: the flip reads left to right like the sample.
        std::sort (picked.begin(), picked.end(), [] (SourceRange x, SourceRange y) { return x.start < y.start; });

        for (size_t i = 0; i < picked.size(); ++i)
        {
            FlipCue c;
            c.pad = static_cast<int> (i);
            c.range = picked[i];
            c.name = numbered ("CHOP", static_cast<int> (i) + 1);
            c.playback.mode = PlayMode::gate;
            c.playback.releaseMs = 40.0f;
            c.playback.pitchSemitones = pickPitch (rng, s.variation);
            c.playback.reverse = rng.uniform() < s.variation * 0.15f;
            c.colourIndex = static_cast<int> (i);
            if (c.playback.reverse)
                c.name += " REV";
            out.cues.push_back (std::move (c));
        }

        char buf[160];
        if (an.bpm > 0.0)
            std::snprintf (buf, sizeof (buf), "Melodic: %.1f BPM, key %s, %d phrases on the beat grid",
                           an.bpm, an.keyConfidence > 0.2f ? keyName (an.keyRoot, an.minor) : "unclear", static_cast<int> (picked.size()));
        else
            std::snprintf (buf, sizeof (buf), "Melodic: no steady tempo, %d phrases from the hits", static_cast<int> (picked.size()));
        out.summary = buf;
    }

    // ---------------------------------------------------------- chop & re-order
    void reorder (const AudioAsset& a, const SampleAnalysis& an, const FlipSettings& s, FlipResult& out)
    {
        FlipRandom rng (s.seed);
        const int pads = padCount (s.density);
        const auto total = an.range.length();
        (void) a;

        // Slice the whole range into `pads` equal musical parts (beats if there is a tempo).
        double step = static_cast<double> (total) / pads;
        if (an.beatFrames > 0.0)
        {
            const double beats = static_cast<double> (total) / an.beatFrames;
            const double perPad = std::max (0.5, std::round (beats / pads * 2.0) / 2.0);
            step = perPad * an.beatFrames;
        }

        std::vector<SourceRange> slices;
        const auto tol = static_cast<SamplePosition> (step / 8.0);
        for (int i = 0; i < pads; ++i)
        {
            const auto st = snapToHit (an, an.range.start + static_cast<SamplePosition> (step * i), tol);
            if (st >= an.range.end - 64)
                break;
            slices.push_back ({ std::max (an.range.start, st), an.range.end });
        }
        for (size_t i = 0; i + 1 < slices.size(); ++i)
            slices[i].end = slices[i + 1].start;
        slices.erase (std::remove_if (slices.begin(), slices.end(), [] (SourceRange r) { return r.length() < 64; }), slices.end());

        // Seeded shuffle of the pad order (Fisher-Yates); variation adds pitch / reverse.
        std::vector<int> order (slices.size());
        for (size_t i = 0; i < order.size(); ++i)
            order[i] = static_cast<int> (i);
        for (size_t i = order.size(); i > 1; --i)
            std::swap (order[i - 1], order[static_cast<size_t> (rng.below (static_cast<int> (i)))]);

        for (size_t p = 0; p < order.size(); ++p)
        {
            const auto i = static_cast<size_t> (order[p]);
            FlipCue c;
            c.pad = static_cast<int> (p);
            c.range = slices[i];
            c.name = numbered ("SLICE", static_cast<int> (i) + 1);
            c.playback.mode = PlayMode::oneShot;
            c.playback.mono = true;
            c.playback.pitchSemitones = pickPitch (rng, s.variation * 0.5f);
            c.playback.reverse = rng.uniform() < s.variation * 0.2f;
            c.colourIndex = static_cast<int> (i);
            out.cues.push_back (std::move (c));
        }

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Re-order: %d slices%s, shuffled (seed %u)", static_cast<int> (slices.size()),
                       an.beatFrames > 0.0 ? " on the beat grid" : "", s.seed);
        out.summary = buf;
    }
}

FlipResult generateFlip (const AudioAsset& a, const SampleAnalysis& an, const FlipSettings& settings)
{
    FlipResult out;
    auto s = settings;
    s.density = std::clamp (s.density, 0.0f, 1.0f);
    s.variation = std::clamp (s.variation, 0.0f, 1.0f);

    if (an.range.length() < 256)
    {
        out.summary = "Sample too short to flip";
        return out;
    }

    auto algo = s.algorithm;
    if (algo == FlipAlgorithm::automatic)
        algo = an.drumLoop ? FlipAlgorithm::drumKit : FlipAlgorithm::melodicChop;
    out.used = algo;

    switch (algo)
    {
        case FlipAlgorithm::drumKit:     drumKit (a, an, s, out); break;
        case FlipAlgorithm::reorder:     reorder (a, an, s, out); break;
        case FlipAlgorithm::melodicChop:
        case FlipAlgorithm::automatic:   melodicChop (a, an, s, out); break;
    }

    // A drum kit with almost no classified hits falls back to a melodic chop.
    if (algo == FlipAlgorithm::drumKit && out.cues.size() < 2)
    {
        out = {};
        out.used = FlipAlgorithm::melodicChop;
        melodicChop (a, an, s, out);
    }

    for (auto& c : out.cues)
        c.colourIndex = ((c.colourIndex % 16) + 16) % 16;

    return out;
}

} // namespace samplex::core
