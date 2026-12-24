pragma Singleton

import QtQuick

/** Figures and codes, for people. */
QtObject {
    /** 1:02:03, or 1:02:03.456 if precise. */
    function time(seconds: real, precise = false): string {
        const sign = seconds < 0 ? "-" : "";
        const total = precise ? Math.round(Math.abs(seconds) * 1000) / 1000 : Math.floor(Math.abs(seconds));
        const whole = Math.floor(total);
        const two = number => String(number).padStart(2, "0");
        const hours = Math.floor(whole / 3600);
        const minutes = Math.floor(whole / 60) % 60;
        const text = hours > 0 ? `${hours}:${two(minutes)}:${two(whole % 60)}` : `${minutes}:${two(whole % 60)}`;
        return sign + (precise ? `${text}.${String(Math.round((total - whole) * 1000)).padStart(3, "0")}` : text);
    }
    /** The other way round: 1:02:03.4, 62:03, 90, or the number of a frame after #. NaN if it is nothing. */
    function parse(text: string): real {
        const frame = text.match(/^\s*#\s*(\d+)\s*$/);
        if (frame) {
            return film.containerFps > 0 ? Number(frame[1]) / film.containerFps : NaN;
        }
        if (!/^\s*\d+(:\d+){0,2}([.,]\d*)?\s*$/.test(text)) {
            return NaN;
        }
        return text.trim().replace(",", ".").split(":").reduce((total, part) => total * 60 + Number(part), 0);
    }
    function number(value: real, decimals = 0): string {
        return Number(value).toLocaleString(Qt.locale(), "f", decimals);
    }
    /** Without decimals that say nothing. */
    function brief(value: real, decimals = 3): string {
        const rounded = Number(value.toFixed(decimals));
        const needed = (String(rounded).split(".")[1] ?? "").length;
        return number(rounded, needed);
    }
    function delay(seconds: real): string {
        const ms = Math.round(seconds * 1000);
        return i18nc("@info delay", "%1 ms", (ms > 0 ? "+" : ms < 0 ? "−" : "") + number(Math.abs(ms)));
    }
    /** "spa" → Español. In its own language, so that whoever speaks it knows it. */
    function language(code: var): string {
        if (!code || code === "und") {
            return "";
        }
        const name = host.languageName(code);
        return name ? name.charAt(0).toUpperCase() + name.slice(1) : code;
    }
    function channels(count: var): string {
        return ({ 1: i18nc("@info audio channels", "mono"), 2: i18nc("@info audio channels", "stereo"), 6: "5.1", 7: "6.1", 8: "7.1" })[count]
            ?? (count ? i18ncp("@info", "%1 channel", "%1 channels", count) : "");
    }
    function codec(name: var): string {
        return ({
            hevc: "HEVC", h264: "H.264", av1: "AV1", vp9: "VP9", vp8: "VP8", vvc: "VVC", mpeg2video: "MPEG-2", mpeg4: "MPEG-4", vc1: "VC-1",
            wmv3: "WMV9", prores: "ProRes", ac3: "Dolby Digital", eac3: "Dolby Digital Plus", truehd: "Dolby TrueHD", dts: "DTS",
            aac: "AAC", mp3: "MP3", flac: "FLAC", opus: "Opus", vorbis: "Vorbis", pcm_s16le: "PCM", pcm_s24le: "PCM", pcm_bluray: "PCM",
            subrip: "SRT", ass: "ASS", ssa: "SSA", hdmv_pgs_subtitle: "PGS", dvd_subtitle: "VobSub", webvtt: "WebVTT", mov_text: "MP4",
            dvb_subtitle: "DVB",
        })[name] ?? (name ? String(name).toUpperCase() : "");
    }
    /** What to call a track: its language, and its title if it says anything else. */
    function track(track: var): string {
        const language = this.language(track.lang);
        // Of a file of its own, mpv gives what its name has of different.
        const title = track.external && language ? "" : track.title ?? "";
        const said = title && !title.toLowerCase().startsWith(language.toLowerCase());
        return !language ? title || i18nc("@item", "Track %1", track.id) : said ? `${language} — ${title}` : title || language;
    }
    function trackDetails(track: var): string {
        const parts = [codec(track.codec)];
        if (track.type === "audio") {
            parts.push(channels(track["demux-channel-count"]));
            if (track["demux-samplerate"] && track["demux-samplerate"] !== 48000) {
                parts.push(i18nc("@info", "%1 kHz", brief(track["demux-samplerate"] / 1000, 1)));
            }
        } else {
            parts.push(track.forced ? i18nc("@info kind of subtitles", "forced") : "");
            parts.push(track["hearing-impaired"] ? i18nc("@info kind of subtitles", "for the deaf") : "");
        }
        parts.push(track.external ? i18nc("@info the track is in a file of its own", "in another file") : "");
        return parts.filter(part => part).join(" · ");
    }
    /** Those of mpv, for people. */
    function reason(text: string): string {
        switch (text) {
        case "loading failed": return i18nc("@info why it is not played", "it cannot be read");
        case "unrecognized file format": return i18nc("@info why it is not played", "it is not a video, or not one that is known");
        case "no audio or video data played": return i18nc("@info why it is not played", "it has neither picture nor sound");
        }
        return text;
    }
    /** What the screen of notices says of something that has been changed. */
    function osd(id: string, value: var): var {
        const tracks = kind => film.trackList.find(track => track.type === kind && track.id === value);
        const chapter = film.chapterList[film.chapter];
        switch (id) {
        case "volume": return ["speaker_2", i18nc("@info", "Volume %1%", Math.round(value))];
        case "mute": return value ? ["speaker_mute", i18nc("@info", "Muted")] : ["speaker_2", i18nc("@info", "Volume %1%", Math.round(film.volume))];
        case "pause": return value ? ["pause", i18nc("@info", "Paused")] : ["play", i18nc("@info", "Playing")];
        case "stop": return ["pause", i18nc("@info", "Stopped")];
        case "seek": return [value < 0 ? "skip_back_10" : "", "time"];
        case "frame": return [value < 0 ? "previous_frame" : "next_frame", "frame"];
        case "chapter": return ["list", chapter?.title || i18nc("@info", "Chapter %1", film.chapter + 1)];
        case "speed": return ["top_speed", i18nc("@info", "Speed %1×", brief(value, 2))];
        case "ab-loop-a": return ["repeat", value === null ? i18nc("@info", "Nothing is repeated") : i18nc("@info", "Repeat from %1", time(value, true))];
        case "ab-loop-b": return ["repeat", i18nc("@info", "Repeat up to %1", time(value, true))];
        case "loop-film": return ["repeat", value ? i18nc("@info", "The video will be repeated") : i18nc("@info", "The video will not be repeated")];
        case "audio": return ["music_note_2", tracks("audio") ? track(tracks("audio")) : i18nc("@info", "Without audio")];
        case "sub": return ["closed_caption", tracks("sub") ? track(tracks("sub")) : i18nc("@info", "Without subtitles")];
        case "audio-delay": return ["timer", i18nc("@info", "Audio delay: %1", delay(value))];
        case "sub-visibility": return ["closed_caption", value ? i18nc("@info", "Subtitles shown") : i18nc("@info", "Subtitles hidden")];
        case "sub-delay": return ["timer", i18nc("@info", "Subtitle delay: %1", delay(value))];
        case "sub-scale": return ["closed_caption", i18nc("@info", "Subtitles at %1%", Math.round(value * 100))];
        case "sub-pos": return ["closed_caption", i18nc("@info", "Subtitles at height %1", Math.round(100 - value))];
        case "on-top": return ["pin", value ? i18nc("@info", "Always on top") : i18nc("@info", "No longer on top")];
        case "picture": return ["camera", i18nc("@info", "Saved as %1", String(value).split("/").pop())];
        case "resumed": return ["history", i18nc("@info", "Continues at %1. Home, to start again", time(value))];
        }
        return ["info", id];
    }
}
