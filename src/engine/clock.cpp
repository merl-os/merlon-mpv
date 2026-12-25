// SPDX-License-Identifier: GPL-3.0-or-later
#include "clock.h"

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

void PresentClock::presented(int64_t timeNs, int64_t refreshNs, bool repeat, bool direct)
{
    if (refreshNs > 0) {
        m_refresh = refreshNs;
    }
    ++m_commits;
    if (direct) {
        ++m_direct;
    }
    if (m_last > 0 && refreshes(timeNs - m_last) > 1) {
        ++m_gaps;
    }
    m_last = timeNs;
    if (repeat) {
        return;
    }
    if (m_shown > 0) {
        ++m_durations[refreshes(timeNs - m_shown)];
    }
    m_shown = timeNs;
}

void PresentClock::told(int64_t delayNs)
{
    const double delayMs = static_cast<double>(delayNs) / 1e6;
    ++m_delayCount;
    m_delaySum += delayMs;
    m_delaySquares += delayMs * delayMs;
    m_longestDelay = std::max(m_longestDelay, delayMs);
}

void PresentClock::discarded()
{
    ++m_discarded;
}

int64_t PresentClock::refreshes(int64_t spanNs) const
{
    if (m_refresh <= 0) {
        return 0;
    }
    return static_cast<int64_t>(std::llround(static_cast<double>(spanNs) / static_cast<double>(m_refresh)));
}

double PresentClock::refreshRate() const
{
    return m_refresh > 0 ? 1e9 / static_cast<double>(m_refresh) : 0.0;
}

std::pair<uint64_t, uint64_t> PresentClock::frames(double filmRate) const
{
    const double ideal = filmRate > 0.0 ? refreshRate() / filmRate : 0.0;
    double lo = 0.0;
    double hi = 0.0;
    if (std::abs(ideal - std::round(ideal)) < 0.01) {
        lo = hi = std::round(ideal);
    } else {
        lo = std::floor(ideal);
        hi = std::ceil(ideal);
    }
    uint64_t total = 0;
    uint64_t off = 0;
    for (const auto &[length, count] : m_durations) {
        total += count;
        const double d = static_cast<double>(length);
        if (d < lo || d > hi) {
            off += count;
        }
    }
    return {total, off};
}

std::pair<uint64_t, uint64_t> PresentClock::commits() const
{
    return {m_commits, m_direct};
}

QJsonObject PresentClock::report(double filmRate) const
{
    const auto [totalFrames, off] = frames(filmRate);
    const double mean = m_delayCount > 0 ? m_delaySum / static_cast<double>(m_delayCount) : 0.0;
    const double variance = m_delayCount > 0 ? (m_delaySquares / static_cast<double>(m_delayCount) - mean * mean) : 0.0;
    const double deviation = std::sqrt(std::max(0.0, variance));

    QJsonObject durations;
    for (const auto &[length, count] : m_durations) {
        durations.insert(QString::number(length), static_cast<qint64>(count));
    }
    return {
        {u"toldAfterMs"_s, QJsonObject{{u"mean"_s, mean}, {u"deviation"_s, deviation}, {u"longest"_s, m_longestDelay}}},
        {u"refreshRate"_s, refreshRate()},
        {u"commits"_s, static_cast<qint64>(m_commits)},
        {u"discarded"_s, static_cast<qint64>(m_discarded)},
        {u"direct"_s, static_cast<qint64>(m_direct)},
        {u"gaps"_s, static_cast<qint64>(m_gaps)},
        {u"frames"_s, static_cast<qint64>(totalFrames)},
        {u"framesOffCadence"_s, static_cast<qint64>(off)},
        {u"refreshesPerFrame"_s, durations},
    };
}
