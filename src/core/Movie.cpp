#include "core/Movie.h"

namespace aas {
Result<MoviePlan> planMovie(const std::vector<Scene>& scenes) {
    using Out = Result<MoviePlan>;
    if (scenes.empty()) return Out::fail("There are no scenes");
    MoviePlan plan;
    const int fps = scenes.front().fps;
    for (size_t i = 0; i < scenes.size(); ++i) {
        const Scene& s = scenes[i];
        if (s.fps != fps) return Out::fail("All scenes need the same frame rate (Edit > Scene settings)");
        int overlap = 0;  // at most half of either neighbour, so transitions never collide
        if (i > 0 && s.transition != Transition::Cut)
            overlap = std::clamp(s.transitionFrames, 0, std::min(s.frames, scenes[i - 1].frames) / 2);
        const int start = s.transition == Transition::Dissolve ? plan.frames - overlap : plan.frames;
        plan.starts.push_back(start);
        plan.overlap.push_back(overlap);
        plan.frames = start + s.frames;
        for (AudioTrack track : s.audio) {
            const int room = s.frames - track.start;
            if (room <= 0) continue;
            const double end = track.trimIn + double(room) / fps;
            track.trimOut = track.trimOut > 0 ? std::min(track.trimOut, end) : end;
            track.start += start;
            plan.audio.push_back(track);
        }
    }
    return Out::ok(std::move(plan));
}

QImage movieFrame(const std::vector<Scene>& scenes, const MoviePlan& plan, int frame) {
    const QSize size(scenes.front().width, scenes.front().height);
    QImage out(size, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::black);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    for (size_t i = 0; i < scenes.size(); ++i) {
        const Scene& s = scenes[i];
        const int local = frame - plan.starts[i];
        if (local < 0 || local >= s.frames) continue;
        QImage page(s.width, s.height, QImage::Format_ARGB32_Premultiplied);
        page.fill(Qt::white);
        QPainter pp(&page);
        pp.setTransform(s.camera(local));
        paint(pp, s, local);
        pp.end();
        double opacity = 1;
        const int in = plan.overlap[i];
        if (s.transition == Transition::Dissolve && local < in) opacity = double(local + 1) / (in + 1);
        if (s.transition == Transition::Fade && local < in / 2) opacity = double(local) / (in / 2);
        if (i + 1 < scenes.size() && scenes[i + 1].transition == Transition::Fade) {
            const int half = plan.overlap[i + 1] / 2, left = s.frames - 1 - local;
            if (left < half) opacity = std::min(opacity, double(left) / half);
        }
        const QSize fitted = s.size().scaled(size, Qt::KeepAspectRatio);
        p.setOpacity(opacity);
        p.drawImage(QRect(QPoint((size.width() - fitted.width()) / 2, (size.height() - fitted.height()) / 2), fitted), page);
    }
    return out;
}
}
