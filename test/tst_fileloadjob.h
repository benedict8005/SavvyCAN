#ifndef TST_FILELOADJOB_H
#define TST_FILELOADJOB_H

#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "framefileio.h"
#include "ingest/fileloadjob.h"
#include "blfwriter.h"

// Issue #2: the main window loads files through FileLoadJob. It must give the same frames
// as FrameFileIO::autoDetectLoadFile, report bad lines the same way, and read the large
// line-based formats and BLF files off the caller's thread.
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
        QTest::newRow("python-can csv") << "classic/sample.csv" << true << 3200;
        QTest::newRow("trc") << "classic/sample_channel1.trc" << true << 1600;
        QTest::newRow("candump as .dat") << "malformed/wrong_extension.dat" << true << 100;
        QTest::newRow("blf") << "classic/sample.blf" << true << 3200;
        QTest::newRow("uncompressed blf") << "classic/sample_uncompressed.blf" << true << 3200;
        QTest::newRow("canfd asc") << "canfd/canfd.asc" << true << 400;
        QTest::newRow("canfd candump") << "canfd/canfd_candump.log" << true << 400;
        QTest::newRow("canfd blf") << "canfd/canfd.blf" << true << 400;
        QTest::newRow("errors asc") << "errors/errors.asc" << true << 814;
        QTest::newRow("errors candump") << "errors/errors_candump.log" << true << 814;
        QTest::newRow("errors blf") << "errors/errors.blf" << true << 814;
        QTest::newRow("faults asc") << "faults/faults.asc" << true << 1509;
        QTest::newRow("faults candump") << "faults/faults_candump.log" << true << 1509;
        QTest::newRow("isotp asc") << "isotp/isotp_uds.asc" << true << 104;
        QTest::newRow("isotp candump") << "isotp/isotp_uds_candump.log" << true << 104;
        QTest::newRow("j1939 asc") << "j1939/j1939_transport.asc" << true << 1023;
        QTest::newRow("j1939 candump") << "j1939/j1939_transport_candump.log" << true << 1023;
        QTest::newRow("jitter asc") << "jitter/jitter.asc" << true << 1000;
        QTest::newRow("jitter candump") << "jitter/jitter_candump.log" << true << 1000;
        QTest::newRow("reverse asc") << "reverse/reverse.asc" << true << 1500;
        QTest::newRow("reverse candump") << "reverse/reverse_candump.log" << true << 1500;
        QTest::newRow("merge trc") << "merge/recorder_a.trc" << true << 501;
        QTest::newRow("merge asc") << "merge/recorder_b.asc" << true << 251;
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

    void gvretLogsLoadOnTheWorkerAsTheOlderLoaderReadsThem_data()
    {
        QTest::addColumn<QString>("source"); // saved as GVRET first when it is not one already
        QTest::addColumn<int>("count");
        // the recorded log in examples has no Dir column and 12974 lines after its header
        QTest::newRow("version 1 recording") << "../../../examples/GVRET_Log.csv" << 12974;
        // frame counts from each truth.json
        QTest::newRow("classic") << "classic/sample_candump.log" << 3200;
        QTest::newRow("j1939") << "j1939/j1939_transport_candump.log" << 1023;
        QTest::newRow("reverse") << "reverse/reverse_candump.log" << 1500;
        QTest::newRow("errors") << "errors/errors_candump.log" << 800 + 14;
        QTest::newRow("isotp") << "isotp/isotp_uds_candump.log" << 104;
        QTest::newRow("jitter") << "jitter/jitter_candump.log" << 1000;
        QTest::newRow("merge a") << "merge/recorder_a.trc" << 501;
        QTest::newRow("merge b") << "merge/recorder_b.asc" << 251;
    }
    void gvretLogsLoadOnTheWorkerAsTheOlderLoaderReadsThem()
    {
        QFETCH(QString, source);
        QFETCH(int, count);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString path = data(source);
        QVector<CANFrame> original;
        if (!source.endsWith(".csv"))
        {
            QVERIFY(FrameFileIO::autoDetectLoadFile(path, &original));
            QCOMPARE(original.size(), count);
            path = dir.filePath("saved.csv");
            QVERIFY(FrameFileIO::saveNativeCSVFile(path, &original));
        }
        QVector<CANFrame> older;
        QVERIFY(FrameFileIO::loadNativeCSVFile(path, &older));

        FileLoadJob job;
        QVERIFY(runJob(job, path));
        QVERIFY(job.loaded());
        QVERIFY(job.usedWorkerThread());
        QVERIFY2(job.problems().isEmpty(), qPrintable(job.problems()));
        QCOMPARE(job.formatMessage(), QString("Found format: GVRET CSV"));
        QCOMPARE(job.frames().size(), count);
        QCOMPARE(older.size(), count);
        for (int i = 0; i < count; i++)
        {
            const CANFrame &a = job.frames()[i];
            const CANFrame &b = older[i];
            QCOMPARE(a.frameId(), b.frameId());
            QCOMPARE(a.hasExtendedFrameFormat(), b.hasExtendedFrameFormat());
            QCOMPARE(a.bus, b.bus);
            QCOMPARE(a.isReceived, b.isReceived);
            QCOMPARE(a.timeStamp().microSeconds(), b.timeStamp().microSeconds());
            QCOMPARE(a.payload(), b.payload());
            QCOMPARE(a.frameType(), b.frameType());
        }
        // Saving as GVRET and loading it again keeps each frame's bus, id, direction, time and
        // data. The format has no column for the frame type, so only data frames are sure to
        // keep it: the 14 error frames of the errors log come back as data frames with their
        // error class as the id.
        for (int i = 0; i < original.size(); i++)
        {
            const CANFrame &a = job.frames()[i];
            const CANFrame &o = original[i];
            const QString what = QString("frame %1: ").arg(i);
            QVERIFY2(a.bus == o.bus, qPrintable(what + QString("bus %1, was %2").arg(a.bus).arg(o.bus)));
            QVERIFY2(a.frameId() == o.frameId(), qPrintable(what + QString("id %1, was %2")
                                                             .arg(a.frameId(), 0, 16).arg(o.frameId(), 0, 16)));
            if (o.frameType() == QCanBusFrame::DataFrame)
                QVERIFY2(a.frameType() == o.frameType(), qPrintable(what + "frame type"));
            QVERIFY2(a.hasExtendedFrameFormat() == o.hasExtendedFrameFormat(), qPrintable(what + "extended"));
            QVERIFY2(a.isReceived == o.isReceived, qPrintable(what + "direction"));
            QVERIFY2(a.timeStamp().microSeconds() == o.timeStamp().microSeconds(), qPrintable(what + "time"));
            QVERIFY2(a.payload() == o.payload(), qPrintable(what + "data " + a.payload().toHex()
                                                             + ", was " + o.payload().toHex()));
        }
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

    void outOfOrderLogIsReportedAsAutoDetectDoes()
    {
        // malformed/truth.json: 40 valid frames, time goes back at lines 21 and 31
        QFile truthFile(data("malformed/truth.json"));
        QVERIFY(truthFile.open(QIODevice::ReadOnly));
        const QJsonObject truth = QJsonDocument::fromJson(truthFile.readAll()).object()
                                      .value("out_of_order.log").toObject();
        QStringList lines;
        for (const QJsonValue &v : truth.value("out_of_order_line_numbers").toArray())
            lines << QString::number(v.toInt());
        const QString expected =
            QString("Not in time order: %1 frames are earlier than the frame before them (lines %2)")
                .arg(lines.size()).arg(lines.join(", "));

        QVector<CANFrame> autoFrames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("malformed/out_of_order.log"), &autoFrames));
        QCOMPARE(FrameFileIO::lastLoadOrderNotice(), expected);
        QVERIFY(FrameFileIO::lastLoadProblems().isEmpty());

        FileLoadJob job;
        QVERIFY(runJob(job, data("malformed/out_of_order.log")));
        QVERIFY(job.loaded());
        QVERIFY(job.usedWorkerThread());
        QCOMPARE(job.frames().size(), truth.value("valid_frames").toInt());
        QCOMPARE(job.orderNotice(), expected);
        QVERIFY(job.problems().isEmpty());

        // a file in order clears the notice left by the previous load
        QVERIFY(runJob(job, data("classic/sample_candump.log")));
        QVERIFY(job.orderNotice().isEmpty());
        autoFrames.clear();
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("classic/sample_candump.log"), &autoFrames));
        QVERIFY(FrameFileIO::lastLoadOrderNotice().isEmpty());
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

    void damagedBlfLoadsAsAutoDetectDoes()
    {
        // classic/sample.blf cut inside its second container: 2730 whole frames are left
        // (see TestLoaderFormat::damagedBlfKeepsGoodFramesAndIsReported)
        QFile source(data("classic/sample.blf"));
        QVERIFY(source.open(QIODevice::ReadOnly));
        const QByteArray whole = source.readAll();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("cut.blf");
        QFile cut(path);
        QVERIFY(cut.open(QIODevice::WriteOnly));
        cut.write(whole.left(26000));
        cut.close();

        QVector<CANFrame> expected;
        QVERIFY(FrameFileIO::autoDetectLoadFile(path, &expected));
        const QString expectedProblems = FrameFileIO::lastLoadProblems();

        FileLoadJob job;
        QVERIFY(runJob(job, path));
        QVERIFY(job.usedWorkerThread());
        QVERIFY(job.loaded());
        QCOMPARE(job.frames().size(), 2730);
        QCOMPARE(job.frames().size(), expected.size());
        QCOMPARE(job.problems(), expectedProblems);
        for (int i = 0; i < expected.size(); i++)
        {
            QCOMPARE(job.frames()[i].frameId(), expected[i].frameId());
            QCOMPARE(job.frames()[i].timeStamp().microSeconds(), expected[i].timeStamp().microSeconds());
        }
    }

    void blfDamagedInItsFirstContainerIsNotLoaded()
    {
        FileLoadJob job;
        QVERIFY(runJob(job, data("malformed/truncated.blf")));
        QVERIFY(job.usedWorkerThread());
        QVERIFY(!job.loaded());
        QVERIFY(job.frames().isEmpty());
        QCOMPARE(job.problems(), QString("1 problem: BLF file is damaged or ends early"));
    }

    void largeBlfKeepsEventLoopRunning()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const int count = 1000000;
        const QString path = dir.filePath("big.blf");
        QVERIFY(TestBlfWriter::write(path, count));

        FileLoadJob job;
        QSignalSpy done(&job, &FileLoadJob::finished);
        int ticks = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&ticks]() { ticks++; });
        timer.start(5);
        QVERIFY(job.start(path));
        QVERIFY(done.wait(30000));
        timer.stop();

        QCOMPARE(done.count(), 1);
        QVERIFY(job.loaded());
        QVERIFY(job.usedWorkerThread());
        QVERIFY2(ticks >= 10, qPrintable(QString("timer fired %1 times").arg(ticks)));
        QVERIFY(job.problems().isEmpty());
        QCOMPARE(job.formatMessage(), QString("Found format: Vector BLF"));
        QCOMPARE(job.frames().size(), count);
        const CANFrame &last = job.frames().last();
        QCOMPARE(int(last.frameId()), 0x100 + (count - 1) % 16);
        QCOMPARE(last.bus, (count - 1) % 3 + 1);
        QCOMPARE(last.payload().toHex().toUpper(), QByteArray::number((count - 1) & 0xFF, 16).rightJustified(2, '0').toUpper() + "AA55");
        QCOMPARE(last.timeStamp().microSeconds(), quint64(count - 1) * 1000);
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
