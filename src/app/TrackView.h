#pragma once
#include "app/MainWindow.h"
#include <QMouseEvent>
#include <QWidget>

// One row per shape (topmost first). Click to seek and select, drag a key to retime it.
class TrackView : public QWidget {
public:
    static constexpr int kLabel = 120, kRow = 20;
    explicit TrackView(MainWindow& w) : win(w) {}
    int xOf(int frame) const {
        return kLabel + 8 + frame * (width() - kLabel - 16) / std::max(1, win.scene.frames - 1);
    }
    int frameAt(double x) const {
        const double f = (x - kLabel - 8) * (win.scene.frames - 1) / std::max(1, width() - kLabel - 16);
        return std::clamp(qRound(f), 0, win.scene.frames - 1);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int n = int(win.scene.shapes.size());
        for (int row = 0; row < n; ++row) {
            const int i = n - 1 - row, y = row * kRow;
            const auto& s = win.scene.shapes[i];
            if (i == win.selected) {
                QColor mark = palette().highlight().color();
                mark.setAlpha(90);  // readable in both themes
                p.fillRect(0, y, width(), kRow, mark);
            }
            p.setPen(palette().text().color());
            p.drawText(QRect(6, y, kLabel - 6, kRow), Qt::AlignVCenter, s.name);
            for (int f : s.keyFrames()) {
                const int at = i == dragShape && f == from ? to : f;
                if (at >= win.scene.frames) continue;
                const QPointF c(xOf(at), y + kRow / 2.0);
                p.setBrush(QColor(240, 190, 80));
                p.setPen(Qt::NoPen);
                p.drawPolygon(QPolygonF{c + QPointF(0, -5), c + QPointF(5, 0), c + QPointF(0, 5), c + QPointF(-5, 0)});
            }
        }
        if (const auto keys = win.scene.cameraKeys(); !keys.empty()) {
            p.setPen(palette().text().color());
            p.drawText(QRect(6, n * kRow, kLabel - 6, kRow), Qt::AlignVCenter, "Camera");
            for (int f : keys) {
                const int at = dragShape == kCamera && f == from ? to : f;
                if (at >= win.scene.frames) continue;
                const QPointF c(xOf(at), n * kRow + kRow / 2.0);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 150, 220));
                p.drawPolygon(QPolygonF{c + QPointF(0, -5), c + QPointF(5, 0), c + QPointF(0, 5), c + QPointF(-5, 0)});
            }
        }
        p.setPen(QColor(230, 90, 90));
        p.drawLine(xOf(win.frame), 0, xOf(win.frame), height());
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        win.stop();
        const int n = int(win.scene.shapes.size()), row = int(e->position().y()) / kRow;
        dragShape = -1;
        if (row < n) {
            win.selected = n - 1 - row;
            for (int f : win.scene.editable(win.selected) ? win.scene.shapes[win.selected].keyFrames() : std::set<int>{})
                if (f < win.scene.frames && std::abs(xOf(f) - e->position().x()) <= 6) {
                    dragShape = win.selected;
                    from = to = f;
                }
        }
        if (row == n)
            for (int f : win.scene.cameraKeys())
                if (f < win.scene.frames && std::abs(xOf(f) - e->position().x()) <= 6) {
                    dragShape = kCamera;
                    from = to = f;
                }
        if (e->position().x() >= kLabel) win.frame = dragShape != -1 ? from : frameAt(e->position().x());
        win.refresh();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!(e->buttons() & Qt::LeftButton)) return;
        if (dragShape != -1) { to = frameAt(e->position().x()); update(); }
        else if (e->position().x() >= kLabel) { win.frame = frameAt(e->position().x()); win.refresh(); }
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || dragShape == -1) return;
        if (dragShape == kCamera) {
            dragShape = -1;
            const auto before = win.scene;
            if (win.scene.moveCameraKeys(from, to)) {
                win.frame = to;
                win.commit(before, "Move camera keys");
            }
            return update();
        }
        const int shape = dragShape;
        dragShape = -1;
        if (shape < int(win.scene.shapes.size())) {
            const auto before = win.scene;
            if (win.scene.shapes[shape].moveKeys(from, to)) {
                win.frame = to;
                win.commit(before, "Move keys");
            }
        }
        update();
    }
private:
    static constexpr int kCamera = -2;
    MainWindow& win;
    int dragShape = -1, from = 0, to = 0;
};
