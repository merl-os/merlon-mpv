pragma Singleton

import QtQuick

/** What the engine finds of the picture, said with words, and how each thing is mended. */
QtObject {
    readonly property var report: film.fidelity ?? {}
    readonly property var facts: report.facts ?? {}
    readonly property var screen: facts.screen ?? {}
    readonly property string verdict: report.verdict ?? ""
    readonly property bool sure: report.sure ?? true

    function color(level: string): color {
        return level === "degraded" ? Look.negative : level === "adapted" ? Look.caution : level === "faithful" ? Look.good : Look.dimInk;
    }
    function glyph(level: string): string {
        return level === "degraded" ? "warning" : level === "adapted" ? "arrow_swap" : level === "faithful" ? "shield_checkmark" : "info";
    }
    function title(): string {
        switch (verdict) {
        case "degraded": return i18nc("@title verdict on the picture", "Degraded");
        case "adapted": return i18nc("@title verdict on the picture", "Adapted");
        }
        return i18nc("@title verdict on the picture", "Faithful");
    }
    function meaning(): string {
        switch (verdict) {
        case "degraded": return i18nc("@info", "Quality is being lost, and it could be avoided.");
        case "adapted": return i18nc("@info", "The video does not reach the screen as it is. These are the reasons.");
        }
        return sure ? i18nc("@info", "What reaches the screen is what the video has.")
                    : i18nc("@info", "The player gives exactly what the video has. What comes after cannot be fully checked.");
    }

    function rate(value: real): string {
        return i18nc("@info refresh rate", "%1 Hz", Format.brief(value, 3));
    }
    function nits(value: real): string {
        return i18nc("@info brightness", "%1 nits", Format.number(value));
    }
    function fps(value: real): string {
        return i18nc("@info frames per second", "%1 fps", Format.brief(value, 3));
    }
    /** What to do about it: its button, if anything can be done from here. */
    function mend(text: string, action: var): var {
        return { mend: text, action };
    }
    function screenSettings(text = ""): var {
        return mend(text || i18nc("@action:button", "Screen settings"), () => Qt.openUrlExternally("systemsettings://kcm_kscreen"));
    }

    /** { title, text, mend, action } */
    function words(finding: var): var {
        const say = (title, text, how = {}) => Object.assign({ title, text }, how);
        const f = finding;
        switch (f.id) {
        // Of the video.
        case "dolby-vision-layer":
            return say(i18nc("@title", "Dolby Vision without its second layer"),
                i18nc("@info", "Part of the picture goes in a second layer, which is not in this file or cannot be read. What is seen is the first one, with its Dolby Vision data."));
        case "interlaced":
            return say(i18nc("@title", "Interlaced video"), i18nc("@info", "Moving edges look like a comb."),
                mend(i18nc("@action:button", "Deinterlace"), () => film.set("deinterlace", "auto")));

        // Of the decoder.
        case "processor":
            return say(i18nc("@title", "Decoded by the processor"),
                i18nc("@info", "The graphics card does not know this format. It looks the same, but it takes more power."));
        case "lost":
            return say(i18ncp("@title", "%1 frame lost", "%1 frames lost", f.count),
                f.processor ? i18nc("@info in the last seconds", "In the last few seconds. The processor does not have time to decode them.")
                            : i18nc("@info in the last seconds", "In the last few seconds. The computer does not have time to draw them."),
                f.processor || f.light ? {} : mend(i18nc("@action:button", "Draw with less work"), () => film.choose("quality", film.settings.quality === "best" ? "balanced" : "light")));

        // Of the drawing.
        case "hdr-to-sdr":
            return !f.can ? say(i18nc("@title", "HDR converted to SDR"), i18nc("@info", "The screen has no HDR."))
                : f.on ? say(i18nc("@title", "HDR converted to SDR"), i18nc("@info", "HDR is on, but the screen cannot go above its own white."), screenSettings())
                : say(i18nc("@title", "HDR converted to SDR"),
                    f.peak > 0 && f.peak < 600
                        ? i18nc("@info", "The HDR of the screen is off. With %1 at most, turning it on would gain little.", nits(f.peak))
                        : i18nc("@info", "The HDR of the screen is off."), screenSettings());
        case "too-bright":
            return say(i18nc("@title", "Brighter than the screen"),
                f.film > 0 ? i18nc("@info", "The video goes up to %1 and the screen to %2. The highlights are compressed.", nits(f.film), nits(f.screen))
                           : i18nc("@info", "The video does not say how bright it gets, and the screen goes up to %1. The highlights may be compressed.", nits(f.screen)));
        case "wide-gamut":
            return say(i18nc("@title", "Colours that do not fit"),
                i18nc("@info", "The video has more colours than those of SDR. The most vivid ones are brought down."));
        case "gamma-converted":
            return say(i18nc("@title", "Converted gamma"), i18nc("@info", "You have chosen to convert it, and it lightens the shadows."),
                mend(i18nc("@action:button", "Do not convert"), () => film.choose("sdrGamma", "keep")));
        case "adjusted":
            return say(i18nc("@title", "Adjusted picture"), i18nc("@info", "You have changed the brightness, the contrast or the colour."),
                mend(i18nc("@action:button", "Leave as it is"), () => ["brightness", "contrast", "saturation", "gamma", "hue"].forEach(name => film.set(name, 0))));
        case "light":
            return say(i18nc("@title", "Light quality"), i18nc("@info", "You have chosen it to spare the graphics card. Edges and fine detail are softer."),
                mend(i18nc("@action:button", "Best quality"), () => film.choose("quality", "best")));
        case "debanded":
            return say(i18nc("@title", "Smoothed bands"), i18nc("@info", "It improves the skies of a video with little quality, but it takes fine detail."),
                mend(i18nc("@action:button", "Turn off"), () => film.choose("deband", false)));
        case "blended":
            return say(i18nc("@title", "Blended frames"), i18nc("@info", "It evens out the movement with frames that the video does not have."),
                mend(i18nc("@action:button", "Turn off"), () => film.choose("interpolation", false)));
        case "shaders":
            return say(i18nc("@title", "With shaders"), i18nc("@info", "The ones in your settings change the picture."),
                mend(i18nc("@action:button", "Remove them"), () => film.set("glsl-shaders", "")));
        case "deinterlaced":
            return say(i18nc("@title", "Deinterlaced"), i18nc("@info", "Half of each frame is worked out from the others. The screen cannot show it as it is."));
        case "stretched":
            return say(i18nc("@title", "Other proportions"), i18nc("@info", "It is not shown with those that the video says."),
                mend(i18nc("@action:button", "Its own"), () => film.set("video-aspect-override", "-2")));
        case "cropped":
            return say(i18nc("@title", "Cropped"), i18nc("@info", "Part of the picture is left out to fill the screen."),
                mend(i18nc("@action:button", "Show all"), () => film.set("panscan", 0)));
        case "speed":
            return say(i18nc("@title", "At another speed"), i18nc("@info", "It goes at %1×.", Format.brief(f.speed, 2)),
                mend(i18nc("@action:button", "Normal speed"), () => film.set("speed", 1)));
        case "shrunk":
            return say(i18nc("@title", "Smaller than the video"),
                f.whole ? i18nc("@info", "It is seen at %1% of its size, without its finest detail.", Math.round(f.part * 100))
                        : i18nc("@info", "The screen has fewer pixels than the video. It is seen at %1% of its size.", Math.round(f.part * 100)),
                f.whole ? mend(i18nc("@action:button", "Full screen"), () => host.toggleFullScreen()) : {});

        // Of what the compositor gets and does.
        case "refused":
            return say(i18nc("@title", "Plasma does not know what it gets"),
                i18nc("@info", "It has not accepted the description of the colours, so it may show them wrong."));
        case "fewer-bits":
            return say(i18nc("@title", "%1 bits instead of %2", f.output, f.film),
                i18nc("@info", "The graphics card does not give more here. The difference is spread as very fine noise, so that no bands are seen."));
        case "night-light":
            return say(i18nc("@title", "Night light"), i18nc("@info", "Plasma makes the screen warmer, at %1 K: no colour is what it should be.", f.temperature),
                mend(i18nc("@action:button", "Pause it"), () => nightLight.inhibit()));

        // Of the screen.
        case "no-screen":
            return say(i18nc("@title", "Unknown screen"), i18nc("@info", "Plasma does not say how it is."));
        case "no-profile":
            return say(i18nc("@title", "Screen without a profile"),
                f.hdr ? i18nc("@info", "Plasma takes its colours for the usual ones of HDR, without knowing. With a colour profile, it would correct them.")
                      : i18nc("@info", "Plasma takes its colours for the usual ones (sRGB), without knowing. With a colour profile, it would correct them."),
                screenSettings());

        // Of the pace.
        case "no-pace":
            return say(i18nc("@title", "Variable frame rate"), i18nc("@info", "The video does not have a fixed one, so its movement cannot be checked."));
        case "uneven":
            return say(i18nc("@title", "Uneven movement"),
                f.better ? i18nc("@info", "%1 do not fit in %2: some frames last longer than others. The screen can go at %3.", fps(f.rate), rate(f.refresh), rate(f.better))
                         : i18nc("@info", "%1 do not fit in %2: some frames last longer than others. At this size, the screen has nothing better.", fps(f.rate), rate(f.refresh)),
                f.better ? screenSettings() : {});
        case "too-slow":
            return say(i18nc("@title", "Screen too slow"),
                f.better ? i18nc("@info", "The video goes at %1 and the screen at %2: not all frames are seen. The screen can go at %3.", fps(f.rate), rate(f.refresh), rate(f.better))
                         : i18nc("@info", "The video goes at %1 and the screen at %2: not all frames are seen.", fps(f.rate), rate(f.refresh)),
                f.better ? screenSettings() : {});
        case "late":
            return say(i18nc("@title", "Stutter"),
                i18nc("@info", "Of the last %1 frames, %2 have not lasted what they should.", Format.number(f.frames), Format.number(f.count)));

        // Of the sound.
        case "fewer-channels":
            return say(i18nc("@title", "Mixed sound"),
                i18nc("@info", "The video has %1 and the output %2.", Format.channels(f.film), Format.channels(f.output)));
        case "other-rate":
            return say(i18nc("@title", "Converted sound"),
                i18nc("@info", "From %1 kHz to %2 kHz, that is what the output takes.", Format.brief(f.film / 1000, 1), Format.brief(f.output / 1000, 1)));
        case "sound-stretched":
            return say(i18nc("@title", "Sound to the pace of the screen"),
                i18nc("@info", "It goes %1% faster, so that every frame falls on its refresh. It cannot be heard.", Format.brief(f.part * 100, 3)));
        }
        return say(f.id, "");
    }

    /** All the way, from the file to the eye: [{ id, name, lines, level }] */
    readonly property var path: {
        const v = facts;
        if (!v.width) {
            return [];
        }
        const size = (w, h) => `${Math.round(w)} × ${Math.round(h)}`;
        const join = parts => parts.filter(part => part).join(" · ");
        const hdr = ["pq", "hlg"].includes(v.transfer);
        const curves = { pq: "PQ", hlg: "HLG", srgb: "sRGB" };
        const gamuts = { "bt.601-525": "BT.601", "bt.601-625": "BT.601" };
        const curve = curves[v.transfer] ?? String(v.transfer).toUpperCase();
        const gamut = gamuts[v.primaries] ?? String(v.primaries).toUpperCase();
        const range = v.dolbyVision ? `Dolby Vision ${v.dolbyVision}` : v.transfer === "pq" ? "HDR10" : v.transfer === "hlg" ? "HLG" : "SDR";
        const same = Math.abs(v.drawnWidth - v.width) < 2;
        const sound = s => join([Format.channels(s.channels), i18nc("@info", "%1 kHz", Format.brief(s.rate / 1000, 1))]);
        const profile = screen.hdr ? screen.hdrProfile : screen.profile;
        const colors = profile?.file ? i18nc("@info colours of the screen", "Profile: %1", profile.file.split("/").pop())
            : profile === "maker" ? i18nc("@info colours of the screen", "Colours: those that its maker says")
            : i18nc("@info colours of the screen", "Colours: taken for the usual ones");
        const each = v.rate > 0 ? v.refreshRate / v.rate : 0;
        const steps = [
            { id: "film", name: i18nc("@label step of the picture", "Video"), lines: [
                join([Format.codec(v.codec), v.profile, size(v.width, v.height), i18nc("@info", "%1 bits", v.bits)]),
                join([range, curve, gamut, v.filmPeak > 0 ? i18nc("@info", "up to %1", nits(v.filmPeak)) : "", v.rate > 0 ? fps(v.rate) : ""]),
            ] },
            { id: "decoder", name: i18nc("@label step of the picture", "Decoding"), lines: [
                v.decoder ? i18nc("@info", "Graphics card (%1)", v.decoder) : i18nc("@info", "Processor"),
                v.lostInAll > 0 ? i18ncp("@info", "%1 frame lost since it was opened", "%1 frames lost since it was opened", v.lostInAll) : i18nc("@info", "No frames lost"),
            ] },
            { id: "drawing", name: i18nc("@label step of the picture", "Drawing"), lines: [
                same ? i18nc("@info", "Pixel by pixel, without scaling") : i18nc("@info", "Scaled to %1 with %2", size(v.drawnWidth, v.drawnHeight), v.scaler),
                hdr && !v.untouched ? join([i18nc("@info", "Tone mapping: %1", v.toneMapping), v.scenePeak > 0 ? i18nc("@info", "this scene, %1", nits(v.scenePeak)) : ""]) : "",
                v.milliseconds > 0 ? i18nc("@info", "%1 ms per frame, on %2", Format.brief(v.milliseconds, 1), v.renderer.split("/")[0]) : "",
            ] },
            { id: "output", name: i18nc("@label step of the picture", "Output"), lines: [
                v.outputHdr ? join(["HDR", "PQ", "BT.2020", i18nc("@info", "up to %1", nits(v.outputPeak))])
                    : join(["SDR", "BT.709", hdr ? "" : v.gammaConverted ? "gamma 2.2" : i18nc("@info", "the values of the video")]),
                i18nc("@info", "%1 bits", v.outputBits),
            ] },
            { id: "compositor", name: "Plasma", lines: [
                v.direct ? i18nc("@info", "Takes it straight to the screen") : i18nc("@info", "Puts it together with the rest of the desktop"),
                v.nightLight ? i18nc("@info", "Night light at %1 K", v.nightLight) : "",
            ] },
            { id: "screen", name: i18nc("@label step of the picture", "Screen"), lines: v.screen ? [
                join([screen.model, size(screen.mode.width, screen.mode.height), rate(screen.mode.rate)]),
                join([screen.hdr ? i18nc("@info", "HDR on") : screen.canHdr ? i18nc("@info", "HDR off") : i18nc("@info", "Without HDR"),
                      screen.peak > 0 ? i18nc("@info", "up to %1", nits(screen.peak)) : ""]),
                colors,
            ] : [i18nc("@info", "Unknown")] },
            { id: "pace", name: i18nc("@label step of the picture", "Pace"), lines: [
                each > 0 ? i18nc("@info", "%1 refreshes for each frame", Format.brief(each, 2)) : i18nc("@info", "Unknown"),
                v.frames > 0 ? i18nc("@info", "%1 of the last %2 on time", Format.number(v.frames - v.late), Format.number(v.frames)) : i18nc("@info", "Measuring…"),
            ] },
        ];
        if (v.soundIn) {
            steps.push({ id: "sound", name: i18nc("@label step of the picture", "Sound"), lines: [
                join([Format.codec(v.sound), sound(v.soundIn)]),
                v.passthrough ? i18nc("@info", "Untouched, for the receiver to decode it") : v.soundOut ? i18nc("@info", "Output: %1", sound(v.soundOut)) : "",
            ] });
        }
        const order = ["note", "unknown", "adapted", "degraded"];
        const worst = id => (report.findings ?? []).filter(f => f.step === id).reduce((worst, f) => order.indexOf(f.level) > order.indexOf(worst) ? f.level : worst, "faithful");
        return steps.map(step => Object.assign(step, { lines: step.lines.filter(line => line), level: worst(step.id) }));
    }

    /** All of it, to paste somewhere else. */
    function text(): string {
        const findings = (report.findings ?? []).map(finding => {
            const said = words(finding);
            return `- ${said.title}: ${said.text}`;
        });
        const steps = path.map(step => `${step.name}: ${step.lines.join(" · ")}`);
        return [film.title, `${title()}. ${meaning()}`, ...findings, "", ...steps].join("\n");
    }
}
