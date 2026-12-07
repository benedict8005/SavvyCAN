#ifndef ASYNCLOGLOADER_H
#define ASYNCLOGLOADER_H

#include <QObject>
#include <QString>
#include "logreader.h"

class QThread;

// Reads a log file with LogReader on a worker thread so the window keeps repainting and
// answering clicks while a large file loads. Typical use:
//
//   AsyncLogLoader *loader = new AsyncLogLoader(this);
//   connect(loader, &AsyncLogLoader::finished, this, [loader]{ use(loader->result()); });
//   loader->start(path);
//
// finished() is emitted on the thread that owns the loader, after the worker has stopped.
// result() is only valid once finished() has been emitted.
class AsyncLogLoader : public QObject
{
    Q_OBJECT
public:
    explicit AsyncLogLoader(QObject *parent = nullptr);
    ~AsyncLogLoader() override;

    // Starts reading `path`. Returns false (and does nothing) while a read is already running.
    bool start(const QString &path);
    bool isRunning() const { return running; }
    const LogReader::Result &result() const { return readResult; }

signals:
    void finished();

private:
    void onWorkerDone();

    QThread *worker = nullptr;
    LogReader::Result readResult;
    bool running = false;
};

#endif // ASYNCLOGLOADER_H
