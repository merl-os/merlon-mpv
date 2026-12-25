// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>

#include <cstdint>
#include <map>
#include <utility>

/**
 * How long each frame of the film is really on the screen, from the times the compositor gives.
 * A 24 fps film at 60 Hz must alternate 2 and 3 refreshes; anything else is a stutter.
 */
class PresentClock
{
public:
    void presented(int64_t timeNs, int64_t refreshNs, bool repeat, bool direct);
    void told(int64_t delayNs);
    void discarded();

    double refreshRate() const;
    /** Total frames observed and how many did not last the expected number of refreshes. */
    std::pair<uint64_t, uint64_t> frames(double filmRate) const;
    /** Total commits presented and how many were zero-copy / direct scanout. */
    std::pair<uint64_t, uint64_t> commits() const;
    QJsonObject report(double filmRate) const;

private:
    int64_t refreshes(int64_t spanNs) const;

    int64_t m_refresh = 0;
    int64_t m_last = 0;
    int64_t m_shown = 0;
    uint64_t m_commits = 0;
    uint64_t m_discarded = 0;
    uint64_t m_direct = 0;
    uint64_t m_gaps = 0;
    std::map<int64_t, uint64_t> m_durations;
    uint64_t m_delayCount = 0;
    double m_delaySum = 0.0;
    double m_delaySquares = 0.0;
    double m_longestDelay = 0.0;
};
