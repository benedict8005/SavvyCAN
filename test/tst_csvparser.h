#ifndef TST_CSVPARSER_H
#define TST_CSVPARSER_H

#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "ingest/candumpparser.h"
#include "ingest/csvparser.h"

class TestCsvParser : public QObject
{
    Q_OBJECT

    static QString data(const QString &relative)
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + "/data/synthetic/" + relative;
    }

private slots:
    void shortRowsAreNumbered()
    {
        QFile file(data("malformed/truth.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject truth = QJsonDocument::fromJson(file.readAll()).object()
                                      .value("missing_columns.csv").toObject();
        const CsvParser::Result result = CsvParser::parseFile(data("malformed/missing_columns.csv"));
        QVERIFY(result.opened);
        QCOMPARE(result.frames.size(), truth.value("valid_frames").toInt());
        const QJsonArray lines = truth.value("bad_line_numbers").toArray();
        QCOMPARE(result.errors.size(), lines.size());
        for (int i = 0; i < lines.size(); i++)
        {
            QCOMPARE(result.errors[i].line, lines[i].toInt());
            QCOMPARE(result.errors[i].message, QString("missing fields"));
        }
    }

    void firstFramesAreReadWithoutLengthOrChannel()
    {
        const CsvParser::Result result = CsvParser::parseFile(data("malformed/missing_columns.csv"));
        QVERIFY(result.frames.size() >= 2);
        QCOMPARE(result.frames[0].frameId(), quint32(0x100));
        QCOMPARE(result.frames[0].payload(), QByteArray::fromHex("401f327d00000000"));
        QCOMPARE(result.frames[0].bus, 0);
        QCOMPARE(result.frames[3].timeStamp().microSeconds(), qint64(3000));
    }

    void timesOverOneSecondStayWholeInMicroseconds()
    {
        const CsvParser::Result result = CsvParser::parseData("time,id,data\n12.000345,100,00\n");
        QCOMPARE(result.frames.size(), 1);
        QCOMPARE(result.frames[0].timeStamp().seconds(), qint64(0));
        QCOMPARE(result.frames[0].timeStamp().microSeconds(), qint64(12000345));
    }

    void badRowsGetTheirOwnReason()
    {
        const QByteArray csv =
            "Time,ID,Data,Extended,Bus\n"
            "0.1,0x1ABCDE00,0102,1,2\n"   // 2
            "x,100,00\n"                   // 3: not enough columns, checked first
            "x,100,00,0,0\n"               // 4
            "0.2,xyz,00,0,0\n"             // 5
            "0.3,100,0g,0,0\n"             // 6
            "0.4,100,012,0,0\n"            // 7
            "0.5,100,00,0,-1\n"            // 8
            "\n"
            "0.6,7FF,\n";                  // 10: empty data is fine only with enough columns
        const CsvParser::Result result = CsvParser::parseData(csv);
        QCOMPARE(result.frames.size(), 1);
        QCOMPARE(result.frames[0].bus, 2);
        QVERIFY(result.frames[0].hasExtendedFrameFormat());
        QCOMPARE(result.frames[0].frameId(), quint32(0x1ABCDE00));
        QStringList got;
        for (const auto &e : result.errors) got << QString("%1:%2").arg(e.line).arg(e.message);
        QCOMPARE(got, QStringList({"3:missing fields", "4:bad timestamp", "5:bad ID", "6:non-hex data",
                                   "7:odd number of hex digits", "8:bad bus", "10:missing fields"}));
    }

    void pythonCanLogMatchesTruthAndTheCandumpCopy()
    {
        // python-can writes the data bytes as base64, not hex
        QFile file(data("classic/truth.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const int total = QJsonDocument::fromJson(file.readAll()).object().value("total_frames").toInt();
        const CsvParser::Result csv = CsvParser::parseFile(data("classic/sample.csv"));
        const CandumpParser::Result dump = CandumpParser::parseFile(data("classic/sample_candump.log"));
        QCOMPARE(csv.errors.size(), 0);
        QCOMPARE(csv.frames.size(), total);
        QCOMPARE(dump.frames.size(), total);
        for (int i = 0; i < total; i++)
        {
            const CANFrame &a = csv.frames[i];
            const CANFrame &b = dump.frames[i];
            QCOMPARE(a.timeStamp().microSeconds(), b.timeStamp().microSeconds());
            QCOMPARE(a.frameId(), b.frameId());
            QCOMPARE(a.hasExtendedFrameFormat(), b.hasExtendedFrameFormat());
            QCOMPARE(a.frameType(), b.frameType());
            QCOMPARE(a.payload(), b.payload());
        }
    }

    void pythonCanRowsKeepTheirFlagsAndReportBadData()
    {
        const CsvParser::Result result = CsvParser::parseData(
            "timestamp,arbitration_id,extended,remote,error,dlc,data\n"
            "0.5,0x12,1,0,0,2,1234\n"       // 2: also valid hex, but base64 for d7 6d f8
            "0.5,0x12,1,0,0,3,1234\n"       // 3: the same text with the right length
            "0.6,0x100,0,1,0,8,\n"          // 4: remote frames have a length and no data
            "0.7,0x0,0,0,1,0,\n"            // 5: error frame
            "0.8,0x100,0,0,0,0,\n"          // 6: no data bytes
            "0.9,0x100,0,0,0,1,A*==\n"      // 7
            "1.0,0x100,0,0,0,x,AA==\n"      // 8
            "1.1,0x101,0,0,0,12,AAECAwQFBgcICQoL\n" // 9: CAN FD, bytes 00 to 0b
            "1.2,0x100,0,0,0,1,AAA\n"       // 10: cut short
            "1.3,0x100,0,0,0,1,A===\n");    // 11: too much padding
        QStringList got;
        for (const auto &e : result.errors) got << QString("%1:%2").arg(e.line).arg(e.message);
        QCOMPARE(got, QStringList({"2:data does not match the length", "7:bad base64 data",
                                   "8:bad length", "10:bad base64 data", "11:bad base64 data"}));
        QCOMPARE(result.frames.size(), 5);
        QCOMPARE(result.frames[0].payload(), QByteArray::fromHex("d76df8"));
        QVERIFY(result.frames[0].hasExtendedFrameFormat()); // from the column, the id is small
        QCOMPARE(result.frames[1].frameType(), QCanBusFrame::RemoteRequestFrame);
        QCOMPARE(result.frames[2].frameType(), QCanBusFrame::ErrorFrame);
        QCOMPARE(result.frames[3].frameType(), QCanBusFrame::DataFrame);
        QCOMPARE(result.frames[3].payload().size(), 0);
        QVERIFY(result.frames[4].hasFlexibleDataRateFormat());
        QCOMPARE(result.frames[4].payload(), QByteArray::fromHex("000102030405060708090a0b"));
    }

    void headerWithoutDataColumnIsReportedOnce()
    {
        const CsvParser::Result result = CsvParser::parseData("timestamp,arbitration_id,dlc\n0.1,100,8\n0.2,100,8\n");
        QCOMPARE(result.frames.size(), 0);
        QCOMPARE(result.errors.size(), 1);
        QCOMPARE(result.errors[0].line, 1);
    }
};

#endif // TST_CSVPARSER_H
