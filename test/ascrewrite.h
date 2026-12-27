#ifndef ASCREWRITE_H
#define ASCREWRITE_H

#include <QByteArray>
#include <QList>
#include <QtGlobal>

// Rewrites a "base hex  timestamps absolute" ASC log in the other forms its header allows, so
// tests can check that each form reads back like the original.
namespace TestAscRewrite
{
    // The same log with its ids, CAN FD DLC codes and data bytes in decimal ("base dec").
    inline QByteArray inDecimal(const QByteArray &hexLog)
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

    // The same log with each time written as the step from the timed line before it
    // ("timestamps relative").
    inline QByteArray withRelativeTimes(const QByteArray &absoluteLog)
    {
        QByteArray out;
        qint64 previous = 0;
        for (const QByteArray &line : absoluteLog.split('\n'))
        {
            QList<QByteArray> t = line.simplified().split(' ');
            bool timed = false;
            const qint64 now = qRound64(t[0].toDouble(&timed) * 1000000.0);
            if (timed)
            {
                t[0] = QByteArray::number((now - previous) / 1000000.0, 'f', 6);
                previous = now;
            }
            out += t.join(' ') + '\n';
        }
        out.replace("timestamps absolute", "timestamps relative");
        return out;
    }
}

#endif // ASCREWRITE_H
