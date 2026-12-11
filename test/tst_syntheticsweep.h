#ifndef TST_SYNTHETICSWEEP_H
#define TST_SYNTHETICSWEEP_H

#include <QtTest>
#include "ingest/logreader.h"

// Reads the generated logs that have no test of their own through LogReader and checks them
// against their truth.json: the frame count, and that the ASC, candump and BLF copies of the
// same capture agree frame by frame.
class TestSyntheticSweep : public QObject
{
    Q_OBJECT

    static QString data(const QString &relative)
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + "/data/synthetic/" + relative;
    }

    static QJsonObject truth(const QString &folder)
    {
        QFile file(data(folder + "/truth.json"));
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    }

    static qint64 micros(const CANFrame &f)
    {
        return qint64(f.timeStamp().seconds()) * 1000000 + f.timeStamp().microSeconds();
    }

private slots:
    void frameCountsMatchTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("folder");
        QTest::addColumn<QString>("key");
        QTest::newRow("canfd asc") << "canfd/canfd.asc" << "canfd" << "frames";
        QTest::newRow("canfd candump") << "canfd/canfd_candump.log" << "canfd" << "frames";
        QTest::newRow("canfd blf") << "canfd/canfd.blf" << "canfd" << "frames";
        QTest::newRow("isotp asc") << "isotp/isotp_uds.asc" << "isotp" << "total_frames";
        QTest::newRow("isotp candump") << "isotp/isotp_uds_candump.log" << "isotp" << "total_frames";
        QTest::newRow("j1939 asc") << "j1939/j1939_transport.asc" << "j1939" << "total_frames";
        QTest::newRow("j1939 candump") << "j1939/j1939_transport_candump.log" << "j1939" << "total_frames";
        QTest::newRow("jitter asc") << "jitter/jitter.asc" << "jitter" << "frames";
        QTest::newRow("jitter candump") << "jitter/jitter_candump.log" << "jitter" << "frames";
        QTest::newRow("reverse asc") << "reverse/reverse.asc" << "reverse" << "frames";
        QTest::newRow("reverse candump") << "reverse/reverse_candump.log" << "reverse" << "frames";
    }
    void frameCountsMatchTruth()
    {
        QFETCH(QString, file);
        QFETCH(QString, folder);
        QFETCH(QString, key);
        const QJsonObject t = truth(folder);
        QVERIFY(t.contains(key));
        const LogReader::Result r = LogReader::readFile(data(file));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));
        QCOMPARE(r.frames.size(), t.value(key).toInt());
    }

    void copiesOfTheSameCaptureAgree_data()
    {
        QTest::addColumn<QString>("first");
        QTest::addColumn<QString>("second");
        QTest::newRow("canfd asc/candump") << "canfd/canfd.asc" << "canfd/canfd_candump.log";
        QTest::newRow("canfd asc/blf") << "canfd/canfd.asc" << "canfd/canfd.blf";
        QTest::newRow("isotp") << "isotp/isotp_uds.asc" << "isotp/isotp_uds_candump.log";
        QTest::newRow("j1939") << "j1939/j1939_transport.asc" << "j1939/j1939_transport_candump.log";
        QTest::newRow("jitter") << "jitter/jitter.asc" << "jitter/jitter_candump.log";
        QTest::newRow("reverse") << "reverse/reverse.asc" << "reverse/reverse_candump.log";
        QTest::newRow("errors") << "errors/errors.asc" << "errors/errors_candump.log";
        QTest::newRow("faults") << "faults/faults.asc" << "faults/faults_candump.log";
    }
    void copiesOfTheSameCaptureAgree()
    {
        QFETCH(QString, first);
        QFETCH(QString, second);
        const LogReader::Result a = LogReader::readFile(data(first));
        const LogReader::Result b = LogReader::readFile(data(second));
        QCOMPARE(a.frames.size(), b.frames.size());
        for (int i = 0; i < a.frames.size(); i++)
        {
            const CANFrame &x = a.frames[i];
            const CANFrame &y = b.frames[i];
            QVERIFY2(micros(x) == micros(y), qPrintable(QString("time of frame %1").arg(i)));
            QVERIFY2(x.frameId() == y.frameId(), qPrintable(QString("id of frame %1").arg(i)));
            QVERIFY2(x.hasExtendedFrameFormat() == y.hasExtendedFrameFormat(), qPrintable(QString("ext of frame %1").arg(i)));
            QVERIFY2(x.hasFlexibleDataRateFormat() == y.hasFlexibleDataRateFormat(), qPrintable(QString("fd of frame %1").arg(i)));
            // an ASC error frame has no data, a candump one carries eight zero bytes
            if (x.frameType() != QCanBusFrame::ErrorFrame)
                QVERIFY2(x.payload() == y.payload(), qPrintable(QString("data of frame %1").arg(i)));
            QVERIFY2(x.frameType() == y.frameType(), qPrintable(QString("type of frame %1").arg(i)));
        }
    }

    void errorFramesMatchTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "errors/errors.asc";
        QTest::newRow("candump") << "errors/errors_candump.log";
        QTest::newRow("blf") << "errors/errors.blf";
    }
    void errorFramesMatchTruth()
    {
        QFETCH(QString, file);
        const QJsonObject t = truth("errors");
        const LogReader::Result r = LogReader::readFile(data(file));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));

        // error frames, in the order they were logged, with the time of each
        QList<qint64> errorTimes;
        int normal = 0;
        for (const CANFrame &f : r.frames)
        {
            if (f.frameType() == QCanBusFrame::ErrorFrame) errorTimes.append(micros(f));
            else normal++;
        }
        QCOMPARE(normal, t.value("normal_frames").toInt());
        QCOMPARE(errorTimes.size(), t.value("error_frames").toInt());

        // every burst starts 0.5 ms after its start time and its frames are 1 ms apart
        QList<qint64> expected;
        const QJsonArray bursts = t.value("bursts").toArray();
        for (const QJsonValue &b : bursts)
        {
            const qint64 start = qRound64(b.toObject().value("start_s").toDouble() * 1000000.0) + 500;
            for (int i = 0; i < b.toObject().value("frames").toInt(); i++)
                expected.append(start + i * 1000);
        }
        QCOMPARE(errorTimes, expected);
    }

    void canFdListMatchesTruthInCandumpAndBlf_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("candump") << "canfd/canfd_candump.log";
        QTest::newRow("blf") << "canfd/canfd.blf";
    }
    void canFdListMatchesTruthInCandumpAndBlf()
    {
        QFETCH(QString, file);
        const QJsonObject t = truth("canfd");
        const LogReader::Result r = LogReader::readFile(data(file));
        const QJsonArray list = t.value("frame_list").toArray();
        QVERIFY(r.frames.size() >= list.size());
        for (int i = 0; i < list.size(); i++)
        {
            const QJsonArray row = list[i].toArray();
            const CANFrame &f = r.frames[i];
            QCOMPARE(micros(f), qRound64(row[0].toDouble() * 1e6));
            QCOMPARE(f.frameId(), quint32(row[2].toDouble()));
            QCOMPARE(f.hasExtendedFrameFormat(), row[3].toBool());
            QCOMPARE(f.hasFlexibleDataRateFormat(), row[4].toBool());
            QCOMPARE(f.payload().toHex(), row[6].toString().toLatin1());
        }
    }

    void canFdFlagTotalsMatchTruthInEveryFormat_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "canfd/canfd.asc";
        QTest::newRow("candump") << "canfd/canfd_candump.log";
        QTest::newRow("blf") << "canfd/canfd.blf";
    }
    void canFdFlagTotalsMatchTruthInEveryFormat()
    {
        QFETCH(QString, file);
        const QJsonObject t = truth("canfd");
        const LogReader::Result r = LogReader::readFile(data(file));
        int fd = 0, brs = 0, esi = 0, ext = 0;
        for (const CANFrame &f : r.frames)
        {
            if (f.hasExtendedFrameFormat()) ext++;
            if (!f.hasFlexibleDataRateFormat()) continue;
            fd++;
            if (f.hasBitrateSwitch()) brs++;
            if (f.hasErrorStateIndicator()) esi++;
        }
        QCOMPARE(fd, t.value("fd_frames").toInt());
        QCOMPARE(brs, t.value("brs_frames").toInt());
        QCOMPARE(esi, t.value("esi_frames").toInt());
        QCOMPARE(ext, t.value("extended_id_frames").toInt());
    }

    // The two recorders of merge/: their frame counts, the time of their first frame, the bus
    // each was recorded on, and the shared synchronisation frame at its time in each recorder.
    void mergeRecordersMatchTruth_data()
    {
        QTest::addColumn<QString>("recorder");
        QTest::addColumn<int>("bus");
        QTest::addColumn<qint64>("syncMicros");
        // the note in truth.json gives the sync time in each recorder's own clock
        QTest::newRow("a (trc)") << "recorder_a" << 1 << qint64(1000000);
        QTest::newRow("b (asc)") << "recorder_b" << 2 << qint64(750000);
    }
    void mergeRecordersMatchTruth()
    {
        QFETCH(QString, recorder);
        QFETCH(int, bus);
        QFETCH(qint64, syncMicros);
        const QJsonObject t = truth("merge").value(recorder).toObject();
        QVERIFY(!t.isEmpty());
        const LogReader::Result r = LogReader::readFile(data("merge/" + t.value("file").toString()));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));
        QCOMPARE(r.frames.size(), t.value("frames").toInt());
        QCOMPARE(micros(r.frames.first()), qRound64(t.value("first_frame_time").toDouble() * 1e6));

        QList<qint64> syncTimes;
        for (const CANFrame &f : r.frames)
        {
            QCOMPARE(f.bus, bus);
            if (f.frameId() != 0x7FF) continue;
            QCOMPARE(f.payload().toHex(), QByteArray("aa55000000000000"));
            syncTimes.append(micros(f));
        }
        QCOMPARE(syncTimes, QList<qint64>{syncMicros});

        // between them the two files hold every frame of the merge, with the sync frame twice
        const QJsonObject merged = truth("merge").value("merged").toObject();
        const QJsonObject all = truth("merge");
        QCOMPARE(all.value("recorder_a").toObject().value("frames").toInt()
                     + all.value("recorder_b").toObject().value("frames").toInt(),
                 merged.value("frames_with_both_sync_copies").toInt());
    }

    // faults/: the ASC and candump copies agree (checked above for other folders), and the
    // planted timing faults are where truth.json puts them: VehicleSpeed (0x200) is missing
    // for the dropout and EngineData (0x100) changes period at the drift time.
    void faultTimingMatchesTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "faults/faults.asc";
        QTest::newRow("candump") << "faults/faults_candump.log";
    }
    void faultTimingMatchesTruth()
    {
        QFETCH(QString, file);
        const LogReader::Result r = LogReader::readFile(data(file));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));

        QJsonObject dropout, drift;
        for (const QJsonValue &v : truth("faults").value("faults").toArray())
        {
            const QString type = v.toObject().value("type").toString();
            if (type == "dropout") dropout = v.toObject();
            if (type == "cycle_drift") drift = v.toObject();
        }
        QVERIFY(!dropout.isEmpty() && !drift.isEmpty());
        const qint64 gapFrom = qRound64(dropout.value("from_s").toDouble() * 1e6);
        const qint64 gapTo = qRound64(dropout.value("to_s").toDouble() * 1e6);
        const qint64 driftAt = qRound64(drift.value("from_s").toDouble() * 1e6);

        QList<qint64> speed, engine;
        for (const CANFrame &f : r.frames)
        {
            if (f.frameId() == 0x200) speed.append(micros(f));
            if (f.frameId() == 0x100) engine.append(micros(f));
        }
        QVERIFY(!speed.isEmpty() && !engine.isEmpty());

        // VehicleSpeed is sent every 20 ms except for one gap that spans the dropout
        int gaps = 0;
        for (int i = 1; i < speed.size(); i++)
        {
            QVERIFY2(speed[i] < gapFrom || speed[i] >= gapTo,
                     qPrintable(QString("0x200 inside the dropout at %1 us").arg(speed[i])));
            const qint64 step = speed[i] - speed[i - 1];
            if (step == 20000) continue;
            gaps++;
            QVERIFY(speed[i - 1] < gapFrom && speed[i - 1] >= gapFrom - 20000);
            QCOMPARE(speed[i], gapTo);
        }
        QCOMPARE(gaps, 1);

        // EngineData steps 10 ms before the drift and 12 ms after it
        for (int i = 1; i < engine.size(); i++)
        {
            const qint64 step = engine[i] - engine[i - 1];
            if (engine[i] <= driftAt) QCOMPARE(step, qint64(10000));
            else if (engine[i - 1] > driftAt) QCOMPARE(step, qint64(12000));
        }
    }
};

#endif // TST_SYNTHETICSWEEP_H
