#pragma once
#include "app/MainWindow.h"
#include <QMouseEvent>
#include <QWidget>

// Value-over-time graph of one property. Drag key points up/down and Bezier handles.
class CurveEditor : public QWidget {
public:
    explicit CurveEditor(MainWindow& w) : win(w) { setMinimumHeight(120); }
    aas::Prop prop = aas::X;
    struct Grip { int frame = -1, part = 0; };  // part: 0 key, 1 and 2 handles
    QPointF toScreen(double frame, double value) const {
        const auto [lo, hi] = dragging ? frozen : range();
        return {kPad + frame * (width() - 2 * kPad) / std::max(1, win.scene.frames - 1),
                height() - kPad - (value - lo) * (height() - 2 * kPad) / (hi - lo)};
    }
    QPointF handle(int frame, int part) const {  // screen position; segment must be Bezier
        const auto& t = shape()->tracks[prop];
        const auto a = t.find(frame), b = std::next(a);
        const auto& h = a->second.handles;
        const int i = part == 1 ? 0 : 2;
        return toScreen(a->first + h[i] * (b->first - a->first),
                        a->second.value + h[i + 1] * (b->second.value - a->second.value));
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(palette().text().color());
        const auto* s = shape();
        if (!s || s->tracks[prop].empty()) {
            p.drawText(rect(), Qt::AlignCenter, "Select a shape with keys for this property");
            return;
        }
        const auto [lo, hi] = dragging ? frozen : range();
        p.drawText(2, 12, QString::number(hi, 'g', 4));
        p.drawText(2, height() - 4, QString::number(lo, 'g', 4));
        QPolygonF line;
        for (int f = 0; f < win.scene.frames; ++f) line << toScreen(f, s->at(prop, f));
        p.drawPolyline(line);
        const auto& t = s->tracks[prop];
        for (auto it = t.begin(); it != t.end(); ++it) {
            const QPointF at = toScreen(it->first, it->second.value);
            const auto next = std::next(it);
            if (it->second.interp == aas::Interp::Bezier && next != t.end()) {
                p.setPen(QColor(120, 170, 240));
                p.setBrush(Qt::NoBrush);
                for (int part : {1, 2}) {
                    const QPointF h = handle(it->first, part);
                    p.drawLine(part == 1 ? at : toScreen(next->first, next->second.value), h);
                    p.drawEllipse(h, 4, 4);
                }
            }
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(240, 190, 80));
            p.drawEllipse(at, 5, 5);
        }
        p.setPen(QColor(230, 90, 90));
        p.drawLine(QPointF(toScreen(win.frame, lo).x(), 0), QPointF(toScreen(win.frame, lo).x(), height()));
    }
    void mousePressEvent(QMouseEvent* e) override {
        const auto* s = shape();
        if (e->button() != Qt::LeftButton || !s || !win.scene.editable(win.selected)) return;
        win.stop();
        grip = {};
        const auto near = [&](QPointF q) { return QLineF(q, e->position()).length() < 8; };
        const auto& t = s->tracks[prop];
        for (auto it = t.begin(); it != t.end(); ++it) {
            if (it->second.interp == aas::Interp::Bezier && std::next(it) != t.end())
                for (int part : {1, 2})
                    if (near(handle(it->first, part))) grip = {it->first, part};
            if (near(toScreen(it->first, it->second.value))) grip = {it->first, 0};
        }
        if (grip.frame < 0) return;
        frozen = range();  // keep the scale still while dragging
        before = win.scene;
        dragging = true;
        moved = false;
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        auto* s = shape();
        if (!dragging || !s) return;
        auto& t = s->tracks[prop];
        const auto a = t.find(grip.frame);
        if (a == t.end()) return;
        const auto [lo, hi] = frozen;
        const double value = lo + (height() - kPad - e->position().y()) * (hi - lo) / std::max(1, height() - 2 * kPad);
        if (grip.part == 0) {
            a->second.value = prop == aas::Opacity ? std::clamp(value, 0.0, 1.0)
                            : prop == aas::Scale ? std::max(value, 0.0) : value;
        } else {
            const auto b = std::next(a);
            if (b == t.end()) return;
            const double frame = (e->position().x() - kPad) * (win.scene.frames - 1) / std::max(1, width() - 2 * kPad);
            const int i = grip.part == 1 ? 0 : 2;
            a->second.handles[i] = std::clamp((frame - a->first) / (b->first - a->first), 0.0, 1.0);
            const double span = b->second.value - a->second.value;
            if (std::abs(span) > 1e-9)  // a flat segment has no vertical shape
                a->second.handles[i + 1] = std::clamp((value - a->second.value) / span, -2.0, 3.0);
        }
        moved = true;
        win.refresh();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || !dragging) return;
        dragging = false;
        if (moved) win.commit(before, "Edit curve");
        update();
    }
private:
    static constexpr int kPad = 16;
    aas::Shape* shape() const { return win.selected < 0 ? nullptr : &win.scene.shapes[win.selected]; }
    std::pair<double, double> range() const {
        double lo = 1e300, hi = -1e300;
        if (const auto* s = shape())
            for (const auto& [f, k] : s->tracks[prop]) { lo = std::min(lo, k.value); hi = std::max(hi, k.value); }
        if (lo > hi) return {0, 1};
        const double pad = hi - lo > 1e-9 ? (hi - lo) * 0.25 : (prop == aas::Scale || prop == aas::Opacity ? 0.5 : 50);
        return {lo - pad, hi + pad};
    }
    MainWindow& win;
    aas::Scene before;
    Grip grip;
    std::pair<double, double> frozen{0, 1};
    bool dragging = false, moved = false;
};
