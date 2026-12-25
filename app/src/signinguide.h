#pragma once

#include <QDialog>
#include <QList>
#include <QPair>
#include <functional>

class QAbstractButton;
class QComboBox;
class QLabel;

// How to let YouTube know who is asking, in three pictures (Batin,
// 2026-12-25): opened from Settings > YouTube sign-in, and from the note that
// says a song would not open for want of it. Never on its own.
class SignInGuide : public QDialog {
public:
    // The browsers found (name, what yt-dlp is given), the one in use now or
    // nothing, and what picking one does (nothing: stop using it).
    SignInGuide(const QList<QPair<QString, QString>> &browsers, const QString &current,
                std::function<void(const QString &)> use, QWidget *parent);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void showState();
    std::function<void(const QString &)> m_use;
    QString m_current;
    QComboBox *m_browser = nullptr;
    QAbstractButton *m_button = nullptr;
    QLabel *m_state = nullptr;
};
