/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Lead 3 Arpeggiator: Main Arp, Sliding-Window Sub-Arp (incl. Still), and Polymetric 16-Step Arp Mask.
#pragma once
#include "Nl3Program.h"
#include "Nl3Tables.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace nl3
{

struct ArpStepEvent
{
    bool noteOn = false;
    bool noteOff = false;
    int offNote = -1;
    int onNote = -1;
    int velocity = 100;
};

class Nl3Arpeggiator
{
public:
    static constexpr int MAX_HELD = 32;
    static constexpr int MAX_EXPANDED = 128;

    void prepare(double sampleRate) noexcept
    {
        sr_ = std::max(8000.0, sampleRate);
        invSr_ = 1.0 / sr_;
    }

    void reset() noexcept
    {
        heldCount_ = 0;
        expandedCount_ = 0;
        activeNote_ = -1;
        stepPhase_ = 0.0;
        gateRemainingSamples_ = 0.0;
        mainIdx_ = 0;
        mainDir_ = 1;
        subIdx_ = 0;
        subDir_ = 1;
        stillCounter_ = 0;
        maskIdx_ = 0;
        lastStepIndex_ = -1;
        playedAhead_ = false;
        patternStarted_ = false;
        currentStepNote_ = -1;
        rng_ = 0x51A7F311U;
    }

    bool hasHeldNotes() const noexcept { return heldCount_ > 0; }
    int currentMaskStep() const noexcept { return maskIdx_; }
    int activeNote() const noexcept { return activeNote_; }

    void addHeldNote(int note, int velocity, bool clockKeySync) noexcept
    {
        const bool wasEmpty = (heldCount_ == 0);
        for (int i = 0; i < heldCount_; ++i) {
            if (heldNotes_[static_cast<size_t>(i)] == note) {
                heldVels_[static_cast<size_t>(i)] = velocity;
                return;
            }
        }
        if (heldCount_ >= MAX_HELD)
            return;
        heldNotes_[static_cast<size_t>(heldCount_)] = note;
        heldVels_[static_cast<size_t>(heldCount_)] = velocity;
        ++heldCount_;
        sortHeld();
        if (wasEmpty) {
            resetPatternCursors();
            if (clockKeySync)
                stepPhase_ = 1.0; // Fire immediately on first note
        }
    }

    void removeHeldNote(int note) noexcept
    {
        for (int i = 0; i < heldCount_; ++i) {
            if (heldNotes_[static_cast<size_t>(i)] != note)
                continue;
            for (int j = i + 1; j < heldCount_; ++j) {
                heldNotes_[static_cast<size_t>(j - 1)] = heldNotes_[static_cast<size_t>(j)];
                heldVels_[static_cast<size_t>(j - 1)] = heldVels_[static_cast<size_t>(j)];
            }
            --heldCount_;
            return;
        }
    }

    void clearHeldNotes() noexcept
    {
        heldCount_ = 0;
        expandedCount_ = 0;
    }

    int getHeldNotes(int *outNotes, int *outVels, int maxOut) const noexcept
    {
        const int n = std::min(heldCount_, maxOut);
        for (int i = 0; i < n; ++i) {
            outNotes[i] = heldNotes_[static_cast<size_t>(i)];
            if (outVels != nullptr)
                outVels[i] = heldVels_[static_cast<size_t>(i)];
        }
        return n;
    }

    // Step one audio sample. Returns NoteOff and/or NoteOn when a step boundary or gate end occurs.
    ArpStepEvent stepSample(const Program &p, double bpm, double hostPpq, bool hostPlaying) noexcept
    {
        ArpStepEvent ev;
        if (heldCount_ == 0) {
            if (activeNote_ >= 0) {
                ev.noteOff = true;
                ev.offNote = activeNote_;
                activeNote_ = -1;
            }
            return ev;
        }

        // Gate expiry NoteOff
        if (activeNote_ >= 0 && gateRemainingSamples_ > 0.0) {
            gateRemainingSamples_ -= 1.0;
            if (gateRemainingSamples_ <= 0.0) {
                ev.noteOff = true;
                ev.offNote = activeNote_;
                activeNote_ = -1;
            }
        }

        const bool clockSync = p.core[P_ARP_SYNC] != 0;
        double stepsPerSec = 4.0;
        bool triggerStep = false;

        if (clockSync) {
            const int bin = tables::arpSyncBin(p.core[P_ARP_SYNC_DIV]);
            const double beatsPerStep = tables::ARP_SYNC_BEATS_PER_STEP[bin];
            stepsPerSec = (std::clamp(bpm, 30.0, 240.0) / 60.0) / beatsPerStep;
            if (hostPlaying) {
                const double step = hostPpq / beatsPerStep;
                const int64_t stepIdx = static_cast<int64_t>(std::floor(step));
                if (!patternStarted_ || stepIdx != lastStepIndex_) {
                    // A key pressed in the last half of a step already played the upcoming beat.
                    triggerStep = !patternStarted_ || !playedAhead_ || stepIdx != lastStepIndex_ + 1;
                    playedAhead_ = !patternStarted_ && step - static_cast<double>(stepIdx) >= 0.5;
                    lastStepIndex_ = stepIdx;
                    stepPhase_ = 0.0;
                }
            }
            if (!hostPlaying) {
                if (!patternStarted_) {
                    stepPhase_ = 0.0;
                    triggerStep = true;
                }
                if (patternStarted_) {
                    stepPhase_ += stepsPerSec * invSr_;
                    if (stepPhase_ >= 1.0) {
                        stepPhase_ -= std::floor(stepPhase_);
                        triggerStep = true;
                    }
                }
            }
        }
        if (!clockSync) {
            const double arpBpm = tables::arpFreeBpm(p.core[P_ARP_RATE]);
            stepsPerSec = (arpBpm / 60.0) * 2.0;
            if (!patternStarted_) {
                stepPhase_ = 0.0;
                triggerStep = true;
            }
            if (patternStarted_) {
                stepPhase_ += stepsPerSec * invSr_;
                if (stepPhase_ >= 1.0) {
                    stepPhase_ -= std::floor(stepPhase_);
                    triggerStep = true;
                }
            }
        }

        if (!triggerStep)
            return ev;

        // Release any still-sounding previous arp note before next step (never overwritten by onNote!)
        if (activeNote_ >= 0) {
            ev.noteOff = true;
            ev.offNote = activeNote_;
            activeNote_ = -1;
        }

        buildExpandedNotes(p);
        if (expandedCount_ <= 0)
            return ev;

        // Compute scheduled note and ALWAYS advance arp cursor (even if masked!)
        int vel = 100;
        const int scheduledNote = advanceAndPickNote(p, vel);

        // Polymetric Arp Mask check (bits 15..0 = step 1..16, wraps independently at arpMaskLen)
        const int arpSubMode = p.core[P_ARP_SUB_MODE];
        const bool maskActive = (arpSubMode == 2 || arpSubMode == 3);
        bool stepPlays = true;
        if (maskActive) {
            const int len = std::clamp<int>(p.arpMaskLen, 1, 16);
            const int stepBit = 15 - (maskIdx_ % len);
            stepPlays = ((p.arpMask >> stepBit) & 1U) != 0;
            maskIdx_ = (maskIdx_ + 1) % len;
        }

        if (stepPlays && scheduledNote >= 0 && scheduledNote <= 127) {
            ev.noteOn = true;
            ev.onNote = scheduledNote;
            ev.velocity = vel;
            activeNote_ = scheduledNote;
            currentStepNote_ = scheduledNote;
            // Hardware Arp gate duty verified at 90% of step period on OS v1.20 captures.
            gateRemainingSamples_ = std::max(16.0, (0.90 / std::max(0.25, stepsPerSec)) * sr_);
        }
        return ev;
    }

private:
    void resetPatternCursors() noexcept
    {
        mainIdx_ = 0;
        mainDir_ = 1;
        subIdx_ = 0;
        subDir_ = 1;
        stillCounter_ = 0;
        maskIdx_ = 0;
        lastStepIndex_ = -1;
        playedAhead_ = false;
        patternStarted_ = false;
    }

    uint32_t nextRand() noexcept
    {
        uint32_t x = rng_;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rng_ = (x == 0U) ? 1U : x;
        return rng_;
    }

    void sortHeld() noexcept
    {
        for (int i = 1; i < heldCount_; ++i) {
            const int n = heldNotes_[static_cast<size_t>(i)];
            const int v = heldVels_[static_cast<size_t>(i)];
            int j = i - 1;
            while (j >= 0 && heldNotes_[static_cast<size_t>(j)] > n) {
                heldNotes_[static_cast<size_t>(j + 1)] = heldNotes_[static_cast<size_t>(j)];
                heldVels_[static_cast<size_t>(j + 1)] = heldVels_[static_cast<size_t>(j)];
                --j;
            }
            heldNotes_[static_cast<size_t>(j + 1)] = n;
            heldVels_[static_cast<size_t>(j + 1)] = v;
        }
    }

    void buildExpandedNotes(const Program &p) noexcept
    {
        const int octaves = std::clamp(p.core[P_ARP_RANGE], 0, 3) + 1;
        expandedCount_ = 0;
        for (int oct = 0; oct < octaves; ++oct) {
            for (int i = 0; i < heldCount_; ++i) {
                const int n = heldNotes_[static_cast<size_t>(i)] + oct * 12;
                if (n < 0 || n > 127 || expandedCount_ >= MAX_EXPANDED)
                    continue;
                expandedNotes_[static_cast<size_t>(expandedCount_)] = n;
                expandedVels_[static_cast<size_t>(expandedCount_)] = heldVels_[static_cast<size_t>(i)];
                ++expandedCount_;
            }
        }
    }

    // Advance an index over [0, count-1] according to direction mode (0=Up, 1=Down, 2=Up&Down, 3=Random).
    // Returns true when one full cycle completes.
    bool stepCursor(int &idx, int &dir, int count, int mode) noexcept
    {
        if (count <= 1) {
            idx = 0;
            return true;
        }
        if (mode == 0) {
            ++idx;
            if (idx >= count) {
                idx = 0;
                return true;
            }
            return false;
        }
        if (mode == 1) {
            --idx;
            if (idx < 0) {
                idx = count - 1;
                return true;
            }
            return false;
        }
        if (mode == 2) {
            idx += dir;
            if (idx >= count) {
                idx = std::max(0, count - 2);
                dir = -1;
                return false;
            }
            if (idx < 0) {
                idx = std::min(count - 1, 1);
                dir = 1;
                return true;
            }
            return false;
        }
        // Random (3)
        idx = static_cast<int>(nextRand() % static_cast<uint32_t>(count));
        return true;
    }

    int advanceAndPickNote(const Program &p, int &outVel) noexcept
    {
        const int mainMode = std::clamp(p.core[P_ARP_MODE], 0, 3);
        const int arpSubMode = std::clamp(p.core[P_ARP_SUB_MODE], 0, 3);
        const bool subActive = (arpSubMode == 1 || arpSubMode == 3);
        const int subMode = std::clamp(p.core[P_SUB_ARP_MODE], 0, 4);
        const int subWidth = std::clamp(p.core[P_SUB_ARP_RANGE], 0, 7) + 1;

        if (!subActive) {
            if (!patternStarted_) {
                mainIdx_ = (mainMode == 1) ? (expandedCount_ - 1) : 0;
                mainDir_ = (mainMode == 1) ? -1 : 1;
                patternStarted_ = true;
            }
            const int idx = std::clamp(mainIdx_, 0, expandedCount_ - 1);
            const int note = expandedNotes_[static_cast<size_t>(idx)];
            outVel = expandedVels_[static_cast<size_t>(idx)];
            stepCursor(mainIdx_, mainDir_, expandedCount_, mainMode);
            return note;
        }

        // Sub-Arp Mode 4 = Still: repeat each Main Arp note subWidth times (Manual p. 100)
        if (subMode == 4) {
            if (!patternStarted_) {
                mainIdx_ = (mainMode == 1) ? (expandedCount_ - 1) : 0;
                mainDir_ = (mainMode == 1) ? -1 : 1;
                patternStarted_ = true;
            }
            const int idx = std::clamp(mainIdx_, 0, expandedCount_ - 1);
            const int note = expandedNotes_[static_cast<size_t>(idx)];
            outVel = expandedVels_[static_cast<size_t>(idx)];
            ++stillCounter_;
            if (stillCounter_ >= subWidth) {
                stillCounter_ = 0;
                stepCursor(mainIdx_, mainDir_, expandedCount_, mainMode);
            }
            return note;
        }

        // Sliding Window Sub-Arp (Manual pp. 98-100): W = min(subWidth, N), M = N - W + 1 window starts
        const int w = std::min(subWidth, expandedCount_);
        const int numWindows = std::max(1, expandedCount_ - w + 1);
        if (!patternStarted_) {
            mainIdx_ = (mainMode == 1) ? (numWindows - 1) : 0;
            mainDir_ = (mainMode == 1) ? -1 : 1;
            subIdx_ = (subMode == 1) ? (w - 1) : 0;
            subDir_ = (subMode == 1) ? -1 : 1;
            patternStarted_ = true;
        }
        const int winStart = std::clamp(mainIdx_, 0, numWindows - 1);
        const int subPos = std::clamp(subIdx_, 0, w - 1);
        const int finalIdx = std::clamp(winStart + subPos, 0, expandedCount_ - 1);
        const int note = expandedNotes_[static_cast<size_t>(finalIdx)];
        outVel = expandedVels_[static_cast<size_t>(finalIdx)];

        const bool subFinished = stepCursor(subIdx_, subDir_, w, subMode);
        if (subFinished) {
            stepCursor(mainIdx_, mainDir_, numWindows, mainMode);
            subIdx_ = (subMode == 1) ? (w - 1) : 0;
            subDir_ = (subMode == 1) ? -1 : 1;
        }
        return note;
    }

    double sr_ = 44100.0;
    double invSr_ = 1.0 / 44100.0;
    std::array<int, MAX_HELD> heldNotes_ = {};
    std::array<int, MAX_HELD> heldVels_ = {};
    int heldCount_ = 0;

    std::array<int, MAX_EXPANDED> expandedNotes_ = {};
    std::array<int, MAX_EXPANDED> expandedVels_ = {};
    int expandedCount_ = 0;

    int activeNote_ = -1;
    int currentStepNote_ = -1;
    double stepPhase_ = 0.0;
    double gateRemainingSamples_ = 0.0;
    int64_t lastStepIndex_ = -1;
    bool playedAhead_ = false;

    int mainIdx_ = 0;
    int mainDir_ = 1;
    int subIdx_ = 0;
    int subDir_ = 1;
    int stillCounter_ = 0;
    int maskIdx_ = 0;
    bool patternStarted_ = false;
    uint32_t rng_ = 0x51A7F311U;
};

} // namespace nl3
