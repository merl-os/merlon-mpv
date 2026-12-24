// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <optional>

class Film;

/** Plasma's, that makes the screen warmer: with it on, no colour of the film is what it should be. */
class NightLight : public QObject
{
    Q_OBJECT

public:
    explicit NightLight(Film *film);

    /** Only until this program ends: KWin takes it back by itself. */
    Q_INVOKABLE void inhibit();

private Q_SLOTS:
    void look();

private:
    Film *m_film;
    std::optional<double> m_told;
    bool m_inhibited = false;
};
