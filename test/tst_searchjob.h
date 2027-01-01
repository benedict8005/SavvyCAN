#ifndef TST_SEARCHJOB_H
#define TST_SEARCHJOB_H

#include <QtTest>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "dbc/dbc_classes.h"
#include "dbc/dbchandler.h"
#include "ingest/logreader.h"
#include "search/framesearch.h"
#include "search/searchjob.h"

// Issue #3: searches must stay responsive on millions of frames and work on live traffic.
// The job must give the same frames as FrameSearch::findAll, checked here against
// classic/truth_queries.json, while the caller's event loop keeps running.
class TestSearchJob : public QObject
{
    Q_OBJECT

    static QString dataDir()
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath() + "/data/synthetic/";
    }

    static QJsonObject queries()
    {
        QFile file(dataDir() + "classic/truth_queries.json");
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    }

    static qint64 micros(const CANFrame &frame)
    {
        return frame.timeStamp().seconds() * 1000000 + frame.timeStamp().microSeconds();
    }

    // The data_pattern query of the truth file: 0x300 on channel 1 with its pattern.
    static FrameSearch::Query patternQuery()
    {
        const QJsonObject all = queries();
        const QJsonObject truth = all.value("data_pattern").toObject();
        FrameSearch::Query query;
        query.pattern.parse(truth.value("pattern").toString());
        query.anyId = false;
        query.id = quint32(truth.value("id").toInt());
        query.bus = all.value("channel").toInt();
        return query;
    }

    // Runs the job to its end and returns false when finished() did not come in time.
    static bool waitFor(SearchJob &job, QSignalSpy &done, int expected)
    {
        if (done.count() < expected && !done.wait(30000)) return false;
        return done.count() == expected && !job.isRunning();
    }

    // Many copies of the classic capture one after another, with times moved on so they
    // keep going up: a log of millions of frames with known matches.
    static QVector<CANFrame> repeated(const QVector<CANFrame> &frames, int copies)
    {
        QVector<CANFrame> out;
        out.reserve(frames.size() * copies);
        const qint64 span = micros(frames.last()) + 1000;
        for (int c = 0; c < copies; c++) {
            for (const CANFrame &f : frames) {
                CANFrame g = f;
                const qint64 t = micros(f) + span * c;
                g.setTimeStamp(QCanBusFrame::TimeStamp(t / 1000000, t % 1000000));
                out.append(g);
            }
        }
        return out;
    }

    DBCFile database;

private slots:
    void initTestCase()
    {
        QVERIFY(queries().contains("data_pattern"));
        QVERIFY(database.loadFile(dataDir() + "databases/a.dbc"));
    }

    void patternMatchesTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<int>("bus");
        QTest::newRow("asc") << "classic/sample.asc" << 1;
        QTest::newRow("blf") << "classic/sample.blf" << 1;
        // candump names channel 1 can0
        QTest::newRow("candump") << "classic/sample_candump.log" << 0;
    }

    void patternMatchesTruth()
    {
        QFETCH(QString, file);
        QFETCH(int, bus);
        const LogReader::Result log = LogReader::readFile(dataDir() + file);
        QVERIFY(log.recognised);

        FrameSearch::Query query = patternQuery();
        query.bus = bus;
        SearchJob job;
        QSignalSpy done(&job, &SearchJob::finished);
        QVERIFY(job.start(log.frames, query));
        // finished() comes from the event loop, never from inside start().
        QCOMPARE(done.count(), 0);
        QVERIFY(waitFor(job, done, 1));
        QVERIFY(!job.wasCancelled());
        QCOMPARE(job.searchedUpTo(), log.frames.size());
        QCOMPARE(job.matches(), FrameSearch::findAll(log.frames, query));

        const QJsonArray times = queries().value("data_pattern").toObject()
            .value("matching_times").toArray();
        QCOMPARE(job.matches().size(), times.size());
        for (int i = 0; i < times.size(); i++)
            QCOMPARE(micros(log.frames.at(job.matches().at(i))), qRound64(times.at(i).toDouble() * 1e6));
    }

    // The signal_value query: EngineSpeed >= 2700 on channel 1 gives 161 frames.
    void signalMatchesTruth()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "classic/sample.asc");
        const QJsonObject all = queries();
        const QJsonObject truth = all.value("signal_value").toObject();

        FrameSearch::Query query;
        DBC_MESSAGE *msg = database.messageHandler->findMsgByName("EngineData");
        QVERIFY(msg);
        query.signal = msg->sigHandler->findSignalByName(truth.value("signal").toString());
        QVERIFY(query.signal);
        QVERIFY(query.condition.parse(truth.value("condition").toString()));
        query.bus = all.value("channel").toInt();

        SearchJob job;
        QSignalSpy done(&job, &SearchJob::finished);
        QVERIFY(job.start(log.frames, query));
        QVERIFY(waitFor(job, done, 1));
        QCOMPARE(job.matches().size(), truth.value("matching_frames").toInt());
        QCOMPARE(job.matches(), FrameSearch::findAll(log.frames, query));
    }

    void keepsEventLoopRunning()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "classic/sample.asc");
        QVERIFY(log.recognised);
        const int copies = 1000;
        const QVector<CANFrame> big = repeated(log.frames, copies); // 3.2 million frames

        FrameSearch::Query query;
        DBC_MESSAGE *msg = database.messageHandler->findMsgByName("EngineData");
        QVERIFY(msg);
        query.signal = msg->sigHandler->findSignalByName("EngineSpeed");
        QVERIFY(query.condition.parse(queries().value("signal_value").toObject()
                                          .value("condition").toString()));
        query.bus = queries().value("channel").toInt();

        SearchJob job;
        QSignalSpy done(&job, &SearchJob::finished);
        int ticks = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&ticks]() { ticks++; });
        timer.start(1);

        QElapsedTimer clock;
        clock.start();
        QVERIFY(job.start(big, query));
        const qint64 startTook = clock.elapsed();
        QVERIFY(job.isRunning());
        QVERIFY(waitFor(job, done, 1));
        const qint64 searchTook = clock.elapsed();
        timer.stop();

        // A search that blocked the calling thread would let the timer fire at most once.
        QVERIFY2(ticks >= 3, qPrintable(QString("timer fired %1 times in %2 ms")
                                            .arg(ticks).arg(searchTook)));
        QVERIFY2(startTook < 50, qPrintable(QString("start() took %1 ms").arg(startTook)));
        QCOMPARE(job.searchedUpTo(), big.size());
        QCOMPARE(job.matches().size(), 161 * copies);
        QCOMPARE(big.at(job.matches().last()).frameId(), msg->ID);
    }

    void cancelKeepsWhatWasFound()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "classic/sample.asc");
        const QVector<CANFrame> big = repeated(log.frames, 300);
        const FrameSearch::Query query = patternQuery();

        SearchJob job;
        QSignalSpy done(&job, &SearchJob::finished);
        QVERIFY(job.start(big, query));
        job.cancel();
        QVERIFY(waitFor(job, done, 1));
        QVERIFY(job.wasCancelled());
        QVERIFY(job.searchedUpTo() < big.size());

        // What was found is exactly the matches among the frames searched.
        const QVector<int> all = FrameSearch::findAll(big, query);
        QVector<int> before;
        for (int i : all) if (i < job.searchedUpTo()) before.append(i);
        QCOMPARE(job.matches(), before);

        // resume() carries on from where the search stopped.
        QVERIFY(job.resume(big));
        QVERIFY(waitFor(job, done, 2));
        QVERIFY(!job.wasCancelled());
        QCOMPARE(job.matches(), all);
        QCOMPARE(all.size(), 9 * 300);
    }

    // Live traffic: the list grows while the search is done, and only new frames are
    // searched again.
    void resumeSearchesNewFramesOnly()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "classic/sample.asc");
        const FrameSearch::Query query = patternQuery();
        // The nine matches are at 4.6 to 5.4 s; cut the capture at 5.0 s, after five.
        const int cut = FrameSearch::indexAtTime(log.frames, 5000000);
        QVERIFY(cut > 0);
        QVector<CANFrame> live = log.frames.mid(0, cut);

        SearchJob job;
        QSignalSpy done(&job, &SearchJob::finished);
        QVERIFY(!job.resume(live)); // nothing to resume yet
        QVERIFY(job.start(live, query));
        QVERIFY(!job.start(live, query)); // refused while running
        QVERIFY(!job.resume(live));
        // The caller keeps adding frames while the job runs on its own copy.
        for (int i = cut; i < log.frames.size(); i++) live.append(log.frames.at(i));
        QVERIFY(waitFor(job, done, 1));
        QCOMPARE(job.searchedUpTo(), cut);
        QCOMPARE(job.matches().size(), 4);

        QVERIFY(job.resume(live));
        QVERIFY(waitFor(job, done, 2));
        QCOMPARE(job.searchedUpTo(), log.frames.size());
        QCOMPARE(job.matches(), FrameSearch::findAll(log.frames, query));
        QCOMPARE(job.matches().size(), 9);

        // A shorter list means the frames were cleared: the search must start again.
        QVERIFY(!job.resume(log.frames.mid(0, 10)));
        QCOMPARE(done.count(), 2);
    }

    void deletingRunningJobIsSafe()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "classic/sample.asc");
        const QVector<CANFrame> big = repeated(log.frames, 300);
        SearchJob *job = new SearchJob;
        QVERIFY(job->start(big, patternQuery()));
        delete job; // stops and waits for the worker
    }
};

#endif // TST_SEARCHJOB_H
