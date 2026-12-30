#pragma once
#include "core/Storyboard.h"
#include <QtWidgets>
#include <functional>

// Script on top, editable panel table below. The caller supplies the AI and scene actions.
class StoryboardDialog : public QDialog {
public:
    using Analyse = std::function<std::vector<aas::Panel>(const QString&, bool fromIdea)>;
    using Illustrate = std::function<QString(const aas::Panel&)>;  // new image path, or empty
    StoryboardDialog(aas::Storyboard& b, const Analyse& analyse, const Illustrate& illustrate, QWidget* parent) : QDialog(parent), board(b) {
        setWindowTitle("Storyboard");
        resize(1100, 650);
        auto* layout = new QVBoxLayout(this);
        script = new QPlainTextEdit(board.script);
        script->setPlaceholderText("Paste or write your script");
        layout->addWidget(script, 1);
        auto* ask = new QPushButton("Suggest panels from the script, or from an idea if it is empty (sent to Google; may be charged)");
        layout->addWidget(ask);
        table = new QTableWidget(0, 8);
        table->setHorizontalHeaderLabels({"Approve / title", "Location", "Characters", "Action",
                                          "Dialogue", "Camera", "Seconds", "Image prompt"});
        table->horizontalHeader()->setStretchLastSection(true);
        table->setIconSize({96, 54});
        layout->addWidget(table, 2);
        auto* draw = new QPushButton("Illustrate selected panel (sends it to Google; may be charged)");
        layout->addWidget(draw);
        connect(draw, &QPushButton::clicked, this, [this, illustrate] {
            const int row = table->currentRow();
            if (row < 0) return;
            read();
            auto& panel = board.panels[row];
            if (panel.approved && !panel.image.isEmpty() && QMessageBox::question(this, "Storyboard",
                    "Replace the approved illustration?") != QMessageBox::Yes) return;
            const auto path = illustrate(panel);
            if (path.isEmpty()) return;
            panel.image = path;
            fill();
            table->selectRow(row);
        });
        auto* buttons = new QDialogButtonBox;
        auto* make = buttons->addButton("Save and create scenes from approved", QDialogButtonBox::AcceptRole);
        buttons->addButton("Save and close", QDialogButtonBox::RejectRole);
        layout->addWidget(buttons);
        connect(make, &QPushButton::clicked, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(ask, &QPushButton::clicked, this, [this, analyse] {
            read();
            const bool fromIdea = board.script.trimmed().isEmpty();
            QString source = board.script;
            if (fromIdea) {
                bool ok = false;
                const auto idea = QInputDialog::getMultiLineText(this, "Generate storyboard",
                    "Describe your story idea in a sentence or two", lastIdea, &ok).trimmed();
                if (!ok || idea.isEmpty()) return;
                lastIdea = idea;
                const int shots = QInputDialog::getInt(this, "Generate storyboard", "Number of shots", 6, 1, 30, 1, &ok);
                if (!ok) return;
                source = QString("%1\n\nUse %2 panels.").arg(idea).arg(shots);
            }
            const bool drawn = std::any_of(board.panels.begin(), board.panels.end(),
                [](const aas::Panel& p) { return !p.approved && !p.image.isEmpty(); });
            if (drawn && QMessageBox::question(this, "Storyboard",
                    "Unticked panels with illustrations will be replaced. Continue?") != QMessageBox::Yes) return;
            const auto suggested = analyse(source, fromIdea);
            if (suggested.empty()) return;
            board.merge(suggested);
            if (fromIdea) {  // write the invented story out as a script the user can edit
                QStringList lines;
                for (const auto& p : suggested)
                    lines << p.title + "\n" + p.action + (p.dialogue.isEmpty() ? QString() : "\n" + p.dialogue);
                script->setPlainText(lines.join("\n\n"));
                board.script = script->toPlainText();
            }
            fill();
        });
        fill();
    }
    void read() {  // table and script back into the storyboard
        board.script = script->toPlainText();
        for (int r = 0; r < table->rowCount(); ++r) {
            auto& p = board.panels[r];
            const auto text = [&](int c) { return table->item(r, c)->text(); };
            p.title = text(0);
            p.approved = table->item(r, 0)->checkState() == Qt::Checked;
            p.location = text(1); p.characters = text(2); p.action = text(3);
            p.dialogue = text(4); p.camera = text(5);
            p.seconds = std::clamp(text(6).toDouble(), 0.5, 600.0);
            p.imagePrompt = text(7);
        }
    }
private:
    void fill() {
        table->setRowCount(int(board.panels.size()));
        for (int r = 0; r < table->rowCount(); ++r) {
            const auto& p = board.panels[r];
            const QStringList cells{p.title, p.location, p.characters, p.action, p.dialogue, p.camera,
                                    QString::number(p.seconds), p.imagePrompt};
            for (int c = 0; c < cells.size(); ++c) table->setItem(r, c, new QTableWidgetItem(cells[c]));
            table->item(r, 0)->setCheckState(p.approved ? Qt::Checked : Qt::Unchecked);
            if (!p.image.isEmpty()) {
                table->item(r, 0)->setIcon(QIcon(QPixmap(p.image)));
                table->setRowHeight(r, 60);
            }
        }
    }
    aas::Storyboard& board;
    QString lastIdea;
    QPlainTextEdit* script;
    QTableWidget* table;
};
