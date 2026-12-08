#ifndef TST_FILELOADJOB_H
#define TST_FILELOADJOB_H

#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "framefileio.h"
#include "ingest/fileloadjob.h"

// Issue #2: the main window loads files through FileLoadJob. It must give the same frames
// as FrameFileIO::autoDetectLoadFile, report bad lines the same way, and read the large
// line-based formats off the caller's thread.
class TestFileLoadJob : public QObject
{
    Q_OBJECT

    static QString data(const QString &relative)
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + "/data/synthetic/" + relative;
    }

    static bool runJob(FileLoadJob &job, const QString &path)
    {
        QSignalSpy done(&job, &FileLoadJob::finished);
        if (!job.start(path)) return false;
        if (done.count() != 0) return false; // never emitted from inside start()
        return done.wait(30000) && done.count() == 1 && !job.isRunning();
    }

    static QString writeCandump(const QTemporaryDir &dir, int count)
    {
        const QString path = dir.filePath("big.log");
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) return QString();
        QByteArray chunk;
        for (int i = 0; i < count; i++)
        {
            chunk += QByteArray("(") + QByteArray::number(i / 1000) + '.'
                + QByteArray::number(i % 1000).rightJustified(3, '0') + "000) can1 1F3#"
                + QByteArray::number(i & 0xFF, 16).rightJustified(2, '0').toUpper() + "55\n";
            if (chunk.size() > (1 << 20)) { f.write(chunk); chunk.clear(); }
        }
        f.write(chunk);
        return path;
    }

private slots:
    void sameFramesAsAutoDetect_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<bool>("threaded");
        QTest::addColumn<int>("count");
        // counts from classic/truth.json (3200 frames, TRC holds channel 1 only: 1600)
        // and malformed/truth.json
        QTest::newRow("asc") << "classic/sample.asc" << true << 3200;
        QTest::newRow("candump") << "classic/sample_candump.log" << true << 3200;
        QTest::newRow("trc") << "classic/sample_channel1.trc" << true << 1600;
        QTest::newRow("candump as .dat") << "malformed/wrong_extension.dat" << true << 100;
        QTest::newRow("blf") << "classic/sample.blf" << false << 3200;
        QTest::newRow("uncompressed blf") << "classic/sample_uncompressed.blf" << false << 3200;
    }
    void sameFramesAsAutoDetect()
    {
        QFETCH(QString, file);
        QFETCH(bool, threaded);
        QFETCH(int, count);

        QVector<CANFrame> expected;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data(file), &expected));

        FileLoadJob job;
        QVERIFY(runJob(job, data(file)));
        QVERIFY(job.loaded());
        QCOMPARE(job.path(), data(file));
        QCOMPARE(job.usedWorkerThread(), threaded);
        QCOMPARE(job.frames().size(), count);
        QCOMPARE(job.frames().size(), expected.size());
        for (int i = 0; i < expected.size(); i++)
        {
            const CANFrame &a = job.frames()[i];
            const CANFrame &b = expected[i];
            QCOMPARE(a.frameId(), b.frameId());
            QCOMPARE(a.bus, b.bus);
            QCOMPARE(a.timeStamp().microSeconds(), b.timeStamp().microSeconds());
            QCOMPARE(a.payload(), b.payload());
        }
        QVERIFY(job.problems().isEmpty());
        QCOMPARE(job.formatMessage(), FrameFileIO::detectedFormatMessage(data(file)));
    }

    void badLinesAreReported()
    {
        QFile truthFile(data("malformed/truth.json"));
        QVERIFY(truthFile.open(QIODevice::ReadOnly));
        const QJsonObject truth = QJsonDocument::fromJson(truthFile.readAll()).object()
                                      .value("garbage.log").toObject();
        const QJsonArray lines = truth.value("bad_line_numbers").toArray();
        const QJsonArray reasons = truth.value("problems").toArray();
        QStringList expected;
        for (int i = 0; i < lines.size(); i++)
            expected << QString("line %1: %2").arg(lines[i].toInt()).arg(reasons[i].toString());

        FileLoadJob job;
        QVERIFY(runJob(job, data("malformed/garbage.log")));
        QVERIFY(job.loaded());
        QVERIFY(job.usedWorkerThread());
        QCOMPARE(job.frames().size(), truth.value("valid_frames").toInt());
        QCOMPARE(job.problems(), QString("%1 problems: ").arg(lines.size()) + expected.join("; "));
    }

    void expandedCandumpFallsBackToOlderLoader()
    {
        // the long "candump" screen format: the new parser reads nothing from it
        QTemporaryFile file;
        QVERIFY(file.open());
        file.write("(1.500000) can1 7A8 [8] F4 DC D1 83 0E 02 00 00\n"
                   "(1.600000) can1 7A8 [2] 01 02\n");
        file.close();
        FileLoadJob job;
        QVERIFY(runJob(job, file.fileName()));
        QVERIFY(job.loaded());
        QCOMPARE(job.frames().size(), 2);
        QCOMPARE(job.frames()[1].payload(), QByteArray::fromHex("0102"));
        QVERIFY(job.problems().isEmpty());
    }

    void missingFileIsNotLoaded()
    {
        FileLoadJob job;
        QVERIFY(runJob(job, data("does/not/exist.log")));
        QVERIFY(!job.loaded());
        QVERIFY(job.frames().isEmpty());
        QVERIFY(job.formatMessage().isEmpty());
    }

    void largeFileKeepsEventLoopRunning()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const int count = 1000000;
        const QString path = writeCandump(dir, count);
        QVERIFY(!path.isEmpty());

        FileLoadJob job;
        QSignalSpy done(&job, &FileLoadJob::finished);
        int ticks = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&ticks]() { ticks++; });
        timer.start(5);
        QVERIFY(job.start(path));
        QVERIFY(job.isRunning());
        QVERIFY(!job.start(path)); // refused while running
        QVERIFY(done.wait(30000));
        timer.stop();

        QCOMPARE(done.count(), 1);
        QVERIFY(job.usedWorkerThread());
        // a read on the calling thread would let the timer fire at most once
        QVERIFY2(ticks >= 10, qPrintable(QString("timer fired %1 times").arg(ticks)));
        QCOMPARE(job.frames().size(), count);
        QCOMPARE(int(job.frames().last().frameId()), 0x1F3);
        QCOMPARE(job.frames().last().bus, 1);
        QCOMPARE(int(uchar(job.frames().last().payload()[0])), (count - 1) & 0xFF);
    }
};

#endif // TST_FILELOADJOB_H
