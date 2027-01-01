#include "searchjob.h"
#include <QThread>

namespace {
// Frames searched between two looks at the stop request.
const int chunkSize = 16384;
}

SearchJob::SearchJob(QObject *parent) : QObject(parent)
{
}

SearchJob::~SearchJob()
{
    if (worker) {
        stopRequested.storeRelease(1);
        worker->wait();
        delete worker;
    }
}

bool SearchJob::start(const QVector<CANFrame> &frames, const FrameSearch::Query &query)
{
    if (running) return false;
    currentQuery = query;
    hasQuery = true;
    hits.clear();
    searched = 0;
    run(frames, 0);
    return true;
}

bool SearchJob::resume(const QVector<CANFrame> &frames)
{
    if (running || !hasQuery || frames.size() < searched) return false;
    run(frames, searched);
    return true;
}

void SearchJob::cancel()
{
    if (running) stopRequested.storeRelease(1);
}

void SearchJob::run(const QVector<CANFrame> &frames, int from)
{
    running = true;
    cancelled = false;
    stopRequested.storeRelease(0);
    delete worker;
    // The worker writes hits and searched and then ends; they are read only after
    // finished(), which comes after the thread has stopped.
    worker = QThread::create([this, frames, from]() {
        int i = from;
        while (i < frames.size()) {
            if (stopRequested.loadAcquire()) {
                cancelled = true;
                break;
            }
            const int end = qMin(i + chunkSize, frames.size());
            for (; i < end; i++) {
                if (currentQuery.matches(frames.at(i))) hits.append(i);
            }
            searched = i;
        }
        searched = i;
    });
    connect(worker, &QThread::finished, this, &SearchJob::onWorkerDone);
    worker->start();
}

void SearchJob::onWorkerDone()
{
    running = false;
    emit finished();
}
