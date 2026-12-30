#pragma once
#include "app/MainWindow.h"
#include <QMouseEvent>
#include <QInputDialog>
#include <QWidget>
#include <QtMath>
#include <cmath>

class Canvas : public QWidget {
public:
    explicit Canvas(MainWindow& w) : win(w) { setMinimumSize(400, 225); setFocusPolicy(Qt::StrongFocus); }
    void clearCache() { cache.clear(); }
    int cachedFrames() const { return int(cache.size()); }
    void cancelPen() { draft = {}; penDown = false; update(); }
    void finishPen(bool closed) {
        if (draft.nodes.size() < 2) return cancelPen();
        aas::Shape s = draft;
        cancelPen();
        s.closed = closed && s.nodes.size() > 2;
        const QPointF centre = s.path().boundingRect().center();
        for (auto& n : s.nodes) n.p -= centre;
        s.name = QString("Path %1").arg(win.scene.shapes.size() + 1);
        s.tracks[aas::X][win.frame] = win.key(centre.x());
        s.tracks[aas::Y][win.frame] = win.key(centre.y());
        const auto old = win.scene;
        win.scene.shapes.push_back(s);
        win.selected = int(win.scene.shapes.size()) - 1;
        win.commit(old, "Pen path");
    }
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
        const QTransform toScreen = p.transform();
        const QRectF page(0, 0, win.scene.width, win.scene.height);
        const bool camera = win.throughCamera;
        const bool reuse = win.playing() && (camera || win.scene.camera(win.frame).isIdentity());
        if (reuse) {
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(QRect(0, 0, win.scene.width, win.scene.height), rendered(camera));
            return;
        }
        if (win.throughCamera) {  // exactly what will be rendered
            p.fillRect(page, Qt::white);
            p.setClipRect(page);
            p.setTransform(win.scene.camera(win.frame), true);
            aas::paint(p, win.scene, win.frame);
            return;
        }
        const QRectF shot = win.scene.camera(win.frame).inverted().mapRect(page);
        QPainterPath paper;
        paper.setFillRule(Qt::WindingFill);
        paper.addRect(page);
        paper.addRect(shot);
        p.fillPath(paper, Qt::white);
        p.setClipPath(paper);
        if (win.onion && !win.playing()) drawOnionSkin(p);
        aas::paint(p, win.scene, win.frame);
        drawGuides(p, page);
        if (win.selected >= 0) {
            const auto& s = win.scene.shapes[win.selected];
            p.setOpacity(1);
            p.setPen(QPen(Qt::darkYellow, 0, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            if (s.group) p.drawRect(win.scene.bounds(win.selected, win.frame));
            else if (win.scene.skinned(win.selected)) p.drawPath(win.scene.canvasPath(win.selected, win.frame));
            else if (!s.bone) {
                p.setTransform(win.scene.world(win.selected, win.frame), true);
                p.drawRect(s.localRect());
                if (win.tool == MainWindow::Select) drawNodes(p);
            }
        }
        for (int i = 0; i < int(win.scene.shapes.size()); ++i) {
            if (!win.scene.shapes[i].bone || !win.scene.visible(i)) continue;
            p.setTransform(toScreen);
            p.setClipping(false);
            const auto [a, b] = ends(i);
            const QColor c = i == win.selected ? QColor(230, 90, 40) : QColor(110, 80, 190);
            p.setPen(QPen(c, 3 / view().m11()));
            p.drawLine(a, b);
            p.setBrush(c);
            p.drawEllipse(a, 5 / view().m11(), 5 / view().m11());
            p.drawEllipse(b, 3 / view().m11(), 3 / view().m11());
        }
        if (shot != page || win.tool == MainWindow::Camera) {
            p.setTransform(toScreen);
            p.setClipping(false);
            p.setOpacity(1);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(0, 150, 220), 0, Qt::DashLine));
            p.drawRect(shot);
        }
        if (!draft.nodes.empty()) {
            p.setTransform(toScreen);
            p.setClipping(false);
            p.strokePath(draft.path(), QPen(Qt::darkBlue, 0));
            p.setBrush(Qt::darkBlue);
            for (const auto& n : draft.nodes) p.drawEllipse(n.p, 4, 4);
        }
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) finishPen(false);
        else if (e->key() == Qt::Key_Escape) cancelPen();
        else QWidget::keyPressEvent(e);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        if (win.tool == MainWindow::Pen) return finishPen(false);
        if (win.tool == MainWindow::Select && win.selected >= 0 && win.scene.editable(win.selected) && !win.scene.shapes[win.selected].text.isEmpty()) {
            auto edited = win.scene.shapes[win.selected];
            if (!win.askText(edited)) return;
            const auto old = win.scene;
            win.scene.shapes[win.selected] = edited;
            dragging = false;
            return win.commit(old, "Edit text");
        }
        if (win.tool != MainWindow::Select || !path()) return;
        const auto old = win.scene;
        auto& s = *path();
        const auto [node, part] = hit(e->position());
        if (node >= 0 && part == 0) {
            if (s.nodes.size() <= 2) return;
            s.nodes.erase(s.nodes.begin() + node);
        } else if (!s.insertNode(toLocal(e->position()), 8 / view().m11())) return;
        dragging = false;
        win.commit(old, "Edit points");
    }
    void mousePressEvent(QMouseEvent* e) override {
        last = e->position();
        if (e->button() != Qt::LeftButton || win.throughCamera) return;
        win.stop();
        before = win.scene;
        start = view().inverted().map(e->position());
        if (win.tool == MainWindow::Camera) {
            origin = win.scene.cameraPan(win.frame);
            dragging = true;
            return;
        }
        if (win.tool == MainWindow::Select && grabGuide(e->position())) return;
        if (win.tool == MainWindow::Fill) return win.fill(shapeAt(start));
        if (win.tool == MainWindow::Eraser) {
            int target = win.selected >= 0 ? win.selected : shapeAt(start);
            if (target < 0 || !win.scene.editable(target) || win.scene.skinned(target)) return;
            const auto& s = win.scene.shapes[target];
            if (s.group || s.bone) return;
            win.selected = target;
            const QTransform world = win.scene.world(target, win.frame);
            const double scale = std::sqrt(std::abs(world.determinant()));
            if (scale <= 0) return;
            const QPointF local = world.inverted().map(start);
            win.scene.shapes[target].erased.push_back({win.eraserSize / 2.0 / scale, {local, local + QPointF(0.01, 0)}});
            dragging = true;
            boneMode = 0;
            editNode = -1;
            return win.refresh();
        }
        if (snapsTool()) start = snap(start);
        if (win.tool == MainWindow::Pen) {
            if (draft.nodes.size() > 2
                && QLineF(view().map(draft.nodes[0].p), e->position()).length() < 8) return finishPen(true);
            draft.nodes.push_back({start, {}, {}});
            penDown = true;
            return update();
        }
        boneMode = 0;
        if (win.tool == MainWindow::Bone) {
            before = win.scene;
            aas::Shape s;
            s.bone = true;
            int next = 1;
            for (const auto& other : win.scene.shapes) next = std::max(next, other.id + 1);
            s.id = next;
            s.name = QString("Bone %1").arg(next);
            QPointF joint = start;
            int up = win.selected;
            // Starting on the selected bone's tip makes a child bone.
            if (up >= 0 && win.scene.shapes[up].bone && QLineF(view().map(ends(up).second), e->position()).length() < 10) {
                joint = ends(up).second;
                s.parent = win.scene.shapes[up].id;
                s.pivot = win.scene.world(up, win.frame).inverted().map(joint);
            } else s.pivot = joint;
            start = joint;
            win.scene.shapes.push_back(s);
            win.selected = int(win.scene.shapes.size()) - 1;
            dragging = true;
            boneMode = 3;
            return win.refresh();
        }
        if (win.tool == MainWindow::Select) {
            for (int i = int(win.scene.shapes.size()) - 1; i >= 0 && !boneMode; --i) {
                if (!win.scene.shapes[i].bone || !win.scene.editable(i)) continue;
                const auto [a, b] = ends(i);
                const QLineF line(view().map(a), view().map(b));
                const QPointF v = line.p2() - line.p1(), w = e->position() - line.p1();
                const double t = std::clamp(QPointF::dotProduct(v, w) / std::max(1.0, QPointF::dotProduct(v, v)), 0.0, 1.0);
                if (QLineF(line.pointAt(t), e->position()).length() > 8) continue;
                const int up = win.scene.parentIndex(i);
                boneMode = t > 0.85 && up >= 0 && win.scene.shapes[up].bone ? 2 : 1;  // tip: IK
                win.selected = i;
            }
            if (boneMode) { dragging = true; return win.refresh(); }
        }
        if (win.tool == MainWindow::Text) {
            aas::Shape chosen;
            chosen.font = win.font().family();
            if (win.askText(chosen)) win.addText(chosen.text, start, chosen.font, chosen.textSize);
            return;
        }
        dragging = true;
        std::tie(editNode, editPart) = win.tool == MainWindow::Select ? hit(e->position()) : std::pair(-1, 0);
        if (editNode >= 0) return;
        auto& shapes = win.scene.shapes;
        if (win.tool == MainWindow::Select) {
            win.selected = -1;
            for (int i = int(shapes.size()) - 1; i >= 0 && win.selected < 0; --i) {
                const auto& s = shapes[i];
                const QPointF local = win.scene.world(i, win.frame).inverted().map(start);
                const bool inside = win.scene.skinned(i)
                    ? win.scene.bounds(i, win.frame).contains(start) : s.localRect().contains(local);
                if (!s.group && !s.bone && inside && win.scene.editable(i))
                    win.selected = i;
            }
            // A click picks the outermost group; Alt-click picks the shape itself.
            if (win.selected >= 0 && !(e->modifiers() & Qt::AltModifier))
                for (int up; (up = win.scene.parentIndex(win.selected)) >= 0 && win.scene.shapes[up].group;) win.selected = up;
            if (win.selected >= 0)
                origin = {shapes[win.selected].base(aas::X, win.frame), shapes[win.selected].base(aas::Y, win.frame)};
        } else {
            aas::Shape s;
            s.ellipse = win.tool == MainWindow::Ellipse;
            s.name = QString(win.tool == MainWindow::Polygon ? "Polygon %1" : win.tool == MainWindow::Star ? "Star %1"
                : win.tool == MainWindow::Pencil ? "Stroke %1" : s.ellipse ? "Ellipse %1" : "Rectangle %1").arg(shapes.size() + 1);
            s.size = {0, 0};
            raw = QPolygonF{start};
            shapes.push_back(s);
            win.selected = int(shapes.size()) - 1;
        }
        win.refresh();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons() & Qt::MiddleButton) { pan += e->position() - last; last = e->position(); update(); }
        if (penDown) {
            auto& n = draft.nodes.back();
            n.out = view().inverted().map(e->position()) - n.p;
            n.in = -n.out;
            return update();
        }
        if (dragging && win.tool == MainWindow::Camera) {
            win.setCamera(origin + view().inverted().map(e->position()) - start, win.scene.cameraZoom(win.frame));
            moved = true;
            return;
        }
        if (guide >= 0) {
            auto& guides = guideVertical ? win.scene.verticalGuides : win.scene.horizontalGuides;
            const QPointF at = view().inverted().map(e->position());
            guides[guide] = std::round(guideVertical ? at.x() : at.y());
            return update();
        }
        if (dragging && win.tool == MainWindow::Eraser && win.selected >= 0) {
            auto& s = win.scene.shapes[win.selected];
            if (s.erased.empty()) return;
            s.erased.back().points << toLocal(e->position());
            moved = true;
            return win.refresh();
        }
        if (!dragging || win.selected < 0) return;
        if (editNode >= 0 && path()) {
            auto& n = path()->nodes[editNode];
            const QPointF local = toLocal(e->position());
            if (editPart == 0) n.p = local;
            else {
                (editPart == 1 ? n.in : n.out) = local - n.p;
                // Handles stay mirrored unless Alt is held.
                if (!(e->modifiers() & Qt::AltModifier))
                    (editPart == 1 ? n.out : n.in) = n.p - local;
            }
            moved = true;
            return win.refresh();
        }
        QPointF now = view().inverted().map(e->position());
        if (snapsTool()) now = snap(now);
        auto& s = win.scene.shapes[win.selected];
        if (boneMode) {
            const int up = win.scene.parentIndex(win.selected);
            const QTransform inv = up < 0 ? QTransform() : win.scene.world(up, win.frame).inverted();
            if (boneMode == 3) s.tip = inv.map(now) - s.pivot;
            else if (boneMode == 2) {
                const auto [r1, r2] = win.scene.ik(win.selected, now, win.frame);
                auto& upper = win.scene.shapes[up];
                const auto extra = [&](const aas::Shape& bone) {  // what a converter adds
                    return bone.at(aas::Rotation, win.frame) - bone.base(aas::Rotation, win.frame);
                };
                const double k1 = r1 - extra(upper), k2 = r2 - extra(s);
                upper.tracks[aas::Rotation][win.frame] = win.key(k1);
                s.tracks[aas::Rotation][win.frame] = win.key(k2);
            } else {
                const QPointF v = inv.map(now) - s.pivot - QPointF(s.at(aas::X, win.frame), s.at(aas::Y, win.frame));
                const double deg = (std::atan2(v.y(), v.x()) - std::atan2(s.tip.y(), s.tip.x())) * 180 / M_PI;
                const double previous = s.at(aas::Rotation, win.frame);
                const double extra = previous - s.base(aas::Rotation, win.frame);
                s.tracks[aas::Rotation][win.frame] = win.key(s.limit(deg + 360 * std::round((previous - deg) / 360)) - extra);
            }
            moved = true;
            return win.refresh();
        }
        const int up = win.scene.parentIndex(win.selected);
        const QTransform inv = up < 0 ? QTransform() : win.scene.world(up, win.frame).inverted();
        QPointF centre = origin + inv.map(now) - inv.map(start);
        if (win.tool == MainWindow::Select && up < 0) centre = snap(centre);
        if (win.tool == MainWindow::Polygon || win.tool == MainWindow::Star) {
            const double radius = QLineF(start, now).length();
            const bool star = win.tool == MainWindow::Star;
            s.nodes = aas::regularNodes(star ? win.starPoints : win.polygonSides, radius, star ? 0.45 : 1);
            s.closed = true;
            s.size = {2 * radius, 2 * radius};
            centre = start;
        } else if (win.tool == MainWindow::Pencil) {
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
        penDown = false;
        if (guide >= 0 && e->button() == Qt::LeftButton) {  // dragged off the page: removed
            auto& guides = guideVertical ? win.scene.verticalGuides : win.scene.horizontalGuides;
            const double limit = guideVertical ? win.scene.width : win.scene.height;
            if (guides[guide] < 0 || guides[guide] > limit) guides.erase(guides.begin() + guide);
            guide = -1;
            return win.commit(before, "Move guide");
        }
        if (dragging && win.tool == MainWindow::Eraser && e->button() == Qt::LeftButton) {
            dragging = moved = false;
            return win.commit(before, "Erase");
        }
        if (e->button() != Qt::LeftButton || !dragging) return;
        dragging = false;
        if (win.tool == MainWindow::Camera) {
            if (moved) win.commit(before, "Move camera");
            moved = false;
            return;
        }
        if (moved) win.commit(before, win.tool == MainWindow::Select ? "Move" : "Draw");
        else if (win.tool != MainWindow::Select) { win.scene = before; win.selected = -1; win.refresh(); }
        moved = false;
    }
    void wheelEvent(QWheelEvent* e) override {
        if (win.tool == MainWindow::Camera && e->angleDelta().y() != 0) {  // zoom the camera, not the view
            win.stop();
            const auto old = win.scene;
            const double factor = e->angleDelta().y() > 0 ? 1.1 : 1 / 1.1;
            win.setCamera(win.scene.cameraPan(win.frame),
                          std::clamp(win.scene.cameraZoom(win.frame) * factor, 0.05, 20.0));
            win.commit(old, "Zoom camera");
            return;
        }
        zoom = std::clamp(zoom * (e->angleDelta().y() > 0 ? 1.15 : 1 / 1.15), 0.1, 16.0);
        update();
    }
private:
    int shapeAt(QPointF at) const {  // topmost editable shape, or -1
        for (int i = int(win.scene.shapes.size()) - 1; i >= 0; --i) {
            const auto& s = win.scene.shapes[i];
            if (s.group || s.bone || !win.scene.editable(i)) continue;
            const bool inside = win.scene.skinned(i) ? win.scene.bounds(i, win.frame).contains(at)
                : s.localRect().contains(win.scene.world(i, win.frame).inverted().map(at));
            if (inside) return i;
        }
        return -1;
    }
    bool snapsTool() const {
        using W = MainWindow;
        return win.tool == W::Rectangle || win.tool == W::Ellipse || win.tool == W::Polygon
            || win.tool == W::Star || win.tool == W::Pen || win.tool == W::Bone;
    }
    // Guides win over the grid; both only when snapping is on.
    QPointF snap(QPointF at) const {
        if (!win.snapping) return at;
        const double reach = 8 / view().m11();
        const auto axis = [&](double v, const std::vector<double>& guides) {
            for (double g : guides) if (std::abs(g - v) <= reach) return g;
            return std::round(v / win.gridSpacing) * win.gridSpacing;
        };
        return {axis(at.x(), win.scene.verticalGuides), axis(at.y(), win.scene.horizontalGuides)};
    }
    bool grabGuide(QPointF screen) {
        for (const bool vertical : {true, false}) {
            const auto& guides = vertical ? win.scene.verticalGuides : win.scene.horizontalGuides;
            for (int i = 0; i < int(guides.size()); ++i) {
                const QPointF at = view().map(QPointF(guides[i], guides[i]));
                if (std::abs(vertical ? at.x() - screen.x() : at.y() - screen.y()) > 4) continue;
                guide = i;
                guideVertical = vertical;
                return true;
            }
        }
        return false;
    }
    void drawGuides(QPainter& p, const QRectF& page) const {
        if (win.playing()) return;
        if (win.showGrid && win.gridSpacing * view().m11() >= 4) {
            p.setPen(QPen(QColor(120, 120, 140, 70), 0));
            for (int x = win.gridSpacing; x < page.width(); x += win.gridSpacing) p.drawLine(QLineF(x, 0, x, page.height()));
            for (int y = win.gridSpacing; y < page.height(); y += win.gridSpacing) p.drawLine(QLineF(0, y, page.width(), y));
        }
        p.setPen(QPen(QColor(0, 180, 200), 0));
        for (double x : win.scene.verticalGuides) p.drawLine(QLineF(x, 0, x, page.height()));
        for (double y : win.scene.horizontalGuides) p.drawLine(QLineF(0, y, page.width(), y));
    }
    int guide = -1;
    bool guideVertical = false;
    // Frames are kept up to about 512 MB; beyond that they are rendered each time.
    QImage rendered(bool camera) {
        if (camera != cacheCamera) { cache.clear(); cacheCamera = camera; }
        if (const auto found = cache.find(win.frame); found != cache.end()) return found->second;
        const int d = win.previewDivisor;
        QImage image(std::max(1, win.scene.width / d), std::max(1, win.scene.height / d),
                     QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter p(&image);
        p.scale(double(image.width()) / win.scene.width, double(image.height()) / win.scene.height);
        if (camera) p.setTransform(win.scene.camera(win.frame), true);
        aas::paint(p, win.scene, win.frame);
        p.end();
        if ((cache.size() + 1) * image.sizeInBytes() <= 512 * 1024 * 1024) cache.emplace(win.frame, image);
        return image;
    }
    std::map<int, QImage> cache;
    bool cacheCamera = false;
    // Earlier frames in red and later ones in green, fainter the further away.
    void drawOnionSkin(QPainter& p) const {
        for (int step = win.onionFrames; step >= 1; --step)
            for (const int side : {-1, 1}) {
                const int f = win.frame + side * step;
                if (f < 0 || f >= win.scene.frames) continue;
                QImage layer(win.scene.width, win.scene.height, QImage::Format_ARGB32_Premultiplied);
                layer.fill(Qt::transparent);
                QPainter lp(&layer);
                aas::paint(lp, win.scene, f);
                lp.resetTransform();
                lp.setClipping(false);
                lp.setOpacity(1);
                lp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                lp.fillRect(layer.rect(), side < 0 ? QColor(220, 60, 60) : QColor(40, 160, 80));
                lp.end();
                p.setOpacity(0.35 / step);
                p.drawImage(0, 0, layer);
                p.setOpacity(1);
            }
    }
    std::pair<QPointF, QPointF> ends(int i) const {  // canvas coordinates
        const auto& s = win.scene.shapes[i];
        const QTransform t = win.scene.world(i, win.frame);
        return {t.map(s.pivot), t.map(s.pivot + s.tip)};
    }
    int boneMode = 0;  // 1 rotate, 2 IK, 3 create
    aas::Shape* path() const {
        if (win.selected < 0 || !win.scene.editable(win.selected) || win.scene.shapes[win.selected].nodes.empty()
            || win.scene.skinned(win.selected)) return nullptr;  // unbind to edit points
        return &win.scene.shapes[win.selected];
    }
    QPointF toLocal(QPointF screen) const {
        return (win.scene.world(win.selected, win.frame) * view()).inverted().map(screen);
    }
    std::pair<int, int> hit(QPointF screen) const {  // node index, part: 0 point, 1 in, 2 out
        if (const auto* s = path()) {
            const QTransform t = win.scene.world(win.selected, win.frame) * view();
            const auto near = [&](QPointF q) { return QLineF(t.map(q), screen).length() < 7; };
            for (int i = 0; i < int(s->nodes.size()); ++i) {
                const auto& n = s->nodes[i];
                if (!n.in.isNull() && near(n.p + n.in)) return {i, 1};
                if (!n.out.isNull() && near(n.p + n.out)) return {i, 2};
                if (near(n.p)) return {i, 0};
            }
        }
        return {-1, 0};
    }
    void drawNodes(QPainter& p) const {
        const auto* s = path();
        if (!s) return;
        const double r = 4 / (view().m11() * std::max(0.01, s->at(aas::Scale, win.frame)));
        p.setPen(QPen(Qt::darkBlue, 0));
        for (const auto& n : s->nodes) {
            p.drawLine(n.p + n.in, n.p + n.out);
            p.setBrush(Qt::white);
            p.drawEllipse(n.p + n.in, r * 0.7, r * 0.7);
            p.drawEllipse(n.p + n.out, r * 0.7, r * 0.7);
            p.setBrush(Qt::darkBlue);
            p.drawRect(QRectF(n.p - QPointF(r, r), QSizeF(2 * r, 2 * r)));
        }
    }
    aas::Shape draft;
    bool penDown = false;
    int editNode = -1, editPart = 0;
    MainWindow& win;
    aas::Scene before;
    QPolygonF raw;
    QPointF start, origin, last, pan;
    double zoom = 1;
    bool dragging = false, moved = false;
};
