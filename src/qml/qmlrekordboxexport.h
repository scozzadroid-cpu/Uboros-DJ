#pragma once

#include <QFuture>
#include <QList>
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <atomic>

/// Export of the Mixxx library for Pioneer / AlphaTheta gear.
///
/// exportXml() writes a rekordbox XML collection (tracks, beat grid start,
/// hot cues, loops, crates and playlists). Rekordbox imports it
/// (File > Library > Import) and writes the USB stick for CDJ/XDJ players
/// itself, with the analysis files the players need. Optionally the audio
/// files are copied next to the XML (a "Contents" folder), so that the
/// export folder or the USB stick is self-contained.
class QmlRekordboxExport : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    /// The status tells of something that went wrong
    Q_PROPERTY(bool failed READ failed NOTIFY statusChanged)
    QML_NAMED_ELEMENT(RekordboxExport)
    QML_SINGLETON

  public:
    explicit QmlRekordboxExport(QObject* parent = nullptr);
    ~QmlRekordboxExport() override;

    static QmlRekordboxExport* create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine);

    QString status() const {
        return m_status;
    }
    bool busy() const {
        return m_busy;
    }
    bool failed() const {
        return m_failed;
    }

    /// destination: folder (the file rekordbox.xml is created in it, and
    /// "Contents" when copyAudio is set). crateName: only that crate or
    /// playlist, empty for the whole library. Returns at once: the audio files are
    /// copied by a worker thread, which waits while a deck plays; `busy` and
    /// `status` tell how it goes.
    Q_INVOKABLE void exportXml(const QString& destination,
            bool copyAudio,
            const QString& setName = QString());

    /// Names of crates and playlists, for the chooser
    Q_INVOKABLE QStringList setNames() const;

  signals:
    void statusChanged(const QString& status);
    void busyChanged(bool busy);

  private:
    struct Row {
        int id = 0;
        QString artist, title, album, genre, year, number, comment, key, added, path;
        double duration = 0, bpm = 0;
        int bitrate = 0, samplerate = 0, rating = 0, plays = 0;
        qint64 size = 0;
        QString outPath; // empty: not exported
    };
    struct CopyResult {
        QList<Row> rows;
        int failed = 0;
    };

    void setStatus(const QString& status, bool failed = false);
    void finish(const QString& status, bool failed = true);
    /// Worker thread
    CopyResult copyFiles(QList<Row> rows, const QString& contentsDir);
    /// Main thread: the library belongs to it
    void writeXml(const QString& xmlPath, const QString& setName, CopyResult copied);

    QString m_status;
    bool m_busy = false;
    bool m_failed = false;
    std::atomic<bool> m_cancel{false};
    QFuture<void> m_copy;
};
