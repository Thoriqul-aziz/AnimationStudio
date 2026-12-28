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
            for (auto i = size_t(x * perPixel); i < size_t((x + 1) * perPixel) + 1 && i < wave.peaks.size(); ++i)
                peak = std::max(peak, wave.peaks[i]);
            const int h = int(peak * (height() / 2 - 2));
            p.drawLine(left + x, height() / 2 - h, left + x, height() / 2 + h);
        }
        p.setPen(QColor(230, 90, 90));
        const int head = left + win.frame * span / last;
        p.drawLine(head, 0, head, height());
    }
private:
    MainWindow& win;
    QString path, error;
};
