#ifndef TST_ASCPARSER_H
#define TST_ASCPARSER_H

#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "ingest/ascparser.h"

class TestAscParser : public QObject
{
    Q_OBJECT

    static QString data(const QString &relative)
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + "/data/synthetic/" + relative;
    }

    static QJsonObject json(const QString &relative)
    {
        QFile file(data(relative));
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    }

private slots:
    void badLinesAreNumbered()
    {
        const QJsonObject truth = json("malformed/truth.json").value("bad_lines.asc").toObject();
        const AscParser::Result result = AscParser::parseFile(data("malformed/bad_lines.asc"));
        QVERIFY(result.opened);
        QCOMPARE(result.frames.size(), truth.value("valid_frames").toInt());

        const QJsonArray lines = truth.value("bad_line_numbers").toArray();
        const QJsonArray problems = truth.value("problems").toArray();
        QCOMPARE(result.errors.size(), lines.size());
        for (int i = 0; i < lines.size(); i++)
        {
            QCOMPARE(result.errors[i].line, lines[i].toInt());
            QVERIFY2(result.errors[i].message == problems[i].toString(),
                     qPrintable(result.errors[i].message + " vs " + problems[i].toString()));
        }
    }

    void headerOnlyHasNoFramesAndNoErrors()
    {
        const AscParser::Result result = AscParser::parseFile(data("malformed/header_only.asc"));
        QVERIFY(result.opened);
        QCOMPARE(result.frames.size(), 0);
        QVERIFY(result.errors.isEmpty());
    }

    void classicFramesReadBackPerChannel()
    {
        const QJsonObject perChannel = json("classic/truth.json").value("frames_per_channel").toObject();
        const AscParser::Result result = AscParser::parseFile(data("classic/sample.asc"));
        QVERIFY(result.errors.isEmpty());
        QMap<int, int> counts;
        for (const CANFrame &frame : result.frames) counts[frame.bus]++;
        int expected = 0;
        for (const QString &key : perChannel.keys())
        {
            QCOMPARE(counts.value(key.toInt()), perChannel.value(key).toInt());
            expected += perChannel.value(key).toInt();
        }
        QCOMPARE(result.frames.size(), expected);
    }

    void canFdFlagsReadBack()
    {
        const QJsonObject truth = json("canfd/truth.json");
        const AscParser::Result result = AscParser::parseFile(data("canfd/canfd.asc"));
        QVERIFY(result.errors.isEmpty());
        QCOMPARE(result.frames.size(), truth.value("frames").toInt());

        int fd = 0, brs = 0, esi = 0, extended = 0;
        for (const CANFrame &frame : result.frames)
        {
            if (frame.hasExtendedFrameFormat()) extended++;
            if (!frame.hasFlexibleDataRateFormat()) continue;
            fd++;
            if (frame.hasBitrateSwitch()) brs++;
            if (frame.hasErrorStateIndicator()) esi++;
        }
        QCOMPARE(fd, truth.value("fd_frames").toInt());
        QCOMPARE(brs, truth.value("brs_frames").toInt());
        QCOMPARE(esi, truth.value("esi_frames").toInt());
        QCOMPARE(extended, truth.value("extended_id_frames").toInt());

        const QJsonArray list = truth.value("frame_list").toArray();
        for (int i = 0; i < list.size(); i++)
        {
            const QJsonArray row = list[i].toArray();
            const CANFrame &frame = result.frames[i];
            QCOMPARE(qint64(frame.timeStamp().seconds()) * 1000000 + frame.timeStamp().microSeconds(),
                     qRound64(row[0].toDouble() * 1e6));
            QCOMPARE(frame.frameId(), quint32(row[2].toDouble()));
            QCOMPARE(frame.hasExtendedFrameFormat(), row[3].toBool());
            QCOMPARE(frame.payload().toHex(), row[6].toString().toLatin1());
        }
    }

    void canFdSymbolicNameIsSkipped()
    {
        // canfd.asc with a symbolic name written after every CAN FD id, as Vector tools
        // do when a database is loaded, must still read back to its truth file
        QFile file(data("canfd/canfd.asc"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QString text = QString::fromLatin1(file.readAll());
        const QRegularExpression fdId("( CANFD +\\d+ +[RT]x +[0-9A-F]+x?)");
        const int named = text.count(fdId);
        text.replace(fdId, "\\1  EngineData_1");

        const QJsonObject truth = json("canfd/truth.json");
        QCOMPARE(named, truth.value("fd_frames").toInt());
        const AscParser::Result result = AscParser::parseData(text.toLatin1());
        QVERIFY(result.errors.isEmpty());
        QCOMPARE(result.frames.size(), truth.value("frames").toInt());

        int brs = 0, esi = 0;
        for (const CANFrame &frame : result.frames)
        {
            if (frame.hasBitrateSwitch()) brs++;
            if (frame.hasErrorStateIndicator()) esi++;
        }
        QCOMPARE(brs, truth.value("brs_frames").toInt());
        QCOMPARE(esi, truth.value("esi_frames").toInt());

        const QJsonArray list = truth.value("frame_list").toArray();
        for (int i = 0; i < list.size(); i++)
        {
            const QJsonArray row = list[i].toArray();
            QCOMPARE(result.frames[i].frameId(), quint32(row[2].toDouble()));
            QCOMPARE(result.frames[i].payload().toHex(), row[6].toString().toLatin1());
        }
    }

    void canFdSymbolicNameWithoutFlagsIsBad()
    {
        const AscParser::Result result = AscParser::parseData(
            " 0.000000 CANFD 1 Rx 301 EngineData 0 x 8 8 01 02 03 04 05 06 07 08\n");
        QVERIFY(result.frames.isEmpty());
        QCOMPARE(result.errors.size(), 1);
        QCOMPARE(result.errors[0].line, 1);
        QCOMPARE(result.errors[0].message, QString("no structure"));
    }

    void longIdWithoutMarkIsExtended()
    {
        const AscParser::Result result = AscParser::parseData(
            " 0.001000 1 18DA0000 Rx d 1 AA\n"
            " 0.002000 CANFD 1 Rx 800 0 0 1 1 BB\n"
            " 0.003000 1 7FF Rx d 1 CC\n"
            " 0.004000 1 123x Rx d 1 DD\n");
        QVERIFY(result.errors.isEmpty());
        QCOMPARE(result.frames.size(), 4);
        QVERIFY(result.frames[0].hasExtendedFrameFormat());
        QCOMPARE(result.frames[0].frameId(), quint32(0x18DA0000));
        QVERIFY(result.frames[1].hasExtendedFrameFormat());
        QVERIFY(!result.frames[2].hasExtendedFrameFormat());
        QVERIFY(result.frames[3].hasExtendedFrameFormat());
    }

    void remoteExtendedAndDirection()
    {
        const AscParser::Result result = AscParser::parseData(
            "date Mon Jan 01 00:00:00.000 am 2026\n"
            "   1.500000 3 18DA0000x Tx r\n\n"
            "   2.000000 1 123 Rx d 2 AA BB\n");
        QVERIFY(result.errors.isEmpty());
        QCOMPARE(result.frames.size(), 2);
        QCOMPARE(result.frames[0].bus, 3);
        QCOMPARE(result.frames[0].frameId(), quint32(0x18DA0000));
        QVERIFY(result.frames[0].hasExtendedFrameFormat());
        QVERIFY(!result.frames[0].isReceived);
        QCOMPARE(result.frames[0].frameType(), QCanBusFrame::RemoteRequestFrame);
        QCOMPARE(result.frames[1].payload().toHex(), QByteArray("aabb"));
    }

    void eventLinesAreNotReportedAsBad()
    {
        // classic/sample.asc with the events a real recording mixes into the frames
        QFile file(data("classic/sample.asc"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QByteArray text = file.readAll();
        text += " 10.000000 CAN 1 Status:chip status error active\n"
                " 10.000100 CAN 2 Status:chip status error passive - TxErr: 128 RxErr: 0\n"
                " 10.000200 SV: 1 0 1 ::Test::Variable = 3\n"
                " 10.000300 1 OverloadFrame\n";

        const QJsonObject perChannel = json("classic/truth.json").value("frames_per_channel").toObject();
        int expected = 0;
        for (const QString &key : perChannel.keys()) expected += perChannel.value(key).toInt();

        const AscParser::Result result = AscParser::parseData(text);
        QVERIFY2(result.errors.isEmpty(),
                 result.errors.isEmpty() ? "" : qPrintable(result.errors[0].message));
        QCOMPARE(result.frames.size(), expected);
    }

    void transmitRequestIsATransmittedFrame()
    {
        const AscParser::Result result = AscParser::parseData(
            " 0.001000 1 123 TxRq d 2 AA BB\n");
        QVERIFY(result.errors.isEmpty());
        QCOMPARE(result.frames.size(), 1);
        QVERIFY(!result.frames[0].isReceived);
        QCOMPARE(result.frames[0].payload().toHex(), QByteArray("aabb"));
    }

    // Rewrites a "base hex" log with its ids, DLC codes and data bytes in decimal.
    static QByteArray inDecimal(const QByteArray &hexLog)
    {
        QByteArray out;
        for (const QByteArray &line : hexLog.split('\n'))
        {
            QList<QByteArray> t = line.simplified().split(' ');
            if (t[0] == "base") t[1] = "dec";
            const bool fd = t.size() > 8 && t[1] == "CANFD";
            if (fd || (t.size() > 5 && t[3] == "Rx"))
            {
                const auto convert = [&t](int i) {
                    const bool marked = t[i].endsWith('x');
                    if (marked) t[i].chop(1);
                    t[i] = QByteArray::number(t[i].toUInt(nullptr, 16)) + (marked ? "x" : "");
                };
                const int first = fd ? 9 : 6;
                const int length = t[first - 1].toInt();
                convert(fd ? 4 : 2);
                if (fd) convert(7);
                for (int i = first; i < first + length; i++) convert(i);
            }
            out += t.join(' ') + '\n';
        }
        return out;
    }

    void decimalFileReadsLikeTheHexOne_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("classic") << "classic/sample.asc";
        QTest::newRow("can fd") << "canfd/canfd.asc";
        QTest::newRow("extended ids") << "j1939/j1939_transport.asc";
    }
    void decimalFileReadsLikeTheHexOne()
    {
        QFETCH(QString, file);
        QFile log(data(file));
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QByteArray text = log.readAll();
        const QByteArray decimal = inDecimal(text);
        QVERIFY(decimal.contains("base dec"));

        const AscParser::Result hex = AscParser::parseData(text);
        const AscParser::Result dec = AscParser::parseData(decimal);
        QVERIFY2(dec.errors.isEmpty(),
                 dec.errors.isEmpty() ? "" : qPrintable(dec.errors[0].message));
        QVERIFY(!hex.frames.isEmpty());
        QCOMPARE(dec.frames.size(), hex.frames.size());
        for (int i = 0; i < hex.frames.size(); i++)
        {
            QCOMPARE(dec.frames[i].frameId(), hex.frames[i].frameId());
            QCOMPARE(dec.frames[i].hasExtendedFrameFormat(), hex.frames[i].hasExtendedFrameFormat());
            QCOMPARE(dec.frames[i].hasFlexibleDataRateFormat(), hex.frames[i].hasFlexibleDataRateFormat());
            QCOMPARE(dec.frames[i].payload().toHex(), hex.frames[i].payload().toHex());
            QCOMPARE(dec.frames[i].timeStamp().microSeconds(), hex.frames[i].timeStamp().microSeconds());
        }
    }

    void relativeTimesAddUpToTheAbsoluteOnes_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("classic") << "classic/sample.asc";
        QTest::newRow("can fd") << "canfd/canfd.asc";
        QTest::newRow("error frames") << "errors/errors.asc";
    }
    void relativeTimesAddUpToTheAbsoluteOnes()
    {
        QFETCH(QString, file);
        QFile log(data(file));
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QByteArray text = log.readAll();

        // the same log with each time written as the step from the timed line before it
        QByteArray relative;
        qint64 previous = 0;
        for (const QByteArray &line : text.split('\n'))
        {
            QList<QByteArray> t = line.simplified().split(' ');
            bool timed = false;
            const qint64 now = qRound64(t[0].toDouble(&timed) * 1000000.0);
            if (timed)
            {
                t[0] = QByteArray::number((now - previous) / 1000000.0, 'f', 6);
                previous = now;
            }
            relative += t.join(' ') + '\n';
        }
        QVERIFY(relative.contains("timestamps absolute"));
        relative.replace("timestamps absolute", "timestamps relative");

        const AscParser::Result expected = AscParser::parseData(text);
        const AscParser::Result result = AscParser::parseData(relative);
        QVERIFY(result.errors.isEmpty());
        QVERIFY(!expected.frames.isEmpty());
        QCOMPARE(result.frames.size(), expected.frames.size());
        for (int i = 0; i < expected.frames.size(); i++)
        {
            QCOMPARE(result.frames[i].timeStamp().microSeconds(),
                     expected.frames[i].timeStamp().microSeconds());
            QCOMPARE(result.frames[i].frameId(), expected.frames[i].frameId());
        }
    }

    void relativeTimesCountEventsAndBadLines()
    {
        const AscParser::Result result = AscParser::parseData(
            "base hex  timestamps relative\n"
            " 0.100000 1 100 Rx d 1 AA\n"
            " 0.200000 CAN 1 Status:chip status error active\n"
            " 0.300000 1 100 Rx d 1 ZZ\n"
            " 0.400000 1 100 Rx d 1 BB\n");
        QCOMPARE(result.errors.size(), 1);
        QCOMPARE(result.errors[0].line, 4);
        QCOMPARE(result.frames.size(), 2);
        QCOMPARE(result.frames[0].timeStamp().microSeconds(), qint64(100000));
        // 0.1 + 0.2 + 0.3 + 0.4 s
        QCOMPARE(result.frames[1].timeStamp().microSeconds(), qint64(1000000));
    }

    void badDecimalLinesAreNumbered()
    {
        const AscParser::Result result = AscParser::parseData(
            "base dec  timestamps absolute\n"
            " 0.001000 1 256 Rx d 2 170 255\n"
            " 0.002000 1 1A0 Rx d 1 1\n"
            " 0.003000 1 256 Rx d 1 256\n"
            " 0.004000 1 256 Rx d 1 AA\n"
            " 0.005000 1 536870912x Rx d 1 1\n"
            " 0.006000 1 99999999999x Rx d 1 1\n"
            " 0.007000 1 256 Rx d 2 1\n");
        QCOMPARE(result.frames.size(), 1);
        QCOMPARE(result.frames[0].frameId(), quint32(0x100));
        QCOMPARE(result.frames[0].payload().toHex(), QByteArray("aaff"));
        QStringList found;
        for (const AscParser::LineError &e : result.errors)
            found << QString("%1 %2").arg(e.line).arg(e.message);
        QCOMPARE(found, QStringList({"3 bad decimal ID", "4 non-decimal data", "5 non-decimal data",
                                     "6 ID too large", "7 ID too large",
                                     "8 fewer data bytes than the length"}));
    }

    void missingFileIsNotOpened()
    {
        QVERIFY(!AscParser::parseFile("/no/such/file").opened);
    }
};

#endif // TST_ASCPARSER_H
