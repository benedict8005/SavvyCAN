#ifndef TST_ASYNCLOGLOADER_H
#define TST_ASYNCLOGLOADER_H

#include <QtTest>
#include "ingest/asynclogloader.h"

// Issue #2: a large file must load without freezing the window. Here the check is that the
// event loop of the calling thread keeps running while the file is read.
class TestAsyncLogLoader : public QObject
{
    Q_OBJECT

    static QString writeCandump(const QTemporaryDir &dir, int count)
    {
        const QString path = dir.filePath("big.log");
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) return QString();
        QByteArray chunk;
        for (int i = 0; i < count; i++)
        {
            chunk += QByteArray("(") + QByteArray::number(i / 1000) + '.'
                + QByteArray::number(i % 1000).rightJustified(3, '0') + "000) can0 123#"
                + QByteArray::number(i & 0xFF, 16).rightJustified(2, '0').toUpper() + "AA\n";
            if (chunk.size() > (1 << 20)) { f.write(chunk); chunk.clear(); }
        }
        f.write(chunk);
        return path;
    }

private slots:
    void keepsEventLoopRunning()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const int count = 1000000;
        const QString path = writeCandump(dir, count);
        QVERIFY(!path.isEmpty());

        AsyncLogLoader loader;
        QSignalSpy done(&loader, &AsyncLogLoader::finished);
        int ticks = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&ticks]() { ticks++; });
        timer.start(5);

        QVERIFY(loader.start(path));
        QVERIFY(loader.isRunning());
        QVERIFY(done.wait(30000));
        timer.stop();

        QVERIFY(!loader.isRunning());
        QCOMPARE(done.count(), 1);
        // A read that blocked the calling thread would let the timer fire at most once.
        QVERIFY2(ticks >= 10, qPrintable(QString("timer fired %1 times").arg(ticks)));

        const LogReader::Result &r = loader.result();
        QVERIFY(r.opened);
        QVERIFY(r.recognised);
        QCOMPARE(r.format, LogFormat::Candump);
        QCOMPARE(r.frames.size(), count);
        QVERIFY(r.problems.isEmpty());
        QCOMPARE(int(r.frames.last().frameId()), 0x123);
        QCOMPARE(int(uchar(r.frames.last().payload()[0])), (count - 1) & 0xFF);
    }

    void secondStartIsRefusedWhileRunning()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = writeCandump(dir, 300000);
        AsyncLogLoader loader;
        QSignalSpy done(&loader, &AsyncLogLoader::finished);
        QVERIFY(loader.start(path));
        QVERIFY(!loader.start(path));
        QVERIFY(done.wait(30000));
        QCOMPARE(done.count(), 1);
        QCOMPARE(loader.result().frames.size(), 300000);
        // It can be used again after it has finished.
        QVERIFY(loader.start(path));
        QVERIFY(done.wait(30000));
        QCOMPARE(done.count(), 2);
    }

    void missingFileIsReported()
    {
        AsyncLogLoader loader;
        QSignalSpy done(&loader, &AsyncLogLoader::finished);
        QVERIFY(loader.start("/nonexistent/none.log"));
        QVERIFY(done.wait(5000));
        QVERIFY(!loader.result().opened);
        QVERIFY(loader.result().frames.isEmpty());
    }
};

#endif // TST_ASYNCLOGLOADER_H
