#ifndef SEARCHJOB_H
#define SEARCHJOB_H

#include <QAtomicInt>
#include <QObject>
#include <QVector>
#include "can_structs.h"
#include "framesearch.h"

class QThread;

// Runs a frame search on a worker thread, so the window keeps repainting and answering
// clicks while millions of frames are searched. Typical use:
//
//   SearchJob *job = new SearchJob(this);
//   connect(job, &SearchJob::finished, this, [job]{ show(job->matches()); });
//   job->start(frames, query);
//
// The job keeps its own copy of the frame list (Qt shares it until one side changes), so
// the caller can go on adding frames while it runs. For live traffic, call resume() with
// the longer list once the job has finished: it searches only the frames added since and
// keeps the matches found so far.
//
// finished() is always emitted on the thread that owns the job, from its event loop and
// never from inside start() or resume(). matches() and the other results are only valid
// once finished() has been emitted. A signal in the query is only read, so the database
// it belongs to must stay loaded and unchanged while the job runs.
class SearchJob : public QObject
{
    Q_OBJECT
public:
    explicit SearchJob(QObject *parent = nullptr);
    ~SearchJob() override;

    // Searches the whole list. Returns false, and does nothing, while a search runs.
    bool start(const QVector<CANFrame> &frames, const FrameSearch::Query &query);

    // Searches the frames of a longer list that come after searchedUpTo(), with the same
    // query, keeping the matches found so far. Returns false, and does nothing, while a
    // search runs, before any start(), or when the list is shorter than searchedUpTo()
    // (the frames were cleared or replaced, so the search must start again).
    bool resume(const QVector<CANFrame> &frames);

    // Asks the running search to stop. finished() still follows; the matches found up to
    // that point are kept and searchedUpTo() says where the search stopped, so resume()
    // can carry on from there.
    void cancel();

    bool isRunning() const { return running; }
    bool wasCancelled() const { return cancelled; }

    // Indexes of the matching frames, in list order.
    const QVector<int> &matches() const { return hits; }

    // Number of frames from the start of the list that have been searched.
    int searchedUpTo() const { return searched; }

    const FrameSearch::Query &query() const { return currentQuery; }

signals:
    void finished();

private:
    void run(const QVector<CANFrame> &frames, int from);
    void onWorkerDone();

    QThread *worker = nullptr;
    FrameSearch::Query currentQuery;
    QVector<int> hits;
    int searched = 0;
    bool hasQuery = false;
    bool running = false;
    bool cancelled = false;
    QAtomicInt stopRequested;
};

#endif // SEARCHJOB_H
