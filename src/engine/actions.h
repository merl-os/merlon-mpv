// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

struct Action {
    const char *id;
    const char *group;
    std::vector<const char *> keys;
    bool ofWindow;
    bool always;
};

const std::vector<Action> &allActions();
bool actionRepeats(const QString &id);
const Action *findAction(const QString &id);

/** Maps Qt key sequence strings to action IDs, respecting user overrides. */
class Keys
{
public:
    explicit Keys(const std::map<QString, QStringList> &changed = {});

    std::optional<QString> action(const QString &key) const;
    static void bind(std::map<QString, QStringList> &changed, const QString &id, const std::optional<QStringList> &keys);
    QStringList of(const QString &id, const std::map<QString, QStringList> &changed) const;
    size_t count() const
    {
        return m_keys.size();
    }

private:
    std::unordered_map<QString, QString> m_keys;
};
