#pragma once

#include <QDialog>
#include <QList>
#include <QPair>
#include <QPixmap>
#include <QString>

class QGridLayout;
class QLabel;
class QPushButton;

namespace songinfo {

// What YouTube knows about a song, with the noise of a description (links,
// "subscribe", lyrics, hashtags) left out.
struct Facts {
    QString id;
    QString channelId;  // the channel the video is on: the artist's, for YouTube Music
    QString album;
    QString released;   // "Mar 4, 2021", or a year
    QString label;      // "Provided to YouTube by ..." or the ℗ line
    QList<QPair<QString, QString>> credits;   // "Composer", "Name"
    QString about;      // a few plain lines from the description, or empty
    bool isEmpty() const { return album.isEmpty() && released.isEmpty() && label.isEmpty() && credits.isEmpty() && about.isEmpty(); }
};

// The yt-dlp arguments that print what parse() reads.
QStringList ytDlpArguments(const QString &url);
Facts parse(const QString &printed);

}

// Right-click a song, "About this song": its cover, names and what the
// YouTube page says about it, filled in when yt-dlp answers.
class SongInfoDialog : public QDialog {
public:
    SongInfoDialog(const QString &title, const QString &artist, QWidget *parent = nullptr);
    void setCover(const QPixmap &cover);
    void setFacts(const songinfo::Facts &facts);
    void setFailed();
    void setKicker(const QString &kicker);   // "SONG" or "VIDEO"
    // "For the curious": what mpv says of it while it plays, name and value.
    void setCurious(const QList<QPair<QString, QString>> &rows);

protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *event) override;

private:
    void addRow(const QString &name, const QString &value);
    bool isVideo() const;
    QLabel *m_cover = nullptr;
    QLabel *m_status = nullptr;
    QGridLayout *m_rows = nullptr;
    QLabel *m_creditsTitle = nullptr;
    QGridLayout *m_credits = nullptr;
    QLabel *m_aboutTitle = nullptr;
    QLabel *m_about = nullptr;
    QPushButton *m_youtube = nullptr;
    QLabel *m_kicker = nullptr;
    QLabel *m_curiousTitle = nullptr;
    QGridLayout *m_curious = nullptr;
    QString m_id;
};
