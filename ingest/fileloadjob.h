#ifndef FILELOADJOB_H
#define FILELOADJOB_H

#include <QObject>
#include <QString>
#include <QVector>
#include "can_structs.h"

class AsyncLogLoader;

// Loads a log file for the main window the same way FrameFileIO::autoDetectLoadFile does,
// but reads candump, ASC, TRC, GVRET, generic CSV and BLF files on a worker thread so the
// window keeps repainting while a large file loads. Other formats, and a text file of those
// formats the worker reads no frames from, go to the older loaders on the caller's thread
// once the worker is done.
//
// finished() is always emitted later from the event loop, never from inside start().
class FileLoadJob : public QObject
{
    Q_OBJECT
public:
    explicit FileLoadJob(QObject *parent = nullptr);

    // Returns false (and does nothing) while a load is already running.
    bool start(const QString &path);
    bool isRunning() const { return running; }
    const QString &path() const { return filePath; }

    // Valid once finished() has been emitted.
    bool loaded() const { return ok; }
    bool usedWorkerThread() const { return threaded; }
    const QVector<CANFrame> &frames() const { return loadedFrames; }
    // "4 problems: line 11: bad hex ID; ..." or empty, as FrameFileIO::lastLoadProblems().
    const QString &problems() const { return problemText; }
    // "Not in time order: ..." or empty, as FrameFileIO::lastLoadOrderNotice().
    const QString &orderNotice() const { return orderText; }
    // "Found format: Vector ASC", or empty when the content was not recognised.
    const QString &formatMessage() const { return formatText; }

signals:
    void finished();

private:
    void onReaderDone();
    void loadWithOlderLoaders();

    AsyncLogLoader *reader = nullptr;
    QString filePath;
    QVector<CANFrame> loadedFrames;
    QString problemText;
    QString orderText;
    QString formatText;
    bool running = false;
    bool ok = false;
    bool threaded = false;
};

#endif // FILELOADJOB_H
