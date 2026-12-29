#ifndef TST_SIGNALSEARCH_H
#define TST_SIGNALSEARCH_H

#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTemporaryDir>
#include "dbc/dbchandler.h"
#include "ingest/logreader.h"
#include "search/framesearch.h"

// Checks the search by decoded signal value against classic/truth_queries.json and
// classic/truth_signals_channel1.csv, decoding with databases/a.dbc. Loading a database
// reads the application palette, so this needs a QApplication.
class TestSignalSearch : public QObject
{
    Q_OBJECT

    static QString dataDir()
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath() + "/data/synthetic/";
    }

    static QJsonObject signalTruth()
    {
        QFile file(dataDir() + "classic/truth_queries.json");
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    }

    static qint64 micros(const CANFrame &frame)
    {
        return frame.timeStamp().seconds() * 1000000 + frame.timeStamp().microSeconds();
    }

    static qint64 micros(double seconds)
    {
        return qRound64(seconds * 1000000.0);
    }

    static CANFrame frame(quint32 id, const QByteArray &data)
    {
        CANFrame f;
        f.setFrameId(id);
        f.bus = 0;
        f.setPayload(data);
        return f;
    }

    DBCFile database;

    DBC_SIGNAL *findSignal(DBCFile &file, const QString &message, const QString &name)
    {
        DBC_MESSAGE *msg = file.messageHandler->findMsgByName(message);
        if (!msg) return nullptr;
        return msg->sigHandler->findSignalByName(name);
    }

    // Times (in us) of the channel 1 rows of the signal truth file whose value fits the
    // condition.
    static QVector<qint64> truthTimes(const QString &signal, const FrameSearch::SignalCondition &condition)
    {
        QVector<qint64> times;
        QFile file(dataDir() + "classic/truth_signals_channel1.csv");
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return times;
        file.readLine(); // header
        while (!file.atEnd()) {
            const QList<QByteArray> cols = file.readLine().trimmed().split(',');
            if (cols.size() != 5 || QString::fromLatin1(cols.at(3)) != signal) continue;
            if (condition.holds(cols.at(4).toDouble())) times.append(micros(cols.at(0).toDouble()));
        }
        return times;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(database.loadFile(dataDir() + "databases/a.dbc"));
        QVERIFY(findSignal(database, "EngineData", "EngineSpeed"));
        QVERIFY(signalTruth().contains("signal_value"));
    }

    void signalValueMatchesTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "classic/sample.asc";
        QTest::newRow("blf") << "classic/sample.blf";
        QTest::newRow("blf uncompressed") << "classic/sample_uncompressed.blf";
    }

    // EngineSpeed >= 2700 on channel 1: the frames of one stretch, every 10 ms.
    void signalValueMatchesTruth()
    {
        QFETCH(QString, file);
        const LogReader::Result log = LogReader::readFile(dataDir() + file);
        QVERIFY(log.recognised);

        const QJsonObject all = signalTruth();
        const QJsonObject truth = all.value("signal_value").toObject();

        FrameSearch::Query query;
        query.bus = all.value("channel").toInt();
        query.signal = findSignal(database, "EngineData", truth.value("signal").toString());
        QVERIFY(query.signal);
        QString error;
        QVERIFY2(query.condition.parse(truth.value("condition").toString(), &error), qPrintable(error));

        const QVector<int> hits = FrameSearch::findAll(log.frames, query);
        QCOMPARE(hits.size(), truth.value("matching_frames").toInt());

        const QJsonArray segments = truth.value("segments").toArray();
        QCOMPARE(segments.size(), 1);
        const qint64 first = micros(segments.at(0).toArray().at(0).toDouble());
        const qint64 last = micros(segments.at(0).toArray().at(1).toDouble());
        QCOMPARE(micros(log.frames.at(hits.first())), first);
        QCOMPARE(micros(log.frames.at(hits.last())), last);
        for (int i = 0; i < hits.size(); i++) {
            const CANFrame &hit = log.frames.at(hits.at(i));
            QCOMPARE(hit.frameId(), 0x100u);
            QCOMPARE(int(hit.bus), query.bus);
            QCOMPARE(micros(hit), first + qint64(i) * 10000);
        }

        // Channel 2 runs on a different phase, so with any bus the hits are 161 more:
        // 81 from 0.003 s to 0.803 s and 80 from 9.203 s to 9.993 s.
        query.bus = -1;
        const QVector<int> anyBus = FrameSearch::findAll(log.frames, query);
        QCOMPARE(anyBus.size(), 2 * truth.value("matching_frames").toInt());
        int otherBus = 0;
        for (int index : anyBus) {
            if (log.frames.at(index).bus != all.value("channel").toInt()) otherBus++;
        }
        QCOMPARE(otherBus, 161);
    }

    void signalsMatchTruthCsv_data()
    {
        QTest::addColumn<QString>("message");
        QTest::addColumn<QString>("signal");
        QTest::addColumn<QString>("condition");
        QTest::newRow("EngineSpeed < 1500") << "EngineData" << "EngineSpeed" << "< 1500";
        QTest::newRow("Throttle >= 30") << "EngineData" << "Throttle" << ">= 30";
        QTest::newRow("CoolantTemp != 85") << "EngineData" << "CoolantTemp" << "!= 85";
        QTest::newRow("Speed > 60") << "VehicleSpeed" << "Speed" << "> 60";
        QTest::newRow("Current < 0 (signed)") << "BatteryStatus" << "Current" << "< 0";
        QTest::newRow("Current <= -10") << "BatteryStatus" << "Current" << "<= -10";
        QTest::newRow("Voltage > 382") << "BatteryStatus" << "Voltage" << "> 382";
    }

    // Every condition finds exactly the channel 1 frames whose value in the signal truth
    // file fits it.
    void signalsMatchTruthCsv()
    {
        QFETCH(QString, message);
        QFETCH(QString, signal);
        QFETCH(QString, condition);
        const LogReader::Result log = LogReader::readFile(dataDir() + "classic/sample.asc");
        QVERIFY(log.recognised);

        FrameSearch::Query query;
        query.bus = 1;
        query.signal = findSignal(database, message, signal);
        QVERIFY(query.signal);
        QVERIFY(query.condition.parse(condition));

        const QVector<qint64> expected = truthTimes(signal, query.condition);
        QVERIFY(!expected.isEmpty());
        QVector<qint64> found;
        for (int index : FrameSearch::findAll(log.frames, query)) found.append(micros(log.frames.at(index)));
        QCOMPARE(found, expected);
    }

    void findNextBySignal()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "classic/sample.asc");
        FrameSearch::Query query;
        query.bus = 1;
        query.signal = findSignal(database, "EngineData", "EngineSpeed");
        QVERIFY(query.condition.parse(">= 2700"));
        const QVector<int> hits = FrameSearch::findAll(log.frames, query);
        QVERIFY(hits.size() > 2);
        QCOMPARE(FrameSearch::findNext(log.frames, query, -1, true), hits.first());
        QCOMPARE(FrameSearch::findNext(log.frames, query, hits.first(), true), hits.at(1));
        QCOMPARE(FrameSearch::findNext(log.frames, query, log.frames.size(), false), hits.last());
        QCOMPARE(FrameSearch::findNext(log.frames, query, hits.last(), true), -1);
    }

    void parseCondition_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("op");
        QTest::addColumn<double>("value");
        QTest::addColumn<QString>("written");
        QTest::newRow(">=") << ">= 2700" << int(FrameSearch::SignalCondition::GreaterOrEqual) << 2700.0 << ">= 2700";
        QTest::newRow("> no space") << ">12.5" << int(FrameSearch::SignalCondition::Greater) << 12.5 << "> 12.5";
        QTest::newRow("<=") << "  <= -3 " << int(FrameSearch::SignalCondition::LessOrEqual) << -3.0 << "<= -3";
        QTest::newRow("<") << "< 0.1" << int(FrameSearch::SignalCondition::Less) << 0.1 << "< 0.1";
        QTest::newRow("==") << "== 0" << int(FrameSearch::SignalCondition::Equal) << 0.0 << "== 0";
        QTest::newRow("= read as ==") << "= 85" << int(FrameSearch::SignalCondition::Equal) << 85.0 << "== 85";
        QTest::newRow("!=") << "!= 1e3" << int(FrameSearch::SignalCondition::NotEqual) << 1000.0 << "!= 1000";
    }

    void parseCondition()
    {
        QFETCH(QString, text);
        QFETCH(int, op);
        QFETCH(double, value);
        QFETCH(QString, written);
        FrameSearch::SignalCondition condition;
        QString error = "unchanged";
        QVERIFY2(condition.parse(text, &error), qPrintable(error));
        QVERIFY(error.isEmpty());
        QCOMPARE(int(condition.op()), op);
        QCOMPARE(condition.value(), value);
        QCOMPARE(condition.toString(), written);
    }

    void badConditionKeepsPrevious_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("message");
        QTest::newRow("no operator") << "2700" << "start with one of <, <=, ==, !=, >= or >";
        QTest::newRow("empty") << "" << "start with one of <, <=, ==, !=, >= or >";
        QTest::newRow("no number") << ">= " << "no number after \">=\"";
        QTest::newRow("not a number") << "< fast" << "\"fast\" is not a number";
        QTest::newRow("two operators") << "<> 3" << "\"> 3\" is not a number";
        QTest::newRow("infinite") << "> inf" << "\"inf\" is not a number";
    }

    void badConditionKeepsPrevious()
    {
        QFETCH(QString, text);
        QFETCH(QString, message);
        FrameSearch::SignalCondition condition;
        QVERIFY(condition.parse("> 5"));
        QString error;
        QVERIFY(!condition.parse(text, &error));
        QCOMPARE(error, message);
        QCOMPARE(condition.toString(), QString("> 5"));
    }

    void conditionHolds()
    {
        FrameSearch::SignalCondition c;
        QVERIFY(c.parse(">= 2700"));
        QVERIFY(c.holds(2700.0));
        QVERIFY(c.holds(2700.25));
        QVERIFY(!c.holds(2699.75));
        QVERIFY(c.parse("> 2700"));
        QVERIFY(!c.holds(2700.0));
        QVERIFY(c.holds(2700.25));
        QVERIFY(c.parse("< 0"));
        QVERIFY(c.holds(-0.1));
        QVERIFY(!c.holds(0.0));
        QVERIFY(c.parse("<= 0"));
        QVERIFY(c.holds(0.0));
        // A scaled raw value is not exact in binary: 3 * 0.1 is 0.30000000000000004.
        QVERIFY(c.parse("== 0.3"));
        QVERIFY(c.holds(3 * 0.1));
        QVERIFY(!c.holds(0.31));
        QVERIFY(c.parse("!= 0.3"));
        QVERIFY(!c.holds(3 * 0.1));
        QVERIFY(c.parse("< 0.3"));
        QVERIFY(!c.holds(3 * 0.1));
        QVERIFY(c.parse(">= 0.3"));
        QVERIFY(c.holds(3 * 0.1 - 1e-15));
    }

    // A frame too short for the signal does not match, even though its value would read
    // as 0 and fit "< 1".
    void shortPayloadAndOtherIdsDoNotMatch()
    {
        FrameSearch::Query query;
        query.signal = findSignal(database, "BatteryStatus", "StateOfCharge"); // bits 32 to 39
        QVERIFY(query.signal);
        QCOMPARE(FrameSearch::bytesNeeded(*query.signal), 5);
        QVERIFY(query.condition.parse("< 1"));

        QVector<CANFrame> frames;
        frames << frame(0x300, QByteArray::fromHex("0000000000"))   // 0 %, five bytes
               << frame(0x300, QByteArray::fromHex("00000000"))     // too short
               << frame(0x300, QByteArray())                        // no data
               << frame(0x301, QByteArray::fromHex("0000000000"))   // other message
               << frame(0x300, QByteArray::fromHex("0000000002"));  // 1 %
        QCOMPARE(FrameSearch::findAll(frames, query), QVector<int>({0}));

        // The other parts of the query still apply.
        query.anyId = false;
        query.id = 0x301;
        QCOMPARE(FrameSearch::findAll(frames, query), QVector<int>());
        query.anyId = true;
        QVERIFY(query.pattern.parse("?? ?? ?? ?? 00"));
        QCOMPARE(FrameSearch::findAll(frames, query), QVector<int>({0}));
    }

    // A Motorola signal from bit 3 with 13 bits ends in byte 2. A two-byte frame passes
    // the length check of the decoder (16 bits for start bit plus size) and reads as 0,
    // so the search has to check the length itself.
    void shortPayloadMotorolaSignal()
    {
        DBC_MESSAGE message;
        message.ID = 0x500;
        DBC_SIGNAL signal;
        signal.name = "Level";
        signal.intelByteOrder = false;
        signal.startBit = 3;
        signal.signalSize = 13;
        signal.parentMessage = &message;

        FrameSearch::Query query;
        query.signal = &signal;
        QVERIFY(query.condition.parse("< 1"));

        QVector<CANFrame> frames;
        frames << frame(0x500, QByteArray::fromHex("0000"))
               << frame(0x500, QByteArray::fromHex("000000"))
               << frame(0x500, QByteArray::fromHex("000080")); // lowest bit set: 1
        QCOMPARE(FrameSearch::findAll(frames, query), QVector<int>({1}));
    }

    void bytesNeededFollowsByteOrder()
    {
        DBC_SIGNAL s;
        s.intelByteOrder = true;
        s.startBit = 0;
        s.signalSize = 16;
        QCOMPARE(FrameSearch::bytesNeeded(s), 2);
        s.startBit = 60;
        s.signalSize = 4;
        QCOMPARE(FrameSearch::bytesNeeded(s), 8);
        // Motorola: start bit 7 is the top bit of byte 0, so 16 bits end in byte 1.
        s.intelByteOrder = false;
        s.startBit = 7;
        s.signalSize = 16;
        QCOMPARE(FrameSearch::bytesNeeded(s), 2);
        // Start bit 3 with 12 bits: bits 3..0 of byte 0, then all of byte 1.
        s.startBit = 3;
        s.signalSize = 12;
        QCOMPARE(FrameSearch::bytesNeeded(s), 2);
        s.signalSize = 13;
        QCOMPARE(FrameSearch::bytesNeeded(s), 3);
        // Floats are read as 32 or 64 bits whatever the size says.
        s.intelByteOrder = true;
        s.startBit = 0;
        s.signalSize = 8;
        s.valType = SP_FLOAT;
        QCOMPARE(FrameSearch::bytesNeeded(s), 4);
        s.valType = DP_FLOAT;
        QCOMPARE(FrameSearch::bytesNeeded(s), 8);
    }

    // A multiplexed signal only matches frames that carry it.
    void multiplexedSignal()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("mux.dbc");
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
            file.write("VERSION \"\"\n\nBU_: ECU\n\n"
                       "BO_ 1024 Muxed: 8 ECU\n"
                       " SG_ Page M : 0|8@1+ (1,0) [0|255] \"\" Vector__XXX\n"
                       " SG_ Pressure m1 : 8|8@1+ (2,0) [0|510] \"kPa\" Vector__XXX\n"
                       " SG_ Level m2 : 8|8@1+ (1,0) [0|255] \"%\" Vector__XXX\n");
        }
        DBCFile mux;
        QVERIFY(mux.loadFile(path));
        FrameSearch::Query query;
        query.signal = findSignal(mux, "Muxed", "Pressure");
        QVERIFY(query.signal);
        QVERIFY(query.signal->isMultiplexed);
        QVERIFY(query.condition.parse(">= 100"));

        QVector<CANFrame> frames;
        frames << frame(0x400, QByteArray::fromHex("0132000000000000"))  // page 1, 100 kPa
               << frame(0x400, QByteArray::fromHex("0232000000000000"))  // page 2: Level 50
               << frame(0x400, QByteArray::fromHex("0131000000000000"))  // page 1, 98 kPa
               << frame(0x400, QByteArray::fromHex("01FF000000000000")); // page 1, 510 kPa
        QCOMPARE(FrameSearch::findAll(frames, query), QVector<int>({0, 3}));

        query.signal = findSignal(mux, "Muxed", "Level");
        QVERIFY(query.condition.parse("== 50"));
        QCOMPARE(FrameSearch::findAll(frames, query), QVector<int>({1}));
    }
};

#endif // TST_SIGNALSEARCH_H
