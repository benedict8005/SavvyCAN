#include "asynclogloader.h"
#include <QThread>

AsyncLogLoader::AsyncLogLoader(QObject *parent) : QObject(parent)
{
}

AsyncLogLoader::~AsyncLogLoader()
{
    // The parsers cannot be interrupted, so wait for the read in progress.
    if (worker)
    {
        worker->wait();
        delete worker;
    }
}

bool AsyncLogLoader::start(const QString &path)
{
    if (running) return false;
    running = true;
    readResult = LogReader::Result();
    delete worker;
    // The thread writes readResult and then ends; the result is read only after finished().
    worker = QThread::create([this, path]() { readResult = LogReader::readFile(path); });
    connect(worker, &QThread::finished, this, &AsyncLogLoader::onWorkerDone);
    worker->start();
    return true;
}

void AsyncLogLoader::onWorkerDone()
{
    running = false;
    emit finished();
}
