#pragma once

#include <QLabel>
#include <QMenu>
#include <QPointer>

// A menu that goes softly. Gone within a frame of the press it felt broken
// (Batin, 2026-12-28, of the bell's; then all of them). The menu itself still
// closes at once, so the next click is never kept waiting; its picture fades
// in its place.
//
// Opened by a button, the same button closes it (MainWindow::eventFilter):
// the menu went on the press and the click opened it again. Pressed while the
// picture still fades, the fading waits, and what is left of it stays until
// the menu is there again: there was a hole between the two.
class FadingMenu : public QMenu {
public:
    explicit FadingMenu(QWidget *parent = nullptr) : QMenu(parent) {}
    ~FadingMenu() override;
    static void watch();   // once, as the app starts: which button is clicked
    void setVisible(bool visible) override;
    // As addMenu(title). It fades with the menu it is in, not as the mouse
    // passes over other rows.
    QMenu *addFading(const QString &title);

private:
    QPointer<QLabel> m_picture;   // ready, unseen, while the menu is open
    bool m_inside = false;
};
