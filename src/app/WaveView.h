#pragma once
#include "app/TrackView.h"
#include "core/Wav.h"
#include <QHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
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
            constexpr double rate = aas::Waveform::kPeaksPerSecond;
            const double offset = double(t.start) / win.scene.fps * rate;
            const double total = t.length(wave.seconds);
            for (int x = 0; x <= span; ++x) {
                const double at = (x * perPixel - offset) / rate;  // seconds into the clip
                if (at < 0 || at >= total) continue;
                const double first = (at + t.trimIn) * rate;
                float peak = 0;
                for (auto i = size_t(first); i < size_t(first + perPixel) + 1 && i < wave.peaks.size(); ++i)
                    peak = std::max(peak, wave.peaks[i]);
                const int h = int(peak * t.gain(at, total) * (kLane / 2 - 2));
                p.drawLine(left + x, mid - h, left + x, mid + h);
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
        auto* settings = menu.addAction("Settings…");
        auto* remove = menu.addAction("Remove track");
        const auto* chosen = menu.exec(e->globalPos());
        if (!chosen) return;
        win.stop();
        const auto old = win.scene;
        if (chosen == remove) win.scene.audio.erase(win.scene.audio.begin() + n);
        else if (chosen == settings) {
            auto t = old.audio[n];
            QDialog dialog(this);
            dialog.setWindowTitle("Audio track");
            auto* form = new QFormLayout(&dialog);
            const auto field = [&](const char* label, double value, double max) {
                auto* box = new QDoubleSpinBox;
                box->setRange(0, max);
                box->setValue(value);
                form->addRow(label, box);
                return box;
            };
            auto* start = field("Starts at frame", t.start, 100000);
            start->setDecimals(0);
            auto* volume = field("Volume (%)", t.volume * 100, 100);
            auto* in = field("Trim: play from (s)", t.trimIn, 100000);
            auto* out = field("Trim: play until (s, 0 = end)", t.trimOut, 100000);
            auto* fadeIn = field("Fade in (s)", t.fadeIn, 600);
            auto* fadeOut = field("Fade out (s)", t.fadeOut, 600);
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            form->addRow(buttons);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (!dialog.exec()) return;
            t.start = int(start->value());
            t.volume = volume->value() / 100;
            t.trimIn = in->value();
            t.trimOut = out->value();
            t.fadeIn = fadeIn->value();
            t.fadeOut = fadeOut->value();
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
