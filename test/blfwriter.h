#ifndef BLFWRITER_H
#define BLFWRITER_H

#include <QByteArray>
#include <QFile>
#include <QString>

// The application has no BLF writer, so tests write the plain format by hand: a file
// header, then zlib containers that each hold 1000 CAN message objects (type 1, version 1
// header, timestamps in nanoseconds), as Vector tools do.
//
// Frame i has id 0x100 + i % 16, channel i % 3 + 1, bytes (i & 0xFF) AA 55 and a time of
// i milliseconds.
namespace TestBlfWriter
{
    inline bool write(const QString &path, int count)
    {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) return false;
        auto le = [](QByteArray &b, quint64 v, int bytes) {
            for (int i = 0; i < bytes; i++) b.append(char((v >> (8 * i)) & 0xFF));
        };
        QByteArray header;
        header.append("LOGG");
        le(header, 144, 4);
        header.append(QByteArray(136, 0));
        f.write(header);

        const int perContainer = 1000;
        for (int first = 0; first < count; first += perContainer)
        {
            QByteArray objs;
            for (int i = first; i < qMin(count, first + perContainer); i++)
            {
                objs.append("LOBJ");
                le(objs, 32, 2); le(objs, 1, 2); le(objs, 48, 4); le(objs, 1, 4); // size 48, CAN_MESSAGE
                le(objs, 2, 4); le(objs, 0, 2); le(objs, 0, 2);                    // flags 2 = nanoseconds
                le(objs, quint64(i) * 1000000, 8);
                le(objs, i % 3 + 1, 2); objs.append(char(1)); objs.append(char(3)); // channel, flags, dlc
                le(objs, 0x100 + (i % 16), 4);
                objs.append(char(i & 0xFF)); objs.append(char(0xAA)); objs.append(char(0x55));
                objs.append(QByteArray(5, 0));
            }
            const QByteArray packed = qCompress(objs, 1).mid(4); // drop the length qCompress adds
            QByteArray c;
            c.append("LOBJ");
            le(c, 16, 2); le(c, 1, 2); le(c, 32 + packed.size(), 4); le(c, 10, 4);
            le(c, 2, 2); c.append(QByteArray(6, 0)); le(c, objs.size(), 4); c.append(QByteArray(4, 0));
            c.append(packed);
            c.append(QByteArray(c.size() % 4, 0)); // BLF pads a container by size % 4
            f.write(c);
        }
        return true;
    }
}

#endif // BLFWRITER_H
