#ifndef TST_LEGACYBUS_H
#define TST_LEGACYBUS_H

#include <QtTest>
#include "framefileio.h"
#include "ingest/ascparser.h"
#include "ingest/candumpparser.h"
#include "ingest/trcparser.h"
#include "ingest/gvretparser.h"
#include "ingest/logreader.h"

// The new parsers must give every frame the same bus number and time stamp as the readers
// that SavvyCAN already uses, so that databases, filters and saved projects that refer to
// a bus keep working and the frame list shows the same times. SavvyCAN keeps the whole
// time in microSeconds() and leaves seconds() at zero. Each test loads the same file both
// ways and compares frame by frame.
class TestLegacyBus : public QObject
{
    Q_OBJECT

    static QString data(const QString &name)
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath() + "/data/synthetic/" + name;
    }

    static void compareFrames(const QVector<CANFrame> &legacy, const QVector<CANFrame> &parsed)
    {
        QVERIFY(!legacy.isEmpty());
        QCOMPARE(parsed.size(), legacy.size());
        for (int i = 0; i < legacy.size(); i++)
        {
            if (parsed[i].bus != legacy[i].bus || parsed[i].frameId() != legacy[i].frameId())
                QFAIL(qPrintable(QString("frame %1: bus %2 id %3, legacy bus %4 id %5")
                    .arg(i).arg(parsed[i].bus).arg(parsed[i].frameId())
                    .arg(legacy[i].bus).arg(legacy[i].frameId())));
            if (parsed[i].timeStamp().seconds() != 0
                || parsed[i].timeStamp().microSeconds() != legacy[i].timeStamp().microSeconds())
                QFAIL(qPrintable(QString("frame %1: time %2 s %3 us, legacy %4 us")
                    .arg(i).arg(parsed[i].timeStamp().seconds())
                    .arg(parsed[i].timeStamp().microSeconds())
                    .arg(legacy[i].timeStamp().microSeconds())));
        }
    }

private slots:
    void ascKeepsChannelNumberAsBus()
    {
        QVector<CANFrame> legacy;
        QVERIFY(FrameFileIO::loadCanalyzerASC(data("classic/sample.asc"), &legacy));
        const AscParser::Result parsed = AscParser::parseFile(data("classic/sample.asc"));
        QVERIFY(parsed.errors.isEmpty());
        compareFrames(legacy, parsed.frames);
        // channels 1 to 3 in the file are buses 1 to 3, not 0 to 2
        QCOMPARE(parsed.frames[0].bus, 1);
    }

    void candumpKeepsInterfaceNumberAsBus()
    {
        QVector<CANFrame> legacy;
        QVERIFY(FrameFileIO::loadCanDumpFile(data("classic/sample_candump.log"), &legacy));
        const CandumpParser::Result parsed = CandumpParser::parseFile(data("classic/sample_candump.log"));
        QVERIFY(parsed.errors.isEmpty());
        compareFrames(legacy, parsed.frames);
        // can0, can1, can2 are buses 0, 1, 2
        QCOMPARE(parsed.frames[0].bus, 0);
    }

    void trcKeepsBusColumn()
    {
        QVector<CANFrame> legacy;
        QVERIFY(FrameFileIO::loadPCANFile(data("classic/sample_channel1.trc"), &legacy));
        const TrcParser::Result parsed = TrcParser::parseFile(data("classic/sample_channel1.trc"));
        QVERIFY(parsed.errors.isEmpty());
        compareFrames(legacy, parsed.frames);
        QCOMPARE(parsed.frames[0].bus, 1);
    }

    void gvretCsvKeepsBusColumn()
    {
        const QByteArray csv =
            "Time Stamp,ID,Extended,Dir,Bus,LEN,D1,D2,D3,D4,D5,D6,D7,D8\n"
            "1000,00000100,false,Rx,0,2,01,02,\n"
            "2000,18FEF100,true,Rx,1,1,AA,\n"
            "3000,00000200,false,Tx,2,1,BB,\n"
            "4000,00000100,false,Rx,5,0,\n";
        QTemporaryFile file;
        QVERIFY(file.open());
        file.write(csv);
        file.flush();

        QVector<CANFrame> legacy;
        QVERIFY(FrameFileIO::loadNativeCSVFile(file.fileName(), &legacy));
        const GvretParser::Result parsed = GvretParser::parseData(csv);
        QVERIFY(parsed.errors.isEmpty());
        compareFrames(legacy, parsed.frames);
        QCOMPARE(parsed.frames[3].bus, 5);
    }
    // Every generated log, read by the older reader for its format and by LogReader: the same
    // frames on the same bus, with the same id, frame type and time to the microsecond.
    void olderReadersAgreeOnEveryGeneratedLog_data()
    {
        QTest::addColumn<QString>("file");
        const QStringList asc = {"classic/sample.asc", "canfd/canfd.asc", "errors/errors.asc",
                                 "faults/faults.asc",
                                 "isotp/isotp_uds.asc",
                                 "j1939/j1939_transport.asc", "jitter/jitter.asc",
                                 "reverse/reverse.asc", "merge/recorder_b.asc"};
        const QStringList candump = {"classic/sample_candump.log", "canfd/canfd_candump.log",
                                     "errors/errors_candump.log", "faults/faults_candump.log",
                                     "isotp/isotp_uds_candump.log",
                                     "j1939/j1939_transport_candump.log",
                                     "jitter/jitter_candump.log", "reverse/reverse_candump.log",
                                     "malformed/out_of_order.log", "malformed/wrong_extension.dat"};
        const QStringList trc = {"classic/sample_channel1.trc", "merge/recorder_a.trc"};
        const QStringList blf = {"classic/sample.blf", "classic/sample_uncompressed.blf",
                                 "canfd/canfd.blf", "errors/errors.blf"};
        for (const QStringList *list : {&asc, &candump, &trc, &blf})
            for (const QString &f : *list) QTest::newRow(qPrintable(f)) << f;
    }
    void olderReadersAgreeOnEveryGeneratedLog()
    {
        QFETCH(QString, file);
        const LogReader::Result parsed = LogReader::readFile(data(file));
        QVERIFY(parsed.opened && parsed.recognised);
        QVERIFY2(parsed.problems.isEmpty(), qPrintable(parsed.problemSummary()));

        QVector<CANFrame> legacy;
        bool ok = false;
        switch (parsed.format)
        {
        case LogFormat::Asc: ok = FrameFileIO::loadCanalyzerASC(data(file), &legacy); break;
        case LogFormat::Candump: ok = FrameFileIO::loadCanDumpFile(data(file), &legacy); break;
        case LogFormat::Trc: ok = FrameFileIO::loadPCANFile(data(file), &legacy); break;
        case LogFormat::Blf: ok = FrameFileIO::loadCanalyzerBLF(data(file), &legacy); break;
        default: QFAIL(qPrintable(parsed.formatMessage()));
        }
        QVERIFY(ok);
        compareFrames(legacy, parsed.frames);
        if (QTest::currentTestFailed()) return;
        for (int i = 0; i < legacy.size(); i++)
        {
            const CANFrame &a = parsed.frames[i];
            const CANFrame &b = legacy[i];
            const QString what = QString("frame %1 (id %2): ").arg(i).arg(a.frameId(), 0, 16);
            QVERIFY2(a.frameType() == b.frameType(), qPrintable(what + "frame type"));
            QVERIFY2(a.hasExtendedFrameFormat() == b.hasExtendedFrameFormat(), qPrintable(what + "extended"));
            QVERIFY2(a.hasFlexibleDataRateFormat() == b.hasFlexibleDataRateFormat(), qPrintable(what + "CAN FD"));
            QVERIFY2(a.hasBitrateSwitch() == b.hasBitrateSwitch(), qPrintable(what + "bit rate switch"));
            QVERIFY2(a.hasErrorStateIndicator() == b.hasErrorStateIndicator(), qPrintable(what + "error state"));
            QVERIFY2(a.isReceived == b.isReceived, qPrintable(what + "direction"));
            QVERIFY2(a.payload() == b.payload(), qPrintable(what + "data " + a.payload().toHex()
                                                              + ", legacy " + b.payload().toHex()));
        }
    }
};

#endif // TST_LEGACYBUS_H
