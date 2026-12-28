#pragma once
#include "app/TrackView.h"
#include "core/Wav.h"
#include <QHash>
#include <QInputDialog>
#include <QMenu>

// One lane per audio track, lined up with the frames. Drag to move; right-click for options.
class WaveView : public QWidget {
public:
    static constexpr int kLane = 32;
    explicit WaveView(MainWindow& w) : win(w) { hide(); }
    void sync() {
        for (const auto& t : win.scene.audio)
            if (!waves.contains(t.path)) {
                const auto r = aas::readWav(t.path);
                waves.insert(t.path, r ? r.value() : aas::Waveform{});  // empty marks unreadable
            }
        setFixedHeight(int(win.scene.audio.size()) * kLane);
        setVisible(!win.scene.audio.empty());
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const int left = TrackView::kLabel + 8, span = std::max(1, width() - TrackView::kLabel - 16);
        const int last = std::max(1, win.scene.frames - 1);
        const double perPixel = double(last) / span / win.scene.fps * aas::Waveform::kPeaksPerSecond;
        for (int n = 0; n < int(win.scene.audio.size()); ++n) {
            const auto& t = win.scene.audio[n];
            const auto wave = waves.value(t.path);
            const int mid = n * kLane + kLane / 2;
            p.setPen(palette().text().color());
            p.drawText(QRect(6, n * kLane, TrackView::kLabel - 6, kLane), Qt::AlignVCenter,
                       p.fontMetrics().elidedText(t.path.section('/', -1), Qt::ElideRight, TrackView::kLabel - 8));
            if (wave.peaks.empty()) p.drawText(left, mid + 4, "Cannot read this file");
            p.setPen(QColor(100, 190, 140));
            const double offset = double(t.start) / win.scene.fps * aas::Waveform::kPeaksPerSecond;
            for (int x = 0; x <= span; ++x) {
                const double first = x * perPixel - offset;
                if (first < 0) continue;
                float peak = 0;
                for (auto i = size_t(first); i < size_t(first + perPixel) + 1 && i < wave.peaks.size(); ++i)
                    peak = std::max(peak, wave.peaks[i]);
                const int h = int(peak * t.volume * (kLane / 2 - 2));
                if (i64(first) < i64(wave.peaks.size())) p.drawLine(left + x, mid - h, left + x, mid + h);
            }
        }
        p.setPen(QColor(230, 90, 90));
        const int head = left + win.frame * span / last;
        p.drawLine(head, 0, head, height());
    }
    void mousePressEvent(QMouseEvent* e) override {
        lane = int(e->position().y()) / kLane;
        if (e->button() != Qt::LeftButton || lane >= int(win.scene.audio.size())) return;
        win.stop();
        before = win.scene;
        pressX = e->position().x();
        dragging = true;
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!dragging) return;
        const int span = std::max(1, width() - TrackView::kLabel - 16);
        const int moved = qRound((e->position().x() - pressX) * std::max(1, win.scene.frames - 1) / span);
        win.scene.audio[lane].start = std::clamp(before.audio[lane].start + moved, 0, 100000);
        update();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || !dragging) return;
        dragging = false;
        if (win.scene.audio[lane].start != before.audio[lane].start) win.commit(before, "Move audio");
    }
    void contextMenuEvent(QContextMenuEvent* e) override {
        const int n = e->pos().y() / kLane;
        if (n >= int(win.scene.audio.size())) return;
        QMenu menu(this);
        auto* settings = menu.addAction("Start and volume…");
        auto* remove = menu.addAction("Remove track");
        const auto* chosen = menu.exec(e->globalPos());
        if (!chosen) return;
        win.stop();
        const auto old = win.scene;
        if (chosen == remove) win.scene.audio.erase(win.scene.audio.begin() + n);
        else if (chosen == settings) {
            auto t = old.audio[n];
            bool ok = false;
            t.start = QInputDialog::getInt(this, "Audio", "Starts at frame", t.start, 0, 100000, 1, &ok);
            if (!ok) return;
            const int percent = QInputDialog::getInt(this, "Audio", "Volume (%)", qRound(t.volume * 100), 0, 100, 5, &ok);
            if (!ok) return;
            t.volume = percent / 100.0;
            win.scene.audio[n] = t;
        }
        win.commit(old, chosen == remove ? "Remove audio" : "Audio settings");
    }
private:
    using i64 = long long;
    MainWindow& win;
    QHash<QString, aas::Waveform> waves;
    aas::Scene before;
    double pressX = 0;
    int lane = 0;
    bool dragging = false;
};
