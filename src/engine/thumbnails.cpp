// SPDX-License-Identifier: GPL-3.0-or-later
#include "thumbnails.h"

#include "fidelity.h"
#include "memory.h"
#include "output.h"

#include <QTransform>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/rational.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <list>
#include <vector>

using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

namespace
{
constexpr double s_maxWidth = 400.0;
constexpr double s_maxHeight = 300.0;
constexpr auto s_idle = std::chrono::seconds(5);
constexpr double s_faceFraction = 0.20;
constexpr int s_maxKeyPackets = 32;
constexpr int s_maxFallbackPackets = 96;
constexpr size_t s_cacheLimit = 16;
constexpr int s_threads = 4;

AVPixelFormat normalizePixelFormat(AVPixelFormat fmt, bool &fullRange)
{
    switch (fmt) {
    case AV_PIX_FMT_YUVJ420P:
        fullRange = true;
        return AV_PIX_FMT_YUV420P;
    case AV_PIX_FMT_YUVJ422P:
        fullRange = true;
        return AV_PIX_FMT_YUV422P;
    case AV_PIX_FMT_YUVJ444P:
        fullRange = true;
        return AV_PIX_FMT_YUV444P;
    case AV_PIX_FMT_YUVJ440P:
        fullRange = true;
        return AV_PIX_FMT_YUV440P;
    case AV_PIX_FMT_YUVJ411P:
        fullRange = true;
        return AV_PIX_FMT_YUV411P;
    default:
        return fmt;
    }
}

int swsColorSpace(AVColorSpace cs, int height)
{
    switch (cs) {
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL:
        return SWS_CS_BT2020;
    case AVCOL_SPC_BT709:
        return SWS_CS_ITU709;
    case AVCOL_SPC_SMPTE170M:
    case AVCOL_SPC_BT470BG:
        return SWS_CS_ITU601;
    case AVCOL_SPC_SMPTE240M:
        return SWS_CS_SMPTE240M;
    default:
        return height >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601;
    }
}

int streamRotationDegrees(const AVStream *stream)
{
    if (!stream || !stream->codecpar) {
        return 0;
    }
    const AVPacketSideData *sd = av_packet_side_data_get(stream->codecpar->coded_side_data, stream->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (!sd || sd->size < static_cast<size_t>(9 * sizeof(int32_t))) {
        return 0;
    }
    const double angle = av_display_rotation_get(reinterpret_cast<const int32_t *>(sd->data));
    if (!std::isfinite(angle)) {
        return 0;
    }
    return ((static_cast<int>(std::llround(-angle / 90.0)) * 90) % 360 + 360) % 360;
}

struct DecoderGuard {
    AVCodecContext *ctx = nullptr;
    DecoderGuard() = default;
    ~DecoderGuard()
    {
        avcodec_free_context(&ctx);
    }
    DecoderGuard(const DecoderGuard &) = delete;
    DecoderGuard &operator=(const DecoderGuard &) = delete;
    DecoderGuard(DecoderGuard &&other) noexcept
        : ctx(std::exchange(other.ctx, nullptr))
    {
    }
    DecoderGuard &operator=(DecoderGuard &&other) noexcept
    {
        if (this != &other) {
            avcodec_free_context(&ctx);
            ctx = std::exchange(other.ctx, nullptr);
        }
        return *this;
    }
};

class ThumbnailArtist
{
public:
    QString film;

    ~ThumbnailArtist()
    {
        if (m_sws) {
            sws_freeContext(m_sws);
        }
        av_frame_free(&m_frame);
        av_packet_free(&m_pkt);
        avformat_close_input(&m_fmt);
    }

    static std::unique_ptr<ThumbnailArtist> open(const QString &path)
    {
        auto artist = std::make_unique<ThumbnailArtist>();
        artist->film = path;

        const QByteArray encoded = path.toUtf8();
        if (avformat_open_input(&artist->m_fmt, encoded.constData(), nullptr, nullptr) < 0) {
            return nullptr;
        }
        artist->m_fmt->probesize = std::min<int64_t>(artist->m_fmt->probesize, 5 * 1024 * 1024);
        artist->m_fmt->max_analyze_duration = std::min<int64_t>(artist->m_fmt->max_analyze_duration, 2 * AV_TIME_BASE);
        if (avformat_find_stream_info(artist->m_fmt, nullptr) < 0) {
            return nullptr;
        }

        int streamIndex = av_find_best_stream(artist->m_fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (streamIndex >= 0 && (artist->m_fmt->streams[streamIndex]->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            streamIndex = -1;
            for (unsigned i = 0; i < artist->m_fmt->nb_streams; ++i) {
                const AVStream *st = artist->m_fmt->streams[i];
                if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !(st->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
                    streamIndex = static_cast<int>(i);
                    break;
                }
            }
        }
        if (streamIndex < 0) {
            return nullptr;
        }
        artist->m_videoStream = streamIndex;

        // Discard every audio/subtitle/attachment stream so demuxing reads only video packets.
        for (unsigned i = 0; i < artist->m_fmt->nb_streams; ++i) {
            if (static_cast<int>(i) != streamIndex) {
                artist->m_fmt->streams[i]->discard = AVDISCARD_ALL;
            }
        }

        const AVStream *st = artist->m_fmt->streams[streamIndex];
        artist->m_codec = avcodec_find_decoder(st->codecpar->codec_id);
        if (!artist->m_codec) {
            return nullptr;
        }

        artist->m_pkt = av_packet_alloc();
        artist->m_frame = av_frame_alloc();
        if (!artist->m_pkt || !artist->m_frame) {
            return nullptr;
        }

        if (artist->m_fmt->duration != AV_NOPTS_VALUE && artist->m_fmt->duration > 0) {
            artist->m_durationSec = static_cast<double>(artist->m_fmt->duration) / static_cast<double>(AV_TIME_BASE);
        } else if (st->duration != AV_NOPTS_VALUE && st->duration > 0) {
            artist->m_durationSec = static_cast<double>(st->duration) * av_q2d(st->time_base);
        }
        artist->m_rotation = streamRotationDegrees(st);
        return artist;
    }

    std::optional<QImage> grab(const std::optional<double> &at)
    {
        AVStream *st = m_fmt->streams[m_videoStream];
        const double sec = at ? std::max(0.0, *at) : (m_durationSec > 0.0 ? m_durationSec * s_faceFraction : 0.0);
        const int64_t startPts = (st->start_time != AV_NOPTS_VALUE) ? st->start_time : 0;
        const int64_t targetTs = startPts + av_rescale_q(static_cast<int64_t>(sec * AV_TIME_BASE), AV_TIME_BASE_Q, st->time_base);

        // First try decoding only intra keyframes (zero reference frames needed).
        // Fall back to reference frames only for streams with non-intra recovery points.
        std::optional<QImage> image = decodeAt(targetTs, AVDISCARD_NONKEY, s_maxKeyPackets);
        if (!image) {
            image = decodeAt(targetTs, AVDISCARD_NONREF, s_maxFallbackPackets);
        }
        return image;
    }

private:
    std::optional<QImage> findCached(int64_t pts)
    {
        for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
            if (it->first == pts) {
                QImage img = it->second;
                if (it != m_cache.begin()) {
                    m_cache.splice(m_cache.begin(), m_cache, it);
                }
                return img;
            }
        }
        return std::nullopt;
    }

    void rememberCached(int64_t pts, const QImage &image)
    {
        if (pts == AV_NOPTS_VALUE || image.isNull()) {
            return;
        }
        for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
            if (it->first == pts) {
                it->second = image;
                m_cache.splice(m_cache.begin(), m_cache, it);
                return;
            }
        }
        m_cache.emplace_front(pts, image);
        while (m_cache.size() > s_cacheLimit) {
            m_cache.pop_back();
        }
    }

    DecoderGuard openDecoder(AVDiscard skipMode) const
    {
        DecoderGuard guard;
        const AVStream *st = m_fmt->streams[m_videoStream];
        guard.ctx = avcodec_alloc_context3(m_codec);
        if (!guard.ctx || avcodec_parameters_to_context(guard.ctx, st->codecpar) < 0) {
            avcodec_free_context(&guard.ctx);
            return guard;
        }
        // The slices of a frame at the same time, which a 4K Blu-ray has: it comes in less than half the time, with
        // no more frames in memory, as there would be with one thread for each. The context is freed immediately after scaling so FFmpeg's internal 4K buffer
        // pool is returned straight to the OS instead of staying resident between seeks.
        guard.ctx->thread_count = s_threads;
        guard.ctx->thread_type = FF_THREAD_SLICE;
        guard.ctx->skip_loop_filter = AVDISCARD_ALL;
        guard.ctx->skip_frame = skipMode;
        guard.ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
        guard.ctx->flags2 |= AV_CODEC_FLAG2_FAST;
        guard.ctx->export_side_data = 0;
        if (avcodec_open2(guard.ctx, m_codec, nullptr) < 0) {
            avcodec_free_context(&guard.ctx);
        }
        return guard;
    }

    std::optional<QImage> decodeAt(int64_t targetTs, AVDiscard skipMode, int maxVideoPackets)
    {
        AVStream *st = m_fmt->streams[m_videoStream];
        av_frame_unref(m_frame);

        if (av_seek_frame(m_fmt, m_videoStream, targetTs, AVSEEK_FLAG_BACKWARD) < 0) {
            av_seek_frame(m_fmt, m_videoStream, 0, AVSEEK_FLAG_BACKWARD);
        }

        DecoderGuard decoder;
        bool gotFrame = false;
        int videoPackets = 0;
        int64_t keyPts = AV_NOPTS_VALUE;

        while (videoPackets < maxVideoPackets && av_read_frame(m_fmt, m_pkt) >= 0) {
            if (m_pkt->stream_index != m_videoStream) {
                av_packet_unref(m_pkt);
                continue;
            }
            const bool isKey = (m_pkt->flags & AV_PKT_FLAG_KEY) != 0;
            const int64_t pktPts = (m_pkt->pts != AV_NOPTS_VALUE) ? m_pkt->pts : m_pkt->dts;

            if (skipMode == AVDISCARD_NONKEY && videoPackets == 0 && !isKey) {
                av_packet_unref(m_pkt);
                continue;
            }
            if (videoPackets == 0) {
                keyPts = pktPts;
                if (keyPts != AV_NOPTS_VALUE) {
                    if (auto cached = findCached(keyPts)) {
                        av_packet_unref(m_pkt);
                        return cached;
                    }
                }
                decoder = openDecoder(skipMode);
                if (!decoder.ctx) {
                    av_packet_unref(m_pkt);
                    return std::nullopt;
                }
            }
            ++videoPackets;

            const int sendRc = avcodec_send_packet(decoder.ctx, m_pkt);
            av_packet_unref(m_pkt);
            if (sendRc < 0 && sendRc != AVERROR(EAGAIN)) {
                continue;
            }
            if (avcodec_receive_frame(decoder.ctx, m_frame) == 0) {
                gotFrame = true;
                break;
            }
        }

        if (!gotFrame && decoder.ctx && videoPackets > 0) {
            avcodec_send_packet(decoder.ctx, nullptr);
            if (avcodec_receive_frame(decoder.ctx, m_frame) == 0) {
                gotFrame = true;
            }
        }

        if (!gotFrame || m_frame->width < 1 || m_frame->height < 1) {
            av_frame_unref(m_frame);
            return std::nullopt;
        }

        const AVRational sar = av_guess_sample_aspect_ratio(m_fmt, st, m_frame);
        double dw = static_cast<double>(m_frame->width);
        double dh = static_cast<double>(m_frame->height);
        if (sar.num > 0 && sar.den > 0) {
            dw *= static_cast<double>(sar.num) / static_cast<double>(sar.den);
        }
        const bool rotatedSideways = (m_rotation == 90 || m_rotation == 270);
        const double maxW = rotatedSideways ? s_maxHeight : s_maxWidth;
        const double maxH = rotatedSideways ? s_maxWidth : s_maxHeight;
        const double scale = std::min({maxW / dw, maxH / dh, 1.0});
        const int outW = std::max(1, static_cast<int>(std::llround(dw * scale)));
        const int outH = std::max(1, static_cast<int>(std::llround(dh * scale)));

        bool fullRange = (m_frame->color_range == AVCOL_RANGE_JPEG);
        const AVPixelFormat srcFmt = normalizePixelFormat(static_cast<AVPixelFormat>(m_frame->format), fullRange);
        const int srcCs = swsColorSpace(m_frame->colorspace, m_frame->height);
        const int srcRange = fullRange ? 1 : 0;

        m_sws = sws_getCachedContext(m_sws, m_frame->width, m_frame->height, srcFmt, outW, outH, AV_PIX_FMT_RGBA, SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
        if (!m_sws) {
            av_frame_unref(m_frame);
            return std::nullopt;
        }
        sws_setColorspaceDetails(m_sws, sws_getCoefficients(srcCs), srcRange, sws_getCoefficients(SWS_CS_ITU709), 1, 0, 1 << 16, 1 << 16);

        const int stride = outW * 4;
        m_pixels.assign(static_cast<size_t>(stride) * static_cast<size_t>(outH), 0);
        uint8_t *dstData[4] = {m_pixels.data(), nullptr, nullptr, nullptr};
        int dstLinesize[4] = {stride, 0, 0, 0};
        sws_scale(m_sws, m_frame->data, m_frame->linesize, 0, m_frame->height, dstData, dstLinesize);

        const bool isPq = (m_frame->color_trc == AVCOL_TRC_SMPTE2084 || st->codecpar->color_trc == AVCOL_TRC_SMPTE2084);

        // Immediately release the decoded 4K frame and close the codec context (freeing its DPB pool).
        av_frame_unref(m_frame);
        avcodec_free_context(&decoder.ctx);

        if (isPq) {
            Thumbnails::darkenPq(m_pixels.data(), m_pixels.size());
        }
        for (size_t i = 3; i < m_pixels.size(); i += 4) {
            m_pixels[i] = 255;
        }

        QImage image = QImage(m_pixels.data(), outW, outH, stride, QImage::Format_RGBX8888).copy();
        if (m_rotation != 0) {
            QTransform transform;
            transform.rotate(m_rotation);
            image = image.transformed(transform, Qt::FastTransformation);
        }

        rememberCached(keyPts, image);
        return image;
    }

    AVFormatContext *m_fmt = nullptr;
    const AVCodec *m_codec = nullptr;
    SwsContext *m_sws = nullptr;
    AVPacket *m_pkt = nullptr;
    AVFrame *m_frame = nullptr;
    int m_videoStream = -1;
    int m_rotation = 0;
    double m_durationSec = 0.0;
    std::list<std::pair<int64_t, QImage>> m_cache;
    std::vector<uint8_t> m_pixels;
};
}

Thumbnails::Thumbnails(GiveCallback give)
    : m_shared(std::make_shared<Shared>())
    , m_thread([shared = m_shared, cb = std::move(give)]() mutable {
        pthread_setname_np(pthread_self(), "thumbnails");
        run(std::move(shared), std::move(cb));
    })
{
}

Thumbnails::~Thumbnails()
{
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->quit = true;
    }
    m_shared->cv.notify_all();
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

void Thumbnails::of(const std::optional<QString> &path)
{
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->film = (path && path->startsWith(u'/')) ? path : std::nullopt;
        m_shared->at = std::nullopt;
        m_shared->face = std::nullopt;
    }
    m_shared->cv.notify_all();
}

void Thumbnails::peek(double atSeconds)
{
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->at = atSeconds;
    }
    m_shared->cv.notify_all();
}

void Thumbnails::faceOf(const QString &film, const fs::path &file)
{
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->others.emplace_back(film, file);
    }
    m_shared->cv.notify_all();
}

void Thumbnails::face(const fs::path &file)
{
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->face = file;
    }
    m_shared->cv.notify_all();
}

void Thumbnails::run(std::shared_ptr<Shared> shared, GiveCallback give)
{
    std::unique_ptr<ThumbnailArtist> artist;

    while (true) {
        std::optional<QString> film;
        std::optional<double> at;
        std::optional<fs::path> face;
        bool quit = false;
        bool timedOut = false;

        {
            std::unique_lock lock(shared->mutex);
            const auto ready = [&] {
                const bool ofThis = shared->film && (shared->at || shared->face);
                const bool ofOther = !shared->film && !shared->others.empty();
                return shared->quit || ofThis || ofOther;
            };
            timedOut = !shared->cv.wait_for(lock, s_idle, ready);
            quit = shared->quit;
            film = shared->film;
            at = std::exchange(shared->at, std::nullopt);
            if (!at) {
                face = std::exchange(shared->face, std::nullopt);
            }
            if (!film && !shared->others.empty()) {
                auto [otherFilm, otherFile] = std::move(shared->others.front());
                shared->others.pop_front();
                film = std::move(otherFilm);
                at = std::nullopt;
                face = std::move(otherFile);
            }
        }

        if (quit) {
            return;
        }
        if (timedOut) {
            if (artist) {
                artist.reset();
                Memory::giveBack();
            }
            continue;
        }
        if (!film || (!at && !face)) {
            continue;
        }
        if (!artist || artist->film != *film) {
            artist.reset();
            artist = ThumbnailArtist::open(*film);
            if (!artist) {
                continue;
            }
        }
        if (auto image = artist->grab(at)) {
            give(face, *image);
        }
        bool morePending = false;
        {
            std::lock_guard lock(shared->mutex);
            morePending = shared->at.has_value() || shared->face.has_value() || (!shared->film && !shared->others.empty());
        }
        if (!morePending) {
            Memory::giveBack();
        }
    }
}

void Thumbnails::darkenPq(uint8_t *rgba, size_t byteCount)
{
    std::array<float, 256> light{};
    for (size_t i = 0; i < 256; ++i) {
        light[i] = static_cast<float>(pqToNits(static_cast<double>(i) / 255.0) / SdrWhite);
    }
    std::array<uint8_t, 1024> gamma{};
    for (size_t i = 0; i < 1024; ++i) {
        gamma[i] = static_cast<uint8_t>(std::pow(static_cast<double>(i) / 1023.0, 1.0 / 2.2) * 255.0);
    }
    const float white = static_cast<float>(1000.0 / SdrWhite);
    for (size_t i = 0; i + 3 < byteCount; i += 4) {
        const float r = light[rgba[i]];
        const float g = light[rgba[i + 1]];
        const float b = light[rgba[i + 2]];
        const std::array<float, 3> out = {
            1.6605f * r - 0.5876f * g - 0.0728f * b,
            -0.1246f * r + 1.1329f * g - 0.0083f * b,
            -0.0182f * r - 0.1006f * g + 1.1187f * b,
        };
        const float peak = std::max({0.0f, out[0], out[1], out[2]});
        const float scale = peak > 0.0f ? (1.0f + peak / (white * white)) / (1.0f + peak) : 0.0f;
        for (size_t c = 0; c < 3; ++c) {
            const float mapped = std::clamp(out[c] * scale, 0.0f, 1.0f);
            rgba[i + c] = gamma[static_cast<size_t>(mapped * 1023.0f)];
        }
    }
}
