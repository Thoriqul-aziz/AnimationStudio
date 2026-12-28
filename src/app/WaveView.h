#pragma once
#include "app/TrackView.h"
#include "core/Wav.h"

// The current scene's audio, lined up with the timeline frames.
class WaveView : public QWidget {
public:
    explicit WaveView(MainWindow& w) : win(w) { setFixedHeight(40); hide(); }
    void sync() {
        if (win.scene.audio != path) {
            path = win.scene.audio;
            const auto r = aas::readWav(path);
            wave = r ? r.value() : aas::Waveform{};
            error = r || path.isEmpty() ? QString() : "Audio unavailable: " + r.error();
        }
        setVisible(!path.isEmpty());
        update();
    }
    aas::Waveform wave;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setPen(palette().text().color());
        const int left = TrackView::kLabel + 8, span = std::max(1, width() - TrackView::kLabel - 16);
        const int last = std::max(1, win.scene.frames - 1);
        p.drawText(QRect(6, 0, TrackView::kLabel - 6, height()), Qt::AlignVCenter, "Audio");
        if (!error.isEmpty()) return p.drawText(left, 24, error);
        p.setPen(QColor(100, 190, 140));
        const double perPixel = double(last) / span / win.scene.fps * aas::Waveform::kPeaksPerSecond;
        for (int x = 0; x <= span; ++x) {
            float peak = 0;
            const double first = x * perPixel
                - double(win.scene.audioStart) / win.scene.fps * aas::Waveform::kPeaksPerSecond;
            if (first < 0) continue;
            for (auto i = size_t(first); i < size_t(first + perPixel) + 1 && i < wave.peaks.size(); ++i)
                peak = std::max(peak, wave.peaks[i]);
            const int h = int(peak * win.scene.volume * (height() / 2 - 2));
            p.drawLine(left + x, height() / 2 - h, left + x, height() / 2 + h);
        }
        p.setPen(QColor(230, 90, 90));
        const int head = left + win.frame * span / last;
        p.drawLine(head, 0, head, height());
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        win.stop();
        before = win.scene;
        pressX = e->position().x();
        dragging = true;
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!dragging) return;
        const int span = std::max(1, width() - TrackView::kLabel - 16);
        const int moved = qRound((e->position().x() - pressX) * std::max(1, win.scene.frames - 1) / span);
        win.scene.audioStart = std::clamp(before.audioStart + moved, 0, 100000);
        update();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || !dragging) return;
        dragging = false;
        if (win.scene.audioStart != before.audioStart) win.commit(before, "Move audio");
    }
private:
    MainWindow& win;
    QString path, error;
    aas::Scene before;
    double pressX = 0;
    bool dragging = false;
};
