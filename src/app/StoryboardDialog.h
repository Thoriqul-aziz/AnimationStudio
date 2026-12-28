#pragma once
#include "core/Storyboard.h"
#include <QtWidgets>
#include <functional>

// Script on top, editable panel table below. The caller supplies the AI and scene actions.
class StoryboardDialog : public QDialog {
public:
    using Analyse = std::function<std::vector<aas::Panel>(const QString&)>;
    StoryboardDialog(aas::Storyboard& b, const Analyse& analyse, QWidget* parent) : QDialog(parent), board(b) {
        setWindowTitle("Storyboard");
        resize(1100, 650);
        auto* layout = new QVBoxLayout(this);
        script = new QPlainTextEdit(board.script);
        script->setPlaceholderText("Paste or write your script");
        layout->addWidget(script, 1);
        auto* ask = new QPushButton("Suggest panels (sends the script to Google; may be charged)");
        layout->addWidget(ask);
        table = new QTableWidget(0, 8);
        table->setHorizontalHeaderLabels({"Approve / title", "Location", "Characters", "Action",
                                          "Dialogue", "Camera", "Seconds", "Image prompt"});
        table->horizontalHeader()->setStretchLastSection(true);
        layout->addWidget(table, 2);
        auto* buttons = new QDialogButtonBox;
        auto* make = buttons->addButton("Save and create scenes from approved", QDialogButtonBox::AcceptRole);
        buttons->addButton("Save and close", QDialogButtonBox::RejectRole);
        layout->addWidget(buttons);
        connect(make, &QPushButton::clicked, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(ask, &QPushButton::clicked, this, [this, analyse] {
            read();
            if (board.script.trimmed().isEmpty()) return;
            const auto suggested = analyse(board.script);
            if (suggested.empty()) return;
            board.merge(suggested);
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
        }
    }
    aas::Storyboard& board;
    QPlainTextEdit* script;
    QTableWidget* table;
};
