// SPDX-License-Identifier: GPL-3.0-or-later
#include "mpv.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>

#include <cmath>
#include <vector>

namespace
{
QByteArray cleanUtf8(const QString &text)
{
    QByteArray bytes = text.toUtf8();
    const qsizetype nul = bytes.indexOf('\0');
    if (nul >= 0) {
        bytes.truncate(nul);
    }
    return bytes;
}

QJsonValue fromNode(const mpv_node &node)
{
    switch (node.format) {
    case MPV_FORMAT_STRING:
        return node.u.string ? QString::fromUtf8(node.u.string) : QJsonValue();
    case MPV_FORMAT_FLAG:
        return node.u.flag != 0;
    case MPV_FORMAT_INT64:
        return static_cast<qint64>(node.u.int64);
    case MPV_FORMAT_DOUBLE:
        return std::isfinite(node.u.double_) ? QJsonValue(node.u.double_) : QJsonValue();
    case MPV_FORMAT_NODE_ARRAY: {
        QJsonArray arr;
        if (node.u.list) {
            for (int i = 0; i < node.u.list->num; ++i) {
                arr.append(fromNode(node.u.list->values[i]));
            }
        }
        return arr;
    }
    case MPV_FORMAT_NODE_MAP: {
        QJsonObject obj;
        if (node.u.list) {
            for (int i = 0; i < node.u.list->num; ++i) {
                if (node.u.list->keys && node.u.list->keys[i]) {
                    obj.insert(QString::fromUtf8(node.u.list->keys[i]), fromNode(node.u.list->values[i]));
                }
            }
        }
        return obj;
    }
    default:
        return QJsonValue();
    }
}
}

Mpv::~Mpv()
{
    if (m_handle) {
        mpv_terminate_destroy(m_handle);
        m_handle = nullptr;
    }
}

Mpv::Mpv(Mpv &&other) noexcept
    : m_handle(other.m_handle)
{
    other.m_handle = nullptr;
}

Mpv &Mpv::operator=(Mpv &&other) noexcept
{
    if (this != &other) {
        if (m_handle) {
            mpv_terminate_destroy(m_handle);
        }
        m_handle = other.m_handle;
        other.m_handle = nullptr;
    }
    return *this;
}

std::optional<Mpv> Mpv::create()
{
    mpv_handle *h = mpv_create();
    if (!h) {
        return std::nullopt;
    }
    return Mpv(h);
}

QString Mpv::errorString(int code)
{
    return QString::fromUtf8(mpv_error_string(code));
}

int Mpv::initialize() const
{
    return mpv_initialize(m_handle);
}

int Mpv::set(const QString &name, const QString &value) const
{
    const QByteArray n = cleanUtf8(name);
    const QByteArray v = cleanUtf8(value);
    return mpv_set_property_string(m_handle, n.constData(), v.constData());
}

int Mpv::set(const char *name, const char *value) const
{
    return mpv_set_property_string(m_handle, name, value);
}

std::optional<QString> Mpv::get(const QString &name) const
{
    const QByteArray n = cleanUtf8(name);
    return get(n.constData());
}

std::optional<QString> Mpv::get(const char *name) const
{
    char *val = mpv_get_property_string(m_handle, name);
    if (!val) {
        return std::nullopt;
    }
    QString copy = QString::fromUtf8(val);
    mpv_free(val);
    return copy;
}

QJsonValue Mpv::value(const QString &name) const
{
    const QByteArray n = cleanUtf8(name);
    return value(n.constData());
}

QJsonValue Mpv::value(const char *name) const
{
    mpv_node node{};
    if (mpv_get_property(m_handle, name, MPV_FORMAT_NODE, &node) < 0) {
        return QJsonValue();
    }
    QJsonValue copy = fromNode(node);
    mpv_free_node_contents(&node);
    return copy;
}

std::optional<double> Mpv::number(const QString &name) const
{
    const auto text = get(name);
    if (!text) {
        return std::nullopt;
    }
    bool ok = false;
    const double val = text->toDouble(&ok);
    return ok ? std::optional<double>(val) : std::nullopt;
}

std::optional<double> Mpv::number(const char *name) const
{
    const auto text = get(name);
    if (!text) {
        return std::nullopt;
    }
    bool ok = false;
    const double val = text->toDouble(&ok);
    return ok ? std::optional<double>(val) : std::nullopt;
}

int Mpv::ask(uint64_t id, const QStringList &arguments) const
{
    std::vector<QByteArray> encoded;
    encoded.reserve(static_cast<size_t>(arguments.size()));
    for (const QString &arg : arguments) {
        encoded.push_back(cleanUtf8(arg));
    }
    std::vector<const char *> ptrs;
    ptrs.reserve(encoded.size() + 1);
    for (const QByteArray &b : encoded) {
        ptrs.push_back(b.constData());
    }
    ptrs.push_back(nullptr);
    return mpv_command_async(m_handle, id, ptrs.data());
}

int Mpv::observe(const char *name) const
{
    return mpv_observe_property(m_handle, 0, name, MPV_FORMAT_NODE);
}

void Mpv::wake() const
{
    mpv_wakeup(m_handle);
}

MpvEvent Mpv::wait(double timeoutSeconds) const
{
    const mpv_event *ev = mpv_wait_event(m_handle, timeoutSeconds);
    if (!ev) {
        return MpvEventNone{};
    }
    switch (ev->event_id) {
    case MPV_EVENT_SHUTDOWN:
        return MpvEventShutdown{};
    case MPV_EVENT_START_FILE:
        return MpvEventStartFile{};
    case MPV_EVENT_VIDEO_RECONFIG:
        return MpvEventVideoReconfig{};
    case MPV_EVENT_PLAYBACK_RESTART:
        return MpvEventPlaybackRestart{};
    case MPV_EVENT_END_FILE: {
        const auto *end = static_cast<const mpv_event_end_file *>(ev->data);
        std::optional<QString> err;
        if (end && end->reason == MPV_END_FILE_REASON_ERROR) {
            err = errorString(end->error);
        }
        return MpvEventEndFile{std::move(err)};
    }
    case MPV_EVENT_PROPERTY_CHANGE: {
        const auto *prop = static_cast<const mpv_event_property *>(ev->data);
        QJsonValue val;
        if (prop && prop->format == MPV_FORMAT_NODE && prop->data) {
            val = fromNode(*static_cast<const mpv_node *>(prop->data));
        }
        return MpvEventProperty{prop && prop->name ? QString::fromUtf8(prop->name) : QString(), std::move(val)};
    }
    case MPV_EVENT_COMMAND_REPLY: {
        MpvEventReply reply;
        reply.id = ev->reply_userdata;
        if (ev->error < 0) {
            reply.ok = false;
            reply.error = errorString(ev->error);
        } else {
            reply.ok = true;
            const auto *cmd = static_cast<const mpv_event_command *>(ev->data);
            if (cmd) {
                reply.value = fromNode(cmd->result);
            }
        }
        return reply;
    }
    case MPV_EVENT_NONE:
        return MpvEventNone{};
    default:
        return MpvEventOther{};
    }
}
