#include "samplex/core/Flip.h"

#include "samplex/core/Heritage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace samplex::core
{

// Techniques follow common producer practice, from public guides (see docs/FLIP_ENGINE.md):
// transient and grid chops, short stabs, chops played as a melody in key, stutter/micro chops,
// rearranged and reversed slices, pitching up (sped-up soul) or down, vintage sampler colour.
// All rules, no trained model. Every cue plays as gate: it sounds while the note is held.

const char* flipAlgorithmName (FlipAlgorithm a) noexcept
{
    switch (a)
    {
        case FlipAlgorithm::automatic:   return "Auto";
        case FlipAlgorithm::drumKit:     return "Drum kit";
        case FlipAlgorithm::melodicChop: return "Melodic chop";
        case FlipAlgorithm::reorder:     return "Chop & re-order";
        case FlipAlgorithm::stabs:       return "Stabs";
        case FlipAlgorithm::keyChops:    return "Key chops (melody)";
        case FlipAlgorithm::stutter:     return "Stutter / micro chops";
        case FlipAlgorithm::rearrange:   return "Rearrange & reverse";
        case FlipAlgorithm::pitchedUp:   return "Pitched up";
        case FlipAlgorithm::pitchedDown: return "Pitched down";
        case FlipAlgorithm::halfSpeed:   return "Half speed";
        case FlipAlgorithm::doubleSpeed: return "Double speed";
        case FlipAlgorithm::shortChops:  return "Short chops (vocal-style)";
        case FlipAlgorithm::hybrid:      return "Hybrid (drums + chops)";
    }
    return "Auto";
}

FlipVibeInfo flipVibeInfo (FlipVibe v) noexcept
{
    switch (v)
    {
        case FlipVibe::any:          return { "Any", "Different techniques, no fixed direction", MediaType::clean };
        case FlipVibe::goldenEra:    return { "Golden Era", "Chopped and re-ordered stabs, gritty 12-bit colour", MediaType::vinyl };
        case FlipVibe::boomBap:      return { "Boom Bap", "Punchy stabs, drum hits and loops, warm 12-bit colour", MediaType::vinyl };
        case FlipVibe::darkTrap:     return { "Dark Trap", "Slowed, half speed and reversed chops, clean and deep", MediaType::clean };
        case FlipVibe::neoSoul:      return { "Neo-Soul", "Chords and phrases played in key, warm tape", MediaType::reel };
        case FlipVibe::rnb:          return { "R&B", "Smooth phrases and short chops, slightly pitched up", MediaType::reel };
        case FlipVibe::loFi:         return { "Lo-Fi", "Slowed phrases, dark 12-bit, worn cassette", MediaType::cassette };
        case FlipVibe::house:        return { "House", "Eighth-note slices, stutters and short chops, clean", MediaType::clean };
        case FlipVibe::cinematic:    return { "Cinematic", "Long, slow and reversed phrases with soft fades", MediaType::reel };
        case FlipVibe::experimental: return { "Experimental", "Micro chops, double speed, reversed slices", MediaType::cassette };
    }
    return { "Any", "", MediaType::clean };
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

    /** Nearest hit within +-tolerance, else the position itself. */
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
        char buf[40];
        std::snprintf (buf, sizeof (buf), "%s %d", base, n);
        return buf;
    }

    /** Musical pitch choices: fourths, fifths, octaves, a minor third (common chop moves). */
    float pickPitch (FlipRandom& rng, float variation)
    {
        if (rng.uniform() >= variation * 0.6f)
            return 0.0f;
        static const float steps[] = { 5.0f, 7.0f, -5.0f, -7.0f, 12.0f, -12.0f, 3.0f, -2.0f };
        return steps[rng.below (8)];
    }

    /** Gate playback: sounds while held, short release so chops stay tight. */
    CuePlayback gate (float releaseMs)
    {
        CuePlayback pb;
        pb.mode = PlayMode::gate;
        pb.releaseMs = releaseMs;
        pb.attackMs = 1.0f;
        return pb;
    }

    struct Ctx
    {
        const AudioAsset& a;
        const SampleAnalysis& an;
        FlipSettings s;
        FlipRandom rng;
        int pads;
        double rate;
        [[nodiscard]] SamplePosition ms (double m) const { return static_cast<SamplePosition> (rate * m / 1000.0); }
        [[nodiscard]] bool hasGrid() const { return an.beatFrames > 0.0; }
        /** Frames for a number of beats; without a tempo, 90 BPM is assumed. */
        [[nodiscard]] SamplePosition beats (double b) const
        {
            return static_cast<SamplePosition> ((hasGrid() ? an.beatFrames : rate * 60.0 / 90.0) * b);
        }
    };

    // ------------------------------------------------------------------ phrases
    struct Cand
    {
        SourceRange r;
        double score = 0.0;
    };

    /** Phrases of the given lengths (in beats) on the grid, or from hit to hit without one,
        scored by level, a start on a hit and randomness (variation). Sorted best first. */
    std::vector<Cand> phrases (Ctx& c, std::initializer_list<double> lengthsInBeats)
    {
        std::vector<Cand> cands;
        const auto total = c.an.range.length();

        if (c.hasGrid())
        {
            const auto tol = static_cast<SamplePosition> (c.an.beatFrames / 8.0);
            for (const double b : lengthsInBeats)
            {
                const auto len = c.beats (b);
                if (len >= total || len < 64)
                    continue;
                double g = static_cast<double> (c.an.firstBeat);
                while (g - c.an.beatFrames >= static_cast<double> (c.an.range.start))
                    g -= c.an.beatFrames;
                for (; g + static_cast<double> (len) <= static_cast<double> (c.an.range.end); g += c.an.beatFrames)
                {
                    const auto st = std::max (c.an.range.start, snapToHit (c.an, static_cast<SamplePosition> (g), tol));
                    cands.push_back ({ { st, std::min (c.an.range.end, st + len) }, 0.0 });
                }
            }
        }
        else
        {
            const double maxBeats = *std::max_element (lengthsInBeats.begin(), lengthsInBeats.end());
            const auto maxLen = std::max<SamplePosition> (c.ms (150.0), c.beats (maxBeats));
            const auto minLen = std::min (c.ms (250.0), maxLen);
            for (size_t i = 0; i < c.an.hits.size(); ++i)
            {
                const auto st = c.an.hits[i].position;
                auto en = i + 1 < c.an.hits.size() ? c.an.hits[i + 1].position : c.an.range.end;
                for (size_t j = i + 1; en - st < minLen && j < c.an.hits.size(); ++j)
                    en = j + 1 < c.an.hits.size() ? c.an.hits[j + 1].position : c.an.range.end;
                cands.push_back ({ { st, std::min (en, st + maxLen) }, 0.0 });
            }
            if (cands.empty())
            {
                const auto len = std::max<SamplePosition> (64, total / c.pads);
                for (auto p = c.an.range.start; p + 64 <= c.an.range.end; p += len)
                    cands.push_back ({ { p, std::min (c.an.range.end, p + len) }, 0.0 });
            }
        }

        double maxRms = 1e-9;
        for (auto& cd : cands)
        {
            cd.score = rmsOf (c.a, cd.r);
            maxRms = std::max (maxRms, cd.score);
        }
        for (auto& cd : cands)
        {
            const bool onHit = std::any_of (c.an.hits.begin(), c.an.hits.end(), [&] (const Hit& h) { return h.position == cd.r.start; });
            cd.score = cd.score / maxRms + (onHit ? 0.15 : 0.0) + (0.15 + c.s.variation * 0.7) * c.rng.uniform();
        }
        std::sort (cands.begin(), cands.end(), [] (const Cand& x, const Cand& y) { return x.score > y.score; });
        return cands;
    }

    /** Greedy pick with little overlap, so the pads cover different parts of the sample. */
    std::vector<SourceRange> pickSpread (const std::vector<Cand>& cands, int count, double maxOverlap = 0.25)
    {
        std::vector<SourceRange> picked;
        for (int pass = 0; pass < 2 && static_cast<int> (picked.size()) < count; ++pass)
            for (const auto& cd : cands)
            {
                if (static_cast<int> (picked.size()) >= count || cd.score < 0.05)
                    break;
                const bool clash = std::any_of (picked.begin(), picked.end(), [&] (SourceRange p)
                {
                    const auto overlap = std::min (p.end, cd.r.end) - std::max (p.start, cd.r.start);
                    return p == cd.r || (pass == 0 && static_cast<double> (overlap) > static_cast<double> (cd.r.length()) * maxOverlap);
                });
                if (! clash)
                    picked.push_back (cd.r);
            }
        return picked;
    }

    void addCue (FlipResult& out, int pad, SourceRange r, std::string name, CuePlayback pb, int colour)
    {
        FlipCue c;
        c.pad = pad;
        c.range = r;
        c.name = std::move (name);
        c.playback = pb;
        c.colourIndex = colour;
        out.cues.push_back (std::move (c));
    }

    const char* keyText (const SampleAnalysis& an) { return an.keyConfidence > 0.2f ? keyName (an.keyRoot, an.minor) : "unclear"; }

    // ---------------------------------------------------------------- drum kit
    void drumKit (Ctx& c, FlipResult& out)
    {
        const int perRow = std::clamp ((c.pads + 3) / 4, 1, 4);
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
            std::vector<std::pair<float, size_t>> ranked;
            for (size_t i = 0; i < c.an.hits.size(); ++i)
            {
                auto cls = c.an.hits[i].cls;
                if (cls == HitClass::tonal)
                    cls = HitClass::perc;
                if (cls == r.cls)
                    ranked.push_back ({ c.an.hits[i].strength * (1.0f - c.s.variation * 0.8f * c.rng.uniform()), i });
            }
            std::sort (ranked.begin(), ranked.end(), [] (auto& x, auto& y) { return x.first > y.first; });

            // Different hits make a better kit: skip near-duplicates (same level and brightness).
            std::vector<size_t> chosen;
            for (const auto& [score, i] : ranked)
            {
                if (static_cast<int> (chosen.size()) >= perRow)
                    break;
                const auto& h = c.an.hits[i];
                const bool dup = std::any_of (chosen.begin(), chosen.end(), [&] (size_t j)
                {
                    const auto& o = c.an.hits[j];
                    return std::abs (o.centroidHz - h.centroidHz) < 0.04f * std::max (o.centroidHz, h.centroidHz)
                        && std::abs (o.strength - h.strength) < 0.05f * std::max (o.strength, h.strength);
                });
                if (! dup || ranked.size() <= static_cast<size_t> (perRow))
                    chosen.push_back (i);
            }
            std::sort (chosen.begin(), chosen.end(), [&] (size_t x, size_t y) { return c.an.hits[x].strength > c.an.hits[y].strength; });

            for (size_t k = 0; k < chosen.size(); ++k)
            {
                const auto i = chosen[k];
                const auto start = c.an.hits[i].position;
                const auto next = i + 1 < c.an.hits.size() ? c.an.hits[i + 1].position : c.an.range.end;
                const auto end = std::min ({ next, c.an.range.end, start + c.ms (r.maxMs) });
                if (end - start < 64)
                    continue;

                auto pb = gate (40.0f);
                pb.chokeGroup = r.choke;
                // Variation: tuned drums (jungle-style snares, deeper kicks), +-2..3 semitones.
                if (c.rng.uniform() < c.s.variation * 0.5f)
                    pb.pitchSemitones = static_cast<float> (c.rng.below (2) == 0 ? -(2 + c.rng.below (2)) : (2 + c.rng.below (2)));
                addCue (out, row * 4 + static_cast<int> (k), { start, end }, numbered (r.name, static_cast<int> (k) + 1), pb, r.colour + static_cast<int> (k));
            }
        }

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Drum kit: %d kick, %d snare/clap, %d hat, %d other hits found",
                       c.an.count (HitClass::kick), c.an.count (HitClass::snare), c.an.count (HitClass::hat),
                       c.an.count (HitClass::perc) + c.an.count (HitClass::tonal));
        out.summary = buf;
    }

    // ------------------------------------------------- melodic chop / pitched
    void phraseChop (Ctx& c, FlipResult& out, const char* base, float pitchMin, float pitchMax)
    {
        const auto picked = [&]
        {
            auto p = pickSpread (phrases (c, { 1.0, 2.0, 4.0 }), c.pads);
            std::sort (p.begin(), p.end(), [] (SourceRange x, SourceRange y) { return x.start < y.start; });
            return p;
        }();

        const bool shifted = pitchMin != 0.0f || pitchMax != 0.0f;
        const int lo = static_cast<int> (pitchMin), hi = static_cast<int> (pitchMax);
        const int common = shifted ? lo + c.rng.below (hi - lo + 1) : 0;
        for (size_t i = 0; i < picked.size(); ++i)
        {
            auto pb = gate (40.0f);
            if (shifted)
            {
                // Pitched styles: a whole-semitone shift in the range, most chops the same,
                // so they still sit together; variation lets single chops leave the group.
                pb.pitchSemitones = static_cast<float> (c.rng.uniform() < c.s.variation * 0.4f ? lo + c.rng.below (hi - lo + 1) : common);
            }
            else
                pb.pitchSemitones = pickPitch (c.rng, c.s.variation);
            pb.reverse = c.rng.uniform() < c.s.variation * 0.15f;
            auto name = numbered (base, static_cast<int> (i) + 1);
            if (pb.reverse)
                name += " REV";
            addCue (out, static_cast<int> (i), picked[i], name, pb, static_cast<int> (i));
        }

        char buf[160];
        if (c.hasGrid())
            std::snprintf (buf, sizeof (buf), "%s: %.1f BPM, key %s, %d phrases from the whole sample", base, c.an.bpm, keyText (c.an), static_cast<int> (picked.size()));
        else
            std::snprintf (buf, sizeof (buf), "%s: no steady tempo, %d phrases from the hits", base, static_cast<int> (picked.size()));
        out.summary = buf;
    }

    // --------------------------------------------------------------- re-order
    std::vector<SourceRange> gridSlices (Ctx& c, double beatsPerSlice, int maxCount)
    {
        const auto total = c.an.range.length();
        double step = c.hasGrid() ? beatsPerSlice * c.an.beatFrames : static_cast<double> (total) / std::max (1, maxCount);
        step = std::max (step, static_cast<double> (c.ms (40.0)));
        std::vector<SourceRange> slices;
        const auto tol = static_cast<SamplePosition> (step / 8.0);
        for (double p = static_cast<double> (c.an.range.start); p < static_cast<double> (c.an.range.end) - 64.0; p += step)
            slices.push_back ({ std::max (c.an.range.start, snapToHit (c.an, static_cast<SamplePosition> (p), tol)), c.an.range.end });
        for (size_t i = 0; i + 1 < slices.size(); ++i)
            slices[i].end = slices[i + 1].start;
        slices.erase (std::remove_if (slices.begin(), slices.end(), [] (SourceRange r) { return r.length() < 64; }), slices.end());
        return slices;
    }

    void reorder (Ctx& c, FlipResult& out)
    {
        const auto total = c.an.range.length();
        double perPad = 1.0;
        if (c.hasGrid())
            perPad = std::max (0.5, std::round (static_cast<double> (total) / c.an.beatFrames / c.pads * 2.0) / 2.0);
        auto slices = gridSlices (c, perPad, c.pads);
        if (static_cast<int> (slices.size()) > c.pads)
            slices.resize (static_cast<size_t> (c.pads));

        std::vector<int> order (slices.size());
        for (size_t i = 0; i < order.size(); ++i)
            order[i] = static_cast<int> (i);
        for (size_t i = order.size(); i > 1; --i)
            std::swap (order[i - 1], order[static_cast<size_t> (c.rng.below (static_cast<int> (i)))]);

        for (size_t p = 0; p < order.size(); ++p)
        {
            const auto i = static_cast<size_t> (order[p]);
            auto pb = gate (25.0f);
            pb.mono = true;
            pb.pitchSemitones = pickPitch (c.rng, c.s.variation * 0.5f);
            pb.reverse = c.rng.uniform() < c.s.variation * 0.2f;
            addCue (out, static_cast<int> (p), slices[i], numbered ("SLICE", static_cast<int> (i) + 1), pb, static_cast<int> (i));
        }

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Chop & re-order: %d slices%s, shuffled", static_cast<int> (slices.size()), c.hasGrid() ? " on the beat grid" : "");
        out.summary = buf;
    }

    // ------------------------------------------------------------------ stabs
    void stabs (Ctx& c, FlipResult& out)
    {
        // Short chops on the strongest hits (tonal and percussive both work).
        std::vector<std::pair<float, size_t>> ranked;
        for (size_t i = 0; i < c.an.hits.size(); ++i)
            ranked.push_back ({ c.an.hits[i].strength * (0.6f + 0.4f * c.rng.uniform()) + c.s.variation * 0.3f * c.rng.uniform(), i });
        std::sort (ranked.begin(), ranked.end(), [] (auto& x, auto& y) { return x.first > y.first; });

        const double lengths[] = { 0.25, 0.5, 0.5, 1.0 / 3.0 }; // beats
        int pad = 0;
        for (const auto& [score, i] : ranked)
        {
            if (pad >= c.pads)
                break;
            const auto st = c.an.hits[i].position;
            const auto next = i + 1 < c.an.hits.size() ? c.an.hits[i + 1].position : c.an.range.end;
            auto len = c.hasGrid() ? c.beats (lengths[c.rng.below (4)]) : c.ms (120.0 + 180.0 * c.rng.uniform());
            len = std::max (c.ms (60.0), std::min (len, next - st + c.ms (60.0)));
            const SourceRange r { st, std::min (c.an.range.end, st + len) };
            if (r.length() < 64)
                continue;
            auto pb = gate (30.0f);
            pb.pitchSemitones = pickPitch (c.rng, 0.3f + c.s.variation * 0.7f);
            addCue (out, pad, r, numbered ("STAB", pad + 1), pb, (pad * 5) % 16);
            ++pad;
        }
        std::sort (out.cues.begin(), out.cues.end(), [] (const FlipCue& x, const FlipCue& y) { return x.range.start < y.range.start; });
        for (size_t k = 0; k < out.cues.size(); ++k)
        {
            out.cues[k].pad = static_cast<int> (k);
            out.cues[k].name = numbered ("STAB", static_cast<int> (k) + 1);
        }

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Stabs: %d short chops on the strongest hits", pad);
        out.summary = buf;
    }

    // -------------------------------------------------------------- key chops
    void keyChops (Ctx& c, FlipResult& out)
    {
        // One phrase (or two with more variation) played on the scale of the detected key:
        // pad 1 an octave down, then up the scale, so the pads play a melody.
        auto cands = phrases (c, { 0.5, 1.0 });
        if (cands.empty())
            return;
        const int choice = c.rng.below (std::min<int> (3, static_cast<int> (cands.size())));
        const auto first = cands[static_cast<size_t> (choice)].r;
        auto second = first;
        if (c.s.variation > 0.5f && cands.size() > 1)
        {
            const auto spread = pickSpread (cands, 2, 0.0);
            if (spread.size() > 1)
                second = spread[1] == first ? spread[0] : spread[1];
        }

        const bool minor = c.an.keyConfidence > 0.2f ? c.an.minor : true;
        static const int minorSteps[] = { 0, 2, 3, 5, 7, 8, 10 };
        static const int majorSteps[] = { 0, 2, 4, 5, 7, 9, 11 };
        const int* steps = minor ? minorSteps : majorSteps;

        for (int p = 0; p < c.pads; ++p)
        {
            const int degree = p - 7; // pad 8 (index 7) = original pitch
            const int octave = degree >= 0 ? degree / 7 : -((-degree + 6) / 7);
            const int idx = degree - octave * 7;
            auto pb = gate (30.0f);
            pb.pitchSemitones = static_cast<float> (octave * 12 + steps[idx]);
            const bool useSecond = second != first && p >= c.pads / 2;
            addCue (out, p, useSecond ? second : first, numbered (useSecond ? "KEY B" : "KEY A", p + 1), pb, useSecond ? 9 : 2);
        }

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Key chops: %s scale (%s), pad 8 = original pitch",
                       minor ? "minor" : "major", keyText (c.an));
        out.summary = buf;
    }

    // ---------------------------------------------------------------- stutter
    void stutter (Ctx& c, FlipResult& out)
    {
        std::vector<size_t> idx (c.an.hits.size());
        for (size_t i = 0; i < idx.size(); ++i)
            idx[i] = i;
        std::sort (idx.begin(), idx.end(), [&] (size_t x, size_t y) { return c.an.hits[x].strength > c.an.hits[y].strength; });
        const int sources = std::max (1, std::min<int> (static_cast<int> (idx.size()), (c.pads + 3) / 4));

        for (int p = 0; p < c.pads && ! idx.empty(); ++p)
        {
            const auto& h = c.an.hits[idx[static_cast<size_t> ((p + c.rng.below (1 + static_cast<int> (c.s.variation * 2.0f))) % sources)]];
            const double lenMs = c.hasGrid() ? std::clamp (c.an.beatFrames / 4.0 / c.rate * 1000.0, 50.0, 120.0) : 50.0 + 50.0 * c.rng.uniform();
            const SourceRange r { h.position, std::min (c.an.range.end, h.position + c.ms (lenMs * (p % 4 == 3 ? 0.5 : 1.0))) };
            if (r.length() < 64)
                continue;
            auto pb = gate (8.0f);
            pb.mono = true;
            pb.pitchSemitones = static_cast<float> ((p % 4) * (c.s.variation > 0.4f ? 2 : 0) - (p / 4 == 3 ? 12 : 0));
            pb.reverse = p / 4 == 2 && c.s.variation > 0.3f;
            addCue (out, p, r, numbered ("STUT", p + 1), pb, (p / 4) * 4 + 1);
        }

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Stutter: micro chops of the %d strongest hits, press repeatedly", sources);
        out.summary = buf;
    }

    // -------------------------------------------------------------- rearrange
    void rearrange (Ctx& c, FlipResult& out)
    {
        // Eighth-note slices of the whole sample; pick a spread of them, shuffle, reverse some.
        auto slices = gridSlices (c, 0.5, c.pads * 2);
        if (slices.empty())
            return;
        std::vector<size_t> pool (slices.size());
        for (size_t i = 0; i < pool.size(); ++i)
            pool[i] = i;
        for (size_t i = pool.size(); i > 1; --i)
            std::swap (pool[i - 1], pool[static_cast<size_t> (c.rng.below (static_cast<int> (i)))]);
        if (static_cast<int> (pool.size()) > c.pads)
            pool.resize (static_cast<size_t> (c.pads));

        for (size_t p = 0; p < pool.size(); ++p)
        {
            auto pb = gate (20.0f);
            pb.mono = true;
            pb.reverse = (p % 2 == 1 && c.rng.uniform() < 0.25f + c.s.variation * 0.5f);
            pb.pitchSemitones = pickPitch (c.rng, c.s.variation * 0.4f);
            auto name = numbered ("GROOVE", static_cast<int> (pool[p]) + 1);
            if (pb.reverse)
                name += " REV";
            addCue (out, static_cast<int> (p), slices[pool[p]], name, pb, static_cast<int> (pool[p] % 16));
        }

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Rearrange: %d eighth-note slices from %d, some reversed", static_cast<int> (pool.size()), static_cast<int> (slices.size()));
        out.summary = buf;
    }
}

namespace
{
    // ----------------------------------------------------- short (vocal-style) chops
    void shortChops (Ctx& c, FlipResult& out)
    {
        auto picked = pickSpread (phrases (c, { 0.25, 0.5 }), c.pads, 0.1);
        std::sort (picked.begin(), picked.end(), [] (SourceRange x, SourceRange y) { return x.start < y.start; });
        for (size_t i = 0; i < picked.size(); ++i)
        {
            auto pb = gate (20.0f);
            pb.mono = true;
            pb.pitchSemitones = pickPitch (c.rng, 0.2f + c.s.variation * 0.6f);
            addCue (out, static_cast<int> (i), picked[i], numbered ("SHORT", static_cast<int> (i) + 1), pb, static_cast<int> (i) * 3);
        }
        char buf[160];
        std::snprintf (buf, sizeof (buf), "Short chops: %d quarter- and half-beat phrases, mono (vocal-style, no vocal detection)", static_cast<int> (picked.size()));
        out.summary = buf;
    }

    // ------------------------------------------------------------------ hybrid
    void hybrid (Ctx& c, FlipResult& out)
    {
        // Kick and snare rows of a drum kit on pads 1-8, melodic phrases on pads 9-16.
        Ctx kit = c;
        kit.pads = 16;
        FlipResult drums;
        drumKit (kit, drums);
        for (auto& cue : drums.cues)
            if (cue.pad < 8)
                out.cues.push_back (cue);

        Ctx mel = c;
        mel.pads = 8;
        mel.rng = FlipRandom (c.rng.next());
        FlipResult chops;
        phraseChop (mel, chops, "CHOP", 0.0f, 0.0f);
        for (auto cue : chops.cues)
        {
            cue.pad += 8;
            out.cues.push_back (std::move (cue));
        }
        char buf[160];
        std::snprintf (buf, sizeof (buf), "Hybrid: %d drum hits on pads 1-8, %d phrases on pads 9-16",
                       static_cast<int> (out.cues.size() - chops.cues.size()), static_cast<int> (chops.cues.size()));
        out.summary = buf;
    }

    /** Vibe touches on top of the technique: envelopes and reverse, as producers shape chops. */
    void applyVibeTouch (FlipResult& out, FlipVibe vibe, FlipRandom& rng, float variation)
    {
        for (auto& cue : out.cues)
        {
            auto& pb = cue.playback;
            switch (vibe)
            {
                case FlipVibe::cinematic:
                    pb.attackMs = 25.0f;
                    pb.releaseMs = 350.0f;
                    if (rng.uniform() < 0.3f + 0.3f * variation)
                        pb.reverse = true;
                    break;
                case FlipVibe::darkTrap:
                    pb.releaseMs = std::max (pb.releaseMs, 80.0f);
                    if (rng.uniform() < 0.15f + 0.25f * variation)
                        pb.reverse = true;
                    break;
                case FlipVibe::neoSoul:
                case FlipVibe::rnb:
                    pb.attackMs = 4.0f;
                    pb.releaseMs = std::max (pb.releaseMs, 120.0f);
                    break;
                case FlipVibe::loFi:
                    pb.releaseMs = std::max (pb.releaseMs, 90.0f);
                    break;
                case FlipVibe::house:
                    pb.mono = true;
                    pb.releaseMs = std::min (pb.releaseMs, 25.0f);
                    break;
                case FlipVibe::experimental:
                    if (rng.uniform() < 0.25f + 0.3f * variation)
                        pb.reverse = true;
                    break;
                case FlipVibe::goldenEra:
                case FlipVibe::boomBap:
                    pb.releaseMs = std::min (pb.releaseMs, 40.0f);
                    break;
                case FlipVibe::any:
                    break;
            }
            if (pb.reverse && cue.name.find ("REV") == std::string::npos)
                cue.name += " REV";
        }
    }

    struct Recipe
    {
        std::vector<FlipAlgorithm> algos;
        std::vector<HeritageModel> machines;
    };

    Recipe recipeFor (FlipVibe v, bool drumLoop)
    {
        using A = FlipAlgorithm;
        using H = HeritageModel;
        switch (v)
        {
            case FlipVibe::goldenEra:    return { { A::reorder, A::stabs, drumLoop ? A::drumKit : A::melodicChop, A::pitchedUp }, { H::h1200, H::h60, H::h1200, H::h950 } };
            case FlipVibe::boomBap:      return { { A::stabs, drumLoop ? A::drumKit : A::melodicChop, A::hybrid, A::reorder }, { H::h60, H::h950, H::h60, H::h1200 } };
            case FlipVibe::darkTrap:     return { { A::halfSpeed, A::pitchedDown, A::keyChops, A::rearrange }, { H::off, H::h3000, H::off, H::h3000 } };
            case FlipVibe::neoSoul:      return { { A::keyChops, A::melodicChop, A::stabs, A::pitchedDown }, { H::h60, H::off, H::h60, H::h3000 } };
            case FlipVibe::rnb:          return { { A::melodicChop, A::keyChops, A::shortChops, A::pitchedUp }, { H::off, H::h3000, H::off, H::h60 } };
            case FlipVibe::loFi:         return { { A::melodicChop, A::pitchedDown, A::halfSpeed, A::stabs }, { H::h950, H::h1200, H::h950, H::h60 } };
            case FlipVibe::house:        return { { A::rearrange, A::shortChops, A::stutter, A::reorder }, { H::off, H::h3000, H::off, H::off } };
            case FlipVibe::cinematic:    return { { A::halfSpeed, A::melodicChop, A::pitchedDown, A::keyChops }, { H::off, H::h3000, H::off, H::off } };
            case FlipVibe::experimental: return { { A::stutter, A::doubleSpeed, A::rearrange, A::shortChops, A::hybrid }, { H::h1200, H::off, H::h950, H::h1200 } };
            case FlipVibe::any:          break;
        }
        if (drumLoop)
            return { { A::drumKit, A::rearrange, A::hybrid, A::stutter, A::reorder }, { H::off } };
        return { { A::melodicChop, A::stabs, A::keyChops, A::pitchedUp, A::shortChops, A::pitchedDown, A::reorder }, { H::off } };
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

    Ctx c { a, an, s, FlipRandom (s.seed), padCount (s.density), a.sampleRate() };

    auto algo = s.algorithm;
    if (algo == FlipAlgorithm::automatic)
    {
        // Auto varies per click: drum loops are mostly a kit, sometimes a break flip;
        // other samples get one of the melodic styles.
        const float r = c.rng.uniform();
        if (an.drumLoop)
            algo = r < 0.6f ? FlipAlgorithm::drumKit : r < 0.85f ? FlipAlgorithm::rearrange : FlipAlgorithm::stutter;
        else
        {
            const FlipAlgorithm melodic[] = { FlipAlgorithm::melodicChop, FlipAlgorithm::melodicChop, FlipAlgorithm::stabs,
                                              FlipAlgorithm::keyChops, FlipAlgorithm::rearrange, FlipAlgorithm::pitchedUp,
                                              FlipAlgorithm::pitchedDown, FlipAlgorithm::reorder };
            algo = melodic[std::min (7, static_cast<int> (r * 8.0f))];
        }
    }
    out.used = algo;

    switch (algo)
    {
        case FlipAlgorithm::drumKit:     drumKit (c, out); break;
        case FlipAlgorithm::reorder:     reorder (c, out); break;
        case FlipAlgorithm::stabs:       stabs (c, out); break;
        case FlipAlgorithm::keyChops:    keyChops (c, out); break;
        case FlipAlgorithm::stutter:     stutter (c, out); break;
        case FlipAlgorithm::rearrange:   rearrange (c, out); break;
        case FlipAlgorithm::pitchedUp:   phraseChop (c, out, "CHIP", 3.0f, 7.0f); break;
        case FlipAlgorithm::pitchedDown: phraseChop (c, out, "SLOW", -5.0f, -3.0f); break;
        case FlipAlgorithm::halfSpeed:   phraseChop (c, out, "HALF", -12.0f, -12.0f); break;
        case FlipAlgorithm::doubleSpeed: phraseChop (c, out, "DOUBLE", 12.0f, 12.0f); break;
        case FlipAlgorithm::shortChops:  shortChops (c, out); break;
        case FlipAlgorithm::hybrid:      hybrid (c, out); break;
        case FlipAlgorithm::melodicChop:
        case FlipAlgorithm::automatic:   phraseChop (c, out, "CHOP", 0.0f, 0.0f); break;
    }

    // A drum kit with almost no classified hits falls back to a melodic chop.
    if (out.cues.size() < 2 && algo != FlipAlgorithm::melodicChop)
    {
        out = {};
        out.used = FlipAlgorithm::melodicChop;
        phraseChop (c, out, "CHOP", 0.0f, 0.0f);
    }

    // High variation: sometimes one vintage character for the whole flip.
    if (s.vibe == FlipVibe::any && s.variation > 0.5f && c.rng.uniform() < (s.variation - 0.5f) * 1.6f)
    {
        const HeritageModel models[] = { HeritageModel::h60, HeritageModel::h950, HeritageModel::h1200, HeritageModel::h3000 };
        out.character = models[c.rng.below (4)];
        const auto dna = heritage::preset (out.character);
        for (auto& cue : out.cues)
            cue.playback.heritage = dna;
        out.summary += std::string (", ") + heritage::info (out.character).name + " character";
    }

    applyVibeTouch (out, s.vibe, c.rng, s.variation);

    // Preserve key: only octave shifts (Key chops already play in the key).
    if (s.preserveKey && out.used != FlipAlgorithm::keyChops)
        for (auto& cue : out.cues)
        {
            const float p = cue.playback.pitchSemitones;
            cue.playback.pitchSemitones = std::fmod (std::abs (p), 12.0f) == 0.0f ? p : 0.0f;
        }

    out.vibe = s.vibe;
    out.media = flipVibeInfo (s.vibe).media;
    for (auto& cue : out.cues)
        cue.colourIndex = ((cue.colourIndex % 16) + 16) % 16;

    return out;
}

std::vector<FlipResult> generateConcepts (const AudioAsset& a, const SampleAnalysis& an, const FlipSettings& settings,
                                          int count, const std::vector<const FlipResult*>& keep)
{
    count = std::clamp (count, 1, 8);
    const auto recipe = recipeFor (settings.vibe, an.drumLoop);
    FlipRandom rng (settings.seed);
    const int n = static_cast<int> (recipe.algos.size());
    const int rotation = rng.below (n);

    std::vector<FlipResult> out;
    for (int k = 0; k < count; ++k)
    {
        if (static_cast<size_t> (k) < keep.size() && keep[static_cast<size_t> (k)] != nullptr)
        {
            out.push_back (*keep[static_cast<size_t> (k)]);
            continue;
        }

        auto s = settings;
        // A technique the user picked applies to every concept; else each takes the next one of the recipe.
        if (settings.algorithm == FlipAlgorithm::automatic)
            s.algorithm = recipe.algos[static_cast<size_t> ((rotation + k) % n)];
        s.seed = rng.next() | 1u;
        auto flip = generateFlip (a, an, s);

        const auto machine = recipe.machines[static_cast<size_t> ((rotation + k) % static_cast<int> (recipe.machines.size()))];
        if (settings.vibe != FlipVibe::any)
        {
            // The vibe decides the machine (also "none"), replacing a random one.
            flip.character = machine;
            const auto dna = heritage::preset (machine);
            for (auto& cue : flip.cues)
                cue.playback.heritage = machine == HeritageModel::off ? HeritageDna {} : dna;
        }

        flip.title = std::string (flipVibeInfo (settings.vibe).name) + ": " + flipAlgorithmName (flip.used);
        if (flip.character != HeritageModel::off)
            flip.title += std::string (", ") + heritage::info (flip.character).name;
        out.push_back (std::move (flip));
    }
    return out;
}

} // namespace samplex::core
