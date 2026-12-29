#pragma once

#include <QColor>
#include <QDialog>
#include <QLineEdit>
#include <QList>
#include <QMessageBox>
#include <functional>

class QLabel;
class QPushButton;
class QHBoxLayout;
class QVBoxLayout;

// The app's own look for the questions, warnings and text boxes Windows drew
// before (Batin, 2026-12-06, 1.7.9): dark, round, frameless like the Updated
// window, dragged from anywhere, over the app's window on its screen.
//
// Each stands in for its Qt original with the same calls and the same
// answers, so a caller changes only the class name: QMessageBox::question
// still returns QMessageBox::Yes or No, getText still sets *ok. Nothing a
// box decided may decide differently ("hali hazırda yaptığımız bir şeyi
// bozmayalım").
namespace ghost {

// A frameless window moves when dragged from anywhere but its buttons,
// fields and scroll bars.
void dragFromAnywhere(QWidget *window);
void styleButton(QPushButton *button, bool main);

class Box : public QDialog {
public:
    explicit Box(QWidget *parent = nullptr);
    Box(QMessageBox::Icon icon, const QString &title, const QString &text,
               QMessageBox::StandardButtons buttons = QMessageBox::NoButton, QWidget *parent = nullptr);

    void setText(const QString &text);
    void setInformativeText(const QString &text);
    void setTextFormat(Qt::TextFormat format);
    void setTextInteractionFlags(Qt::TextInteractionFlags flags);
    QPushButton *addButton(const QString &text, QMessageBox::ButtonRole role);
    QPushButton *addButton(QMessageBox::StandardButton button);
    void setDefaultButton(QPushButton *button);
    QAbstractButton *clickedButton() const { return m_clicked; }
    QMessageBox::StandardButton standardButton(QAbstractButton *button) const;
    int exec() override;

    static QMessageBox::StandardButton question(QWidget *parent, const QString &title, const QString &text,
                                                QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
                                                QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);
    static QMessageBox::StandardButton warning(QWidget *parent, const QString &title, const QString &text,
                                               QMessageBox::StandardButtons buttons = QMessageBox::Ok,
                                               QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);
    static QMessageBox::StandardButton information(QWidget *parent, const QString &title, const QString &text,
                                                   QMessageBox::StandardButtons buttons = QMessageBox::Ok,
                                                   QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *event) override;
    void reject() override;

private:
    struct Button { QPushButton *button; QMessageBox::ButtonRole role; QMessageBox::StandardButton standard; };
    void build();
    QPushButton *add(const QString &text, QMessageBox::ButtonRole role, QMessageBox::StandardButton standard);
    void restyle();
    static QMessageBox::StandardButton ask(QWidget *parent, const QString &title, const QString &text,
                                           QMessageBox::StandardButtons buttons, QMessageBox::StandardButton defaultButton);

    QLabel *m_title = nullptr;
    QLabel *m_text = nullptr;
    QLabel *m_more = nullptr;
    QHBoxLayout *m_row = nullptr;
    QList<Button> m_buttons;
    QPushButton *m_default = nullptr;
    QAbstractButton *m_clicked = nullptr;
};

// QInputDialog's two the app uses, with the same arguments and answers.
QString getText(QWidget *parent, const QString &title, const QString &label,
                QLineEdit::EchoMode mode = QLineEdit::Normal, const QString &text = QString(), bool *ok = nullptr,
                Qt::WindowFlags flags = Qt::WindowFlags(), Qt::InputMethodHints hints = Qt::ImhNone);
QString getMultiLineText(QWidget *parent, const QString &title, const QString &label, const QString &text = QString(),
                         bool *ok = nullptr, Qt::WindowFlags flags = Qt::WindowFlags(),
                         Qt::InputMethodHints hints = Qt::ImhNone);

// QColorDialog::getColor's place: a colour area, a hue strip, hex and ready
// colours. An invalid colour when cancelled, as Qt's.
// preview, if given, sees the colour being picked once the pointer rests
// (150 ms), so the page can show it; on Cancel the caller puts the old one
// back.
QColor getColor(const QColor &initial, QWidget *parent, const QString &title,
                const std::function<void(const QColor &)> &preview = {});

// Places a window over its parent's window, inside that window's screen.
void placeOver(QWidget *window, QWidget *parent);

// For a dialog of its own: the boxes' frameless, round, draggable look
// (call makeFrameless in its constructor, paintFramelessCard in its paintEvent).
void makeFrameless(QDialog *dialog);
void paintFramelessCard(QWidget *window);

} // namespace ghost
