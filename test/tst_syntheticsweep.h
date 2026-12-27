#ifndef TST_SYNTHETICSWEEP_H
#define TST_SYNTHETICSWEEP_H

#include <QtTest>
#include "ingest/logreader.h"
#include <algorithm>
#include <cmath>
#include <limits>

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
            QVERIFY2(x.hasBitrateSwitch() == y.hasBitrateSwitch(), qPrintable(QString("brs of frame %1").arg(i)));
            QVERIFY2(x.hasErrorStateIndicator() == y.hasErrorStateIndicator(), qPrintable(QString("esi of frame %1").arg(i)));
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

    // The first 50 frames of canfd/ are listed in full in truth.json, and the payload length of
    // all 400 is given. Channel 0 of the capture is bus 1 in the ASC and BLF files, which number
    // their channels from 1, and bus 0 (can0) in the candump file.
    void canFdListMatchesTruthInEveryFormat_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<int>("busOffset");
        QTest::newRow("asc") << "canfd/canfd.asc" << 1;
        QTest::newRow("candump") << "canfd/canfd_candump.log" << 0;
        QTest::newRow("blf") << "canfd/canfd.blf" << 1;
    }
    void canFdListMatchesTruthInEveryFormat()
    {
        QFETCH(QString, file);
        QFETCH(int, busOffset);
        const QJsonObject t = truth("canfd");
        const LogReader::Result r = LogReader::readFile(data(file));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));
        const QJsonArray list = t.value("frame_list").toArray();
        QCOMPARE(list.size(), 50);
        QVERIFY(r.frames.size() >= list.size());
        for (int i = 0; i < list.size(); i++)
        {
            const QJsonArray row = list[i].toArray();
            const CANFrame &f = r.frames[i];
            QCOMPARE(micros(f), qRound64(row[0].toDouble() * 1e6));
            QCOMPARE(f.bus, row[1].toInt() + busOffset);
            QCOMPARE(f.frameId(), quint32(row[2].toDouble()));
            QCOMPARE(f.hasExtendedFrameFormat(), row[3].toBool());
            QCOMPARE(f.hasFlexibleDataRateFormat(), row[4].toBool());
            QCOMPARE(f.frameType() == QCanBusFrame::ErrorFrame, row[5].toBool());
            QCOMPARE(f.payload().toHex(), row[6].toString().toLatin1());
        }

        const QJsonArray lengths = t.value("payload_lengths").toArray();
        QCOMPARE(lengths.size(), t.value("frames").toInt());
        QCOMPARE(r.frames.size(), lengths.size());
        for (int i = 0; i < lengths.size(); i++)
        {
            const CANFrame &f = r.frames[i];
            QVERIFY2(f.payload().size() == lengths[i].toInt(),
                     qPrintable(QString("frame %1 has %2 bytes, truth says %3")
                                    .arg(i).arg(f.payload().size()).arg(lengths[i].toInt())));
            QCOMPARE(f.bus, busOffset);
            // a payload over 8 bytes can only be carried by a CAN FD frame
            if (f.payload().size() > 8) QVERIFY(f.hasFlexibleDataRateFormat());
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

    // jitter/: the intervals between the frames read back give the minimum, maximum, mean and
    // population standard deviation stated in truth.json, which were worked out from the stored
    // six-decimal times. A reader that loses or shifts the microseconds changes these figures.
    void jitterIntervalsMatchTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "jitter/jitter.asc";
        QTest::newRow("candump") << "jitter/jitter_candump.log";
    }
    void jitterIntervalsMatchTruth()
    {
        QFETCH(QString, file);
        const QJsonObject t = truth("jitter");
        const LogReader::Result r = LogReader::readFile(data(file));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));
        QCOMPARE(r.frames.size(), t.value("frames").toInt());

        QList<qint64> steps;
        for (int i = 1; i < r.frames.size(); i++)
        {
            QCOMPARE(r.frames[i].frameId(), uint(t.value("id").toInt()));
            steps.append(micros(r.frames[i]) - micros(r.frames[i - 1]));
        }
        const qint64 shortest = *std::min_element(steps.begin(), steps.end());
        const qint64 longest = *std::max_element(steps.begin(), steps.end());
        QCOMPARE(shortest, qRound64(t.value("interval_min_s").toDouble() * 1e6));
        QCOMPARE(longest, qRound64(t.value("interval_max_s").toDouble() * 1e6));

        double sum = 0;
        for (qint64 s : steps) sum += double(s);
        const double mean = sum / steps.size();
        double squares = 0;
        for (qint64 s : steps) squares += (double(s) - mean) * (double(s) - mean);
        const double spread = std::sqrt(squares / steps.size());
        // truth.json gives both figures in seconds to six decimals, so compare whole microseconds
        QCOMPARE(qRound64(mean), qRound64(t.value("interval_mean_s").toDouble() * 1e6));
        QCOMPARE(qRound64(spread), qRound64(t.value("interval_std_s").toDouble() * 1e6));
    }

    // reverse/: each message is sent every cycle_ms, and its bytes read back with the layout
    // truth.json describes: the CRC-8 of 0x210 and the sum of 0x220 in byte 7, their counters
    // stepping by one per frame, and the constant and slowly toggling bytes of 0x230.
    void reverseLayoutMatchesTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "reverse/reverse.asc";
        QTest::newRow("candump") << "reverse/reverse_candump.log";
    }
    void reverseLayoutMatchesTruth()
    {
        QFETCH(QString, file);
        const QJsonObject t = truth("reverse");
        const LogReader::Result r = LogReader::readFile(data(file));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));
        QCOMPARE(r.frames.size(), t.value("frames").toInt());

        QMap<uint, QList<CANFrame>> byId;
        for (const CANFrame &f : r.frames) byId[f.frameId()].append(f);
        QCOMPARE(byId.keys(), (QList<uint>{0x210, 0x220, 0x230}));
        const qint64 cycle = t.value("cycle_ms").toInt() * 1000;
        for (const QList<CANFrame> &frames : byId)
        {
            QCOMPARE(frames.size(), r.frames.size() / 3);
            for (int i = 1; i < frames.size(); i++)
                QCOMPARE(micros(frames[i]) - micros(frames[i - 1]), cycle);
        }

        // CRC-8 SAE J1850: polynomial 0x1D, initial 0xFF, final xor 0xFF, over bytes 0 to 6
        auto crc8 = [](const QByteArray &d) {
            quint8 c = 0xFF;
            for (int i = 0; i < 7; i++)
            {
                c ^= quint8(d[i]);
                for (int b = 0; b < 8; b++) c = (c & 0x80) ? quint8((c << 1) ^ 0x1D) : quint8(c << 1);
            }
            return quint8(c ^ 0xFF);
        };
        const QList<CANFrame> &powertrain = byId[0x210];
        for (int i = 0; i < powertrain.size(); i++)
        {
            const QByteArray d = powertrain[i].payload();
            QCOMPARE(d.size(), 8);
            QVERIFY2(quint8(d[7]) == crc8(d), qPrintable(QString("CRC of 0x210 frame %1").arg(i)));
            // counter in bits 20 to 23, the high nibble of byte 2
            QCOMPARE((quint8(d[2]) >> 4), i % 16);
        }

        const QList<CANFrame> &hydraulics = byId[0x220];
        for (int i = 0; i < hydraulics.size(); i++)
        {
            const QByteArray d = hydraulics[i].payload();
            QCOMPARE(d.size(), 8);
            int sum = 0;
            for (int b = 0; b < 7; b++) sum += quint8(d[b]);
            QVERIFY2(quint8(d[7]) == quint8(sum % 256), qPrintable(QString("sum of 0x220 frame %1").arg(i)));
            QCOMPARE((quint8(d[6]) >> 4), i % 16);
        }

        const QJsonObject unknown = t.value("messages").toObject().value("0x230").toObject();
        const int toggleByte = unknown.value("slow_toggle_byte").toObject().value("byte").toInt();
        const int period = unknown.value("slow_toggle_byte").toObject().value("period_frames").toInt();
        QVERIFY(period > 0);
        const QList<CANFrame> &other = byId[0x230];
        QList<int> changes;
        for (int i = 0; i < other.size(); i++)
        {
            const QByteArray d = other[i].payload();
            QCOMPARE(d.size(), 8);
            QCOMPARE(quint8(d[0]), quint8(0xA5));
            QCOMPARE(quint8(d[1]), quint8(0x00));
            for (int b = 4; b < 8; b++) QCOMPARE(quint8(d[b]), quint8(0x00));
            if (i > 0 && d[toggleByte] != other[i - 1].payload()[toggleByte]) changes.append(i);
        }
        QVERIFY(!changes.isEmpty());
        for (int k = 0; k < changes.size(); k++) QCOMPARE(changes[k], (k + 1) * period);
    }

    // isotp/: every frame of the five UDS transfers reads back with the bytes truth.json
    // lists. Each request is a single frame on request_id at its start time; each response
    // starts 10 ms later on response_id, as a single frame or as a first frame answered by a
    // flow control 0.5 ms after it and followed by consecutive frames 1 ms apart. The test
    // takes the frames apart itself, so it checks the reader and not an ISO-TP decoder.
    // The rest is the background 0x1A0 frame, every 100 ms with its counter in byte 0.
    void isotpTransfersMatchTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "isotp/isotp_uds.asc";
        QTest::newRow("candump") << "isotp/isotp_uds_candump.log";
    }
    void isotpTransfersMatchTruth()
    {
        QFETCH(QString, file);
        const QJsonObject t = truth("isotp");
        const LogReader::Result r = LogReader::readFile(data(file));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));
        QCOMPARE(r.frames.size(), t.value("total_frames").toInt());

        const uint requestId = uint(t.value("request_id").toInt());
        const uint responseId = uint(t.value("response_id").toInt());
        QList<CANFrame> requests, responses, background;
        for (const CANFrame &f : r.frames)
        {
            QVERIFY(!f.hasExtendedFrameFormat());
            QCOMPARE(f.payload().size(), 8);
            if (f.frameId() == requestId) requests.append(f);
            else if (f.frameId() == responseId) responses.append(f);
            else background.append(f);
        }

        for (int i = 0; i < background.size(); i++)
        {
            QCOMPARE(background[i].frameId(), 0x1A0u);
            QCOMPARE(micros(background[i]), qint64(i) * 100000);
            QCOMPARE(background[i].payload(), QByteArray(1, char(i)) + QByteArray(7, '\0'));
        }

        const QJsonArray transfers = t.value("transfers").toArray();
        QVERIFY(!transfers.isEmpty());
        int usedRequests = 0, usedResponses = 0;
        for (int n = 0; n < transfers.size(); n++)
        {
            const QJsonObject x = transfers[n].toObject();
            const QString name = x.value("name").toString();
            const qint64 start = qRound64(x.value("start_time").toDouble() * 1000000.0);
            const qint64 end = n + 1 < transfers.size()
                ? qRound64(transfers[n + 1].toObject().value("start_time").toDouble() * 1000000.0)
                : std::numeric_limits<qint64>::max();
            const QByteArray request = QByteArray::fromHex(x.value("request_hex").toString().toLatin1());
            const QByteArray response = QByteArray::fromHex(x.value("response_hex").toString().toLatin1());
            const QString status = x.value("status").toString();

            QList<CANFrame> req, rsp;
            for (const CANFrame &f : requests) if (micros(f) >= start && micros(f) < end) req.append(f);
            for (const CANFrame &f : responses) if (micros(f) >= start && micros(f) < end) rsp.append(f);
            usedRequests += req.size();
            usedResponses += rsp.size();

            // the request, a single frame padded with zeros
            QVERIFY2(!req.isEmpty() && micros(req[0]) == start, qPrintable(name + ": request time"));
            QByteArray single = QByteArray(1, char(request.size())) + request;
            single.append(QByteArray(8 - single.size(), '\0'));
            QVERIFY2(req[0].payload() == single, qPrintable(name + ": request bytes"));

            QVERIFY2(!rsp.isEmpty() && micros(rsp[0]) == start + 10000, qPrintable(name + ": response time"));
            const QByteArray head = rsp[0].payload();
            if ((quint8(head[0]) >> 4) == 0)
            {
                // a single-frame response, and no flow control
                QCOMPARE(rsp.size(), 1);
                QCOMPARE(req.size(), 1);
                QCOMPARE(int(quint8(head[0])), response.size());
                QVERIFY2(head.mid(1, response.size()) == response, qPrintable(name + ": response bytes"));
                QCOMPARE(status, QString("complete"));
                continue;
            }

            // first frame: length in 12 bits, then 6 bytes; flow control "clear to send"
            QCOMPARE(quint8(head[0]) >> 4, 1);
            const int length = ((quint8(head[0]) & 0x0F) << 8) | quint8(head[1]);
            QCOMPARE(length, response.size());
            QCOMPARE(req.size(), 2);
            QCOMPARE(micros(req[1]), start + 10500);
            QCOMPARE(req[1].payload(), QByteArray(1, char(0x30)) + QByteArray(7, '\0'));

            QByteArray received = head.mid(2);
            QList<int> sequence;
            for (int k = 1; k < rsp.size(); k++)
            {
                const QByteArray d = rsp[k].payload();
                QCOMPARE(quint8(d[0]) >> 4, 2);
                QCOMPARE(micros(rsp[k]), start + 10000 + qint64(k) * 1000);
                sequence.append(quint8(d[0]) & 0x0F);
                received.append(d.mid(1));
            }
            bool inOrder = true;
            for (int k = 0; k < sequence.size(); k++) inOrder = inOrder && sequence[k] == ((k + 1) & 0x0F);

            if (status == "complete")
            {
                QVERIFY2(inOrder, qPrintable(name + ": sequence"));
                QCOMPARE(rsp.size(), 1 + (length - 6 + 6) / 7);
                QVERIFY2(received.left(length) == response, qPrintable(name + ": response bytes"));
                QVERIFY2(received.mid(length) == QByteArray(received.size() - length, '\0'), qPrintable(name + ": padding"));
            }
            else if (status == "incomplete")
            {
                // frames in order, but too few of them: the bytes read are the start of the response
                QVERIFY2(inOrder, qPrintable(name + ": sequence"));
                QVERIFY2(received.size() < length, qPrintable(name + ": should be short"));
                QVERIFY2(response.startsWith(received), qPrintable(name + ": response bytes"));
            }
            else
            {
                // enough frames, with the sequence numbers out of order
                QCOMPARE(status, QString("corrupted"));
                QVERIFY2(!inOrder, qPrintable(name + ": sequence should be out of order"));
                QVERIFY2(received.size() >= length, qPrintable(name + ": should not be short"));
                QVERIFY2(response.startsWith(received.left(13)), qPrintable(name + ": first bytes"));
            }
        }
        // every request and response frame belongs to one of the listed transfers
        QCOMPARE(usedRequests, requests.size());
        QCOMPARE(usedResponses, responses.size());
    }

    // j1939/: every frame of the six transport transfers in truth.json reads back where the
    // J1939 transport protocol puts it. A broadcast (BAM) is an announce on PGN 0xEC00 to 0xFF
    // and data packets on 0xEB00 every 50 ms after it; a request to send (RTS) is answered by
    // a clear to send 10 ms later, then data packets 5 ms apart from 10 ms after that and an
    // end of message acknowledgement. Every frame has priority 7, the payload is padded with
    // 0xFF to whole packets, and the announce carries the length, packet count and PGN. The
    // test takes the frames apart itself, so it checks the reader and not a J1939 decoder.
    // The rest is the EEC1-like frame (PGN 0xF004, priority 3, source 0) every 10 ms with the
    // engine speed in bytes 3 and 4 at 0.125 rpm per bit, as the generator writes it.
    void j1939TransfersMatchTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "j1939/j1939_transport.asc";
        QTest::newRow("candump") << "j1939/j1939_transport_candump.log";
    }
    void j1939TransfersMatchTruth()
    {
        QFETCH(QString, file);
        const QJsonObject t = truth("j1939");
        const LogReader::Result r = LogReader::readFile(data(file));
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));
        QCOMPARE(r.frames.size(), t.value("total_frames").toInt());

        // 29-bit id: priority in bits 26-28, PDU format in 16-23, PDU specific in 8-15, source in 0-7
        auto jid = [](uint pri, uint pf, uint ps, uint sa) { return (pri << 26) | (pf << 16) | (ps << 8) | sa; };
        QList<CANFrame> transport, background;
        for (const CANFrame &f : r.frames)
        {
            QVERIFY(f.hasExtendedFrameFormat());
            QCOMPARE(f.payload().size(), 8);
            const uint pf = (f.frameId() >> 16) & 0xFF;
            if (pf == 0xEC || pf == 0xEB) transport.append(f);
            else background.append(f);
        }

        QCOMPARE(background.size(), 1000);
        for (int i = 0; i < background.size(); i++)
        {
            const double secs = i / 100.0;
            const int rpm = int((2000 + 500 * std::sin(2 * M_PI * secs / 10)) / 0.125);
            QByteArray expected(8, char(0xFF));
            expected[3] = char(rpm & 0xFF);
            expected[4] = char(rpm >> 8);
            QCOMPARE(background[i].frameId(), jid(3, 0xF0, 0x04, 0x00));
            QCOMPARE(micros(background[i]), qint64(i) * 10000);
            QVERIFY2(background[i].payload() == expected, qPrintable(QString("EEC1 frame %1").arg(i)));
        }

        const QJsonArray transfers = t.value("transfers").toArray();
        QCOMPARE(transfers.size(), 6);
        int used = 0;
        for (int n = 0; n < transfers.size(); n++)
        {
            const QJsonObject x = transfers[n].toObject();
            const QString name = x.value("name").toString();
            const QString mode = x.value("mode").toString();
            const QString status = x.value("status").toString();
            const qint64 start = qRound64(x.value("start_time").toDouble() * 1000000.0);
            const qint64 end = n + 1 < transfers.size()
                ? qRound64(transfers[n + 1].toObject().value("start_time").toDouble() * 1000000.0)
                : std::numeric_limits<qint64>::max();
            const uint sa = uint(x.value("source").toInt());
            const uint da = uint(x.value("destination").toInt());
            const uint pgn = uint(x.value("pgn").toInt());
            const int length = x.value("length").toInt();
            const int packets = (length + 6) / 7;
            QByteArray payload = QByteArray::fromHex(x.value("payload_hex").toString().toLatin1());
            QCOMPARE(payload.size(), status == "aborted" ? 0 : length);
            payload.append(QByteArray(packets * 7 - payload.size(), char(0xFF)));

            QList<CANFrame> frames;
            for (const CANFrame &f : transport) if (micros(f) >= start && micros(f) < end) frames.append(f);
            used += frames.size();
            QVERIFY2(!frames.isEmpty(), qPrintable(name + ": no frames"));

            // connection management: an announce, request to send or end of message holds the
            // length, packet count and 0xFF; a clear to send holds the packet count, the next
            // packet and two 0xFF. All end with the PGN, low byte first.
            QByteArray pgnBytes;
            pgnBytes.append(char(pgn & 0xFF)).append(char((pgn >> 8) & 0xFF)).append(char((pgn >> 16) & 0xFF));
            auto cm = [&](int control) {
                QByteArray d;
                d.append(char(control)).append(char(length & 0xFF)).append(char(length >> 8));
                return d.append(char(packets)).append(char(0xFF)).append(pgnBytes);
            };
            QByteArray clearToSend;
            clearToSend.append(char(17)).append(char(packets)).append(char(1));
            clearToSend.append(char(0xFF)).append(char(0xFF)).append(pgnBytes);
            const uint to = mode == "bam" ? 0xFF : da;
            QCOMPARE(frames[0].frameId(), jid(7, 0xEC, to, sa));
            QCOMPARE(micros(frames[0]), start);
            QVERIFY2(frames[0].payload() == cm(mode == "bam" ? 32 : 16), qPrintable(name + ": announce bytes"));

            if (status == "aborted")
            {
                // a request to send that is never answered
                QCOMPARE(mode, QString("rts"));
                QCOMPARE(frames.size(), 1);
                continue;
            }

            int first = 1;
            qint64 dataStart = start + 50000, step = 50000;
            if (mode == "rts")
            {
                // clear to send all packets from packet 1, sent by the destination
                QVERIFY(frames.size() >= 2);
                QCOMPARE(frames[1].frameId(), jid(7, 0xEC, sa, da));
                QCOMPARE(micros(frames[1]), start + 10000);
                QVERIFY2(frames[1].payload() == clearToSend, qPrintable(name + ": clear to send bytes"));
                first = 2;
                dataStart = start + 20000;
                step = 5000;
            }

            QList<int> sequence;
            for (int k = first; k < frames.size(); k++)
            {
                const QByteArray d = frames[k].payload();
                if (((frames[k].frameId() >> 16) & 0xFF) == 0xEC) break;
                QCOMPARE(frames[k].frameId(), jid(7, 0xEB, to, sa));
                const int s = quint8(d[0]);
                QVERIFY2(s >= 1 && s <= packets, qPrintable(name + ": sequence number"));
                // each packet holds the seven payload bytes of its own sequence number
                QVERIFY2(d.mid(1) == payload.mid((s - 1) * 7, 7), qPrintable(name + QString(": packet %1 bytes").arg(s)));
                sequence.append(s);
            }
            const int dataFrames = sequence.size();
            QList<int> sorted = sequence;
            std::sort(sorted.begin(), sorted.end());
            const bool inOrder = sorted == sequence;

            // packets sit on the data grid: by sequence number when in order (a dropped packet
            // leaves a gap), by position when they were sent out of order
            for (int k = 0; k < dataFrames; k++)
            {
                const int slot = inOrder ? sequence[k] : k + 1;
                QCOMPARE(micros(frames[first + k]), dataStart + qint64(slot - 1) * step);
            }

            if (status == "complete")
            {
                QVERIFY2(inOrder && dataFrames == packets, qPrintable(name + ": packets"));
                QByteArray received;
                for (int k = 0; k < dataFrames; k++) received.append(frames[first + k].payload().mid(1));
                QVERIFY2(received == payload, qPrintable(name + ": payload"));
            }
            else if (status == "incomplete")
            {
                QVERIFY2(inOrder && dataFrames < packets, qPrintable(name + ": should be short"));
            }
            else
            {
                QCOMPARE(status, QString("corrupted"));
                QVERIFY2(!inOrder, qPrintable(name + ": should be out of order"));
                QCOMPARE(dataFrames, packets);
            }

            if (mode == "rts")
            {
                // the destination acknowledges the whole message after the last packet
                QCOMPARE(frames.size(), first + dataFrames + 1);
                const CANFrame &eom = frames.last();
                QCOMPARE(eom.frameId(), jid(7, 0xEC, sa, da));
                QCOMPARE(micros(eom), dataStart + qint64(packets) * step);
                QVERIFY2(eom.payload() == cm(19), qPrintable(name + ": end of message bytes"));
            }
            else
            {
                QCOMPARE(frames.size(), first + dataFrames);
            }
        }
        // every transport frame belongs to one of the listed transfers
        QCOMPARE(used, transport.size());
    }
};

#endif // TST_SYNTHETICSWEEP_H
