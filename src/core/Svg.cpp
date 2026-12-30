#include "core/Svg.h"
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace aas {
namespace {
struct Style { QString fill = "black", stroke = "none"; double opacity = 1; QTransform matrix; };
struct Sub { std::vector<Node> nodes; bool closed = false; };

std::vector<double> numbers(const QString& text) {
    static const QRegularExpression re(R"([-+]?(\d*\.\d+|\d+\.?)([eE][-+]?\d+)?)");
    std::vector<double> out;
    for (auto it = re.globalMatch(text); it.hasNext();) out.push_back(it.next().captured().toDouble());
    return out;
}

QTransform parseTransform(const QString& text) {
    static const QRegularExpression re(R"((\w+)\s*\(([^)]*)\))");
    QTransform total;
    for (auto it = re.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const auto name = m.captured(1);
        const auto v = numbers(m.captured(2));
        const auto at = [&](size_t i, double d) { return i < v.size() ? v[i] : d; };
        QTransform t;
        if (name == "translate") t.translate(at(0, 0), at(1, 0));
        else if (name == "scale") t.scale(at(0, 1), at(1, at(0, 1)));
        else if (name == "rotate") {
            t.translate(at(1, 0), at(2, 0));
            t.rotate(at(0, 0));
            t.translate(-at(1, 0), -at(2, 0));
        } else if (name == "matrix" && v.size() == 6) t = QTransform(v[0], v[1], v[2], v[3], v[4], v[5]);
        total = t * total;  // the rightmost operation applies first
    }
    return total;
}

// Absolute and relative M L H V C S Q T Z. Stops at anything else.
std::vector<Sub> parsePath(const QString& d, QStringList& warnings) {
    static const QRegularExpression re(R"([A-Za-z]|[-+]?(\d*\.\d+|\d+\.?)([eE][-+]?\d+)?)");
    QStringList tokens;
    for (auto it = re.globalMatch(d); it.hasNext();) tokens << it.next().captured();
    std::vector<Sub> subs;
    QPointF pos, start, lastC, lastQ;
    QChar cmd, previous;
    int i = 0;
    const auto begin = [&] { if (subs.empty() || subs.back().closed) subs.push_back({{{pos, {}, {}}}, false}); };
    const auto curve = [&](QPointF c1, QPointF c2, QPointF end) {
        begin();
        subs.back().nodes.back().out = c1 - pos;
        subs.back().nodes.push_back({end, c2 - end, {}});
        pos = end;
    };
    while (i < tokens.size()) {
        if (tokens[i][0].isLetter()) cmd = tokens[i++][0];
        const QChar up = cmd.toUpper();
        const int need = up == 'Z' ? 0 : up == 'H' || up == 'V' ? 1 : up == 'C' ? 6
            : up == 'S' || up == 'Q' ? 4 : up == 'M' || up == 'L' || up == 'T' ? 2 : -1;
        if (need < 0 || i + need > tokens.size()) {
            warnings << "Unsupported or damaged path data (for example arcs) was cut off";
            break;
        }
        double v[6]{};
        for (int k = 0; k < need; ++k) v[k] = tokens[i++].toDouble();
        const QPointF base = cmd.isLower() ? pos : QPointF();
        const auto pt = [&](int k) { return base + QPointF(v[k], v[k + 1]); };
        if (up == 'M') {
            pos = start = pt(0);
            subs.push_back({{{pos, {}, {}}}, false});
            cmd = cmd.isLower() ? 'l' : 'L';
        } else if (up == 'Z') {
            if (!subs.empty()) subs.back().closed = true;
            pos = start;
            if (i < tokens.size() && !tokens[i][0].isLetter()) break;
        } else if (up == 'L') curve(pos, pt(0), pt(0));
        else if (up == 'H') { const QPointF e(base.x() + v[0], pos.y()); curve(pos, e, e); }
        else if (up == 'V') { const QPointF e(pos.x(), base.y() + v[0]); curve(pos, e, e); }
        else if (up == 'C') { lastC = pt(2); curve(pt(0), lastC, pt(4)); }
        else if (up == 'S') {
            const QPointF c1 = previous == 'C' || previous == 'S' ? 2 * pos - lastC : pos;
            lastC = pt(0);
            curve(c1, lastC, pt(2));
        } else {  // quadratic, raised to cubic
            lastQ = up == 'Q' ? pt(0) : previous == 'Q' || previous == 'T' ? 2 * pos - lastQ : pos;
            const QPointF end = up == 'Q' ? pt(2) : pt(0);
            curve(pos + (lastQ - pos) * 2 / 3, end + (lastQ - end) * 2 / 3, end);
        }
        previous = up;
    }
    return subs;
}

QColor parseColor(const QString& text, QStringList& warnings) {
    if (text.startsWith("rgb") && !text.contains('%')) {
        const auto v = numbers(text);
        if (v.size() >= 3) return QColor(int(v[0]), int(v[1]), int(v[2]));
    }
    const QColor c(text);
    if (c.isValid()) return c;
    warnings << "Gradients, patterns and unknown colors became grey";
    return Qt::gray;
}
}

Result<SvgImport> importSvg(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return Result<SvgImport>::fail(file.errorString());
    if (file.size() > 5 * 1024 * 1024) return Result<SvgImport>::fail("SVG is larger than 5 MB");
    QXmlStreamReader xml(&file);
    SvgImport out;
    std::vector<Style> stack{{}};
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && stack.size() > 1) stack.pop_back();
        if (!xml.isStartElement()) continue;
        const auto name = xml.name().toString();
        const auto a = xml.attributes();
        const auto num = [&](const char* key) { return a.value(QLatin1String(key)).toDouble(); };
        Style st = stack.back();
        QHash<QString, QString> props;
        for (const auto& attr : a) props[attr.name().toString()] = attr.value().toString();
        for (const auto& part : props.value("style").split(';', Qt::SkipEmptyParts))
            props[part.section(':', 0, 0).trimmed()] = part.section(':', 1).trimmed();
        st.fill = props.value("fill", st.fill);
        st.stroke = props.value("stroke", st.stroke);
        st.opacity *= props.value("opacity", "1").toDouble();
        st.matrix = parseTransform(props.value("transform")) * st.matrix;
        if (name == "svg") {
            const auto box = numbers(props.value("viewBox"));
            const auto w = numbers(props.value("width")), h = numbers(props.value("height"));
            if (box.size() == 4 && box[2] > 0 && box[3] > 0) {
                QTransform t;
                if (!w.empty() && !h.empty() && !props.value("width").contains('%'))
                    t.scale(w[0] / box[2], h[0] / box[3]);
                t.translate(-box[0], -box[1]);
                st.matrix = t * st.matrix;
            }
        }
        std::vector<Sub> subs;
        if (name == "path") subs = parsePath(props.value("d"), out.warnings);
        else if (name == "rect") {
            const double x = num("x"), y = num("y"), w = num("width"), h = num("height");
            subs = {{{{{x, y}, {}, {}}, {{x + w, y}, {}, {}}, {{x + w, y + h}, {}, {}}, {{x, y + h}, {}, {}}}, true}};
            if (num("rx") > 0 || num("ry") > 0) out.warnings << "Rounded corners became square";
        } else if (name == "circle" || name == "ellipse") {
            const QPointF c(num("cx"), num("cy"));
            const double rx = name == "circle" ? num("r") : num("rx"), ry = name == "circle" ? rx : num("ry");
            const double k = 0.5523;
            const QPointF x(rx, 0), y(0, ry);
            subs = {{{{c + x, -y * k, y * k}, {c + y, x * k, -x * k},
                      {c - x, y * k, -y * k}, {c - y, -x * k, x * k}}, true}};
        } else if (name == "polygon" || name == "polyline" || name == "line") {
            auto v = name == "line" ? std::vector<double>{num("x1"), num("y1"), num("x2"), num("y2")}
                                    : numbers(props.value("points"));
            Sub sub;
            for (size_t i = 0; i + 1 < v.size(); i += 2) sub.nodes.push_back({{v[i], v[i + 1]}, {}, {}});
            sub.closed = name == "polygon";
            subs = {sub};
        } else if (name != "svg" && name != "g" && name != "a") {
            if (name != "title" && name != "desc" && name != "metadata" && name != "namedview")
                out.warnings << "Skipped <" + name + ">";
            xml.skipCurrentElement();
            continue;
        }
        if (subs.size() > 1) out.warnings << "Compound paths were split, so holes are filled";
        for (auto& sub : subs) {
            auto& n = sub.nodes;
            if (n.size() > 2 && QLineF(n.front().p, n.back().p).length() < 1e-6) {
                n.front().in = n.back().in;
                n.pop_back();
                sub.closed = true;
            }
            const bool filled = st.fill != "none" && n.size() > 2;
            if (n.size() < 2 || (!filled && st.stroke == "none")) continue;
            if (filled && st.stroke != "none") out.warnings << "Outlines on filled shapes were dropped";
            if (!filled) out.warnings << "Line widths were set to 6";
            if (!filled && sub.closed) n.push_back(n.front());
            for (auto& node : n) {
                const QPointF p = node.p;
                node.in = st.matrix.map(p + node.in) - st.matrix.map(p);
                node.out = st.matrix.map(p + node.out) - st.matrix.map(p);
                node.p = st.matrix.map(p);
            }
            Shape s;
            s.nodes = n;
            s.closed = filled;
            s.color = parseColor(filled ? st.fill : st.stroke, out.warnings);
            s.color.setAlphaF(std::clamp(st.opacity, 0.0, 1.0));
            const QPointF centre = s.path().boundingRect().center();
            for (auto& node : s.nodes) node.p -= centre;
            s.name = props.value("id", QString("SVG %1").arg(out.shapes.size() + 1));
            s.tracks[X][0] = {centre.x(), Interp::Linear};
            s.tracks[Y][0] = {centre.y(), Interp::Linear};
            out.shapes.push_back(std::move(s));
            if (out.shapes.size() > 2000) return Result<SvgImport>::fail("SVG has too many shapes");
        }
        // Shape elements have no drawable children.
        if (name != "svg" && name != "g" && name != "a") xml.skipCurrentElement();
        else stack.push_back(st);
    }
    if (xml.hasError()) return Result<SvgImport>::fail("Invalid SVG: " + xml.errorString());
    if (out.shapes.empty()) return Result<SvgImport>::fail("No supported shapes found");
    out.warnings.removeDuplicates();
    return Result<SvgImport>::ok(std::move(out));
}

Result<bool> exportSvg(const Scene& scene, int frame, const QString& path) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return Result<bool>::fail(file.errorString());
    QXmlStreamWriter xml(&file);
    xml.writeStartDocument();
    xml.writeStartElement("svg");
    xml.writeDefaultNamespace("http://www.w3.org/2000/svg");
    xml.writeAttribute("width", QString::number(scene.width));
    xml.writeAttribute("height", QString::number(scene.height));
    const auto data = [](const QPainterPath& shape) {
        QString d;
        for (int k = 0; k < shape.elementCount(); ++k) {
            const auto e = shape.elementAt(k);
            if (e.type == QPainterPath::MoveToElement) d += 'M';
            else if (e.type == QPainterPath::LineToElement) d += 'L';
            else if (e.type == QPainterPath::CurveToElement) d += 'C';
            d += QString("%1 %2 ").arg(e.x).arg(e.y);
        }
        return d.trimmed();
    };
    int clips = 0;
    const QTransform cam = scene.camera(frame);
    xml.writeStartElement("g");
    xml.writeAttribute("transform", QString("matrix(%1 %2 %3 %4 %5 %6)")
        .arg(cam.m11()).arg(cam.m12()).arg(cam.m21()).arg(cam.m22()).arg(cam.dx()).arg(cam.dy()));
    for (int i = 0; i < int(scene.shapes.size()); ++i) {
        const auto& s = scene.shapes[i];
        if (s.group || s.bone || scene.isMask(i) || !scene.visible(i) || !s.image.isEmpty()) continue;  // bitmaps are left out
        const auto masks = scene.masksOn(i);
        for (int k : masks) {  // one nested clip group per mask
            const QString id = QString("clip%1").arg(++clips);
            xml.writeStartElement("clipPath");
            xml.writeAttribute("id", id);
            xml.writeEmptyElement("path");
            xml.writeAttribute("d", data(scene.canvasPath(k, frame)));
            xml.writeEndElement();
            xml.writeStartElement("g");
            xml.writeAttribute("clip-path", "url(#" + id + ")");
        }
        const bool filled = s.filled();
        const QTransform m = scene.skinned(i) ? QTransform() : scene.world(i, frame);
        const QColor c = s.colorAt(frame);
        QString gradient;
        if (filled && s.color2.isValid()) {
            gradient = QString("fill%1").arg(i);
            const QPainterPath shape = scene.skinned(i) ? scene.canvasPath(i, frame) : s.outline();
            const QLineF line = s.gradientLine(shape.boundingRect());
            xml.writeStartElement("linearGradient");
            xml.writeAttribute("id", gradient);
            xml.writeAttribute("gradientUnits", "userSpaceOnUse");
            xml.writeAttribute("x1", QString::number(line.x1()));
            xml.writeAttribute("y1", QString::number(line.y1()));
            xml.writeAttribute("x2", QString::number(line.x2()));
            xml.writeAttribute("y2", QString::number(line.y2()));
            for (const auto& [offset, stop] : {std::pair("0", c), std::pair("1", s.color2)}) {
                xml.writeEmptyElement("stop");
                xml.writeAttribute("offset", offset);
                xml.writeAttribute("stop-color", stop.name());
                xml.writeAttribute("stop-opacity", QString::number(stop.alphaF() / std::max(0.001f, c.alphaF())));
            }
            xml.writeEndElement();
        }
        xml.writeEmptyElement("path");
        xml.writeAttribute("d", data(scene.skinned(i) ? scene.canvasPath(i, frame) : s.outline()));
        xml.writeAttribute("transform", QString("matrix(%1 %2 %3 %4 %5 %6)")
            .arg(m.m11()).arg(m.m12()).arg(m.m21()).arg(m.m22()).arg(m.dx()).arg(m.dy()));
        xml.writeAttribute("fill", !filled ? "none" : gradient.isEmpty() ? c.name() : "url(#" + gradient + ")");
        if (s.blend != Blend::Normal) {
            const char* names[]{"normal", "multiply", "screen", "overlay", "darken", "lighten", "plus-lighter"};
            xml.writeAttribute("style", QString("mix-blend-mode:") + names[int(s.blend)]);
        }
        xml.writeAttribute("fill-rule", "evenodd");  // keeps the holes in letters
        if (!filled) {
            xml.writeAttribute("stroke", c.name());
            xml.writeAttribute("stroke-width", "6");
            xml.writeAttribute("stroke-linecap", "round");
            xml.writeAttribute("stroke-linejoin", "round");
        }
        xml.writeAttribute("opacity", QString::number(scene.opacity(i, frame) * c.alphaF()));
        for (size_t k = 0; k < masks.size(); ++k) xml.writeEndElement();
    }
    xml.writeEndElement();  // camera
    xml.writeEndDocument();
    if (!file.commit()) return Result<bool>::fail(file.errorString());
    return Result<bool>::ok(true);
}
}
