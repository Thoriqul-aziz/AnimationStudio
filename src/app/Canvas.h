#pragma once
#include "app/MainWindow.h"
#include <QMouseEvent>
#include <QWidget>

class Canvas : public QWidget {
public:
    explicit Canvas(MainWindow& w) : win(w) { setMinimumSize(400, 225); }
    QTransform view() const {
        const auto& s = win.scene;
        const double k = zoom * std::min(double(width()) / s.width, double(height()) / s.height);
        QTransform t;
        t.translate(width() / 2.0 + pan.x(), height() / 2.0 + pan.y());
        t.scale(k, k);
        t.translate(-s.width / 2.0, -s.height / 2.0);
        return t;
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setTransform(view());
        const QRectF page(0, 0, win.scene.width, win.scene.height);
        p.fillRect(page, Qt::white);
        p.setClipRect(page);
        aas::paint(p, win.scene, win.frame);
        if (win.selected >= 0) {
            const auto& s = win.scene.shapes[win.selected];
            p.setOpacity(1);
            p.setPen(QPen(Qt::darkYellow, 0, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            if (s.group) p.drawRect(win.scene.bounds(win.selected, win.frame));
            else {
                p.setTransform(win.scene.world(win.selected, win.frame), true);
                p.drawRect(QRectF(QPointF(-s.size.width() / 2, -s.size.height() / 2), s.size));
            }
        }
    }
    void mousePressEvent(QMouseEvent* e) override {
        last = e->position();
        if (e->button() != Qt::LeftButton) return;
        win.stop();
        before = win.scene;
        start = view().inverted().map(e->position());
        dragging = true;
        auto& shapes = win.scene.shapes;
        if (win.tool == MainWindow::Select) {
            win.selected = -1;
            for (int i = int(shapes.size()) - 1; i >= 0 && win.selected < 0; --i) {
                const auto& s = shapes[i];
                const QPointF local = win.scene.world(i, win.frame).inverted().map(start);
                if (!s.group && std::abs(local.x()) <= s.size.width() / 2 && std::abs(local.y()) <= s.size.height() / 2)
                    win.selected = i;
            }
            // A click picks the outermost group; Alt-click picks the shape itself.
            if (win.selected >= 0 && !(e->modifiers() & Qt::AltModifier))
                for (int up; (up = win.scene.parentIndex(win.selected)) >= 0;) win.selected = up;
            if (win.selected >= 0)
                origin = {shapes[win.selected].at(aas::X, win.frame), shapes[win.selected].at(aas::Y, win.frame)};
        } else {
            aas::Shape s;
            s.ellipse = win.tool == MainWindow::Ellipse;
            s.name = QString(win.tool == MainWindow::Pencil ? "Stroke %1" : s.ellipse ? "Ellipse %1" : "Rectangle %1").arg(shapes.size() + 1);
            s.size = {0, 0};
            raw = QPolygonF{start};
            shapes.push_back(s);
            win.selected = int(shapes.size()) - 1;
        }
        win.refresh();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons() & Qt::MiddleButton) { pan += e->position() - last; last = e->position(); update(); }
        if (!dragging || win.selected < 0) return;
        const QPointF now = view().inverted().map(e->position());
        auto& s = win.scene.shapes[win.selected];
        const int up = win.scene.parentIndex(win.selected);
        const QTransform inv = up < 0 ? QTransform() : win.scene.world(up, win.frame).inverted();
        QPointF centre = origin + inv.map(now) - inv.map(start);
        if (win.tool == MainWindow::Pencil) {
            raw << now;
            const QRectF r = raw.boundingRect();
            centre = r.center();
            s.size = r.size().expandedTo({6, 6});  // keeps flat lines selectable
            s.stroke = raw.translated(-centre);
        } else if (win.tool != MainWindow::Select) {
            const QRectF r = QRectF(start, now).normalized();
            s.size = r.size();
            centre = r.center();
        }
        s.tracks[aas::X][win.frame] = win.key(centre.x());
        s.tracks[aas::Y][win.frame] = win.key(centre.y());
        moved = true;
        win.refresh();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || !dragging) return;
        dragging = false;
        if (moved) win.commit(before, win.tool == MainWindow::Select ? "Move" : "Draw");
        else if (win.tool != MainWindow::Select) { win.scene = before; win.selected = -1; win.refresh(); }
        moved = false;
    }
    void wheelEvent(QWheelEvent* e) override {
        zoom = std::clamp(zoom * (e->angleDelta().y() > 0 ? 1.15 : 1 / 1.15), 0.1, 16.0);
        update();
    }
private:
    MainWindow& win;
    aas::Scene before;
    QPolygonF raw;
    QPointF start, origin, last, pan;
    double zoom = 1;
    bool dragging = false, moved = false;
};
