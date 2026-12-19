#include "csvparser.h"

#include <QFile>

namespace CsvParser
{

namespace
{
struct Columns
{
    int time = -1, id = -1, data = -1, extended = -1, remote = -1, bus = -1;
    int error = -1, length = -1; // only read from python-can logs
    bool base64 = false;         // data is base64 instead of hex
    int needed = 0; // highest column index we read
    bool complete() const { return time >= 0 && id >= 0 && data >= 0; }
};

Columns readHeader(const QList<QByteArray> &names)
{
    Columns c;
    for (int i = 0; i < names.size(); i++)
    {
        const QByteArray name = names[i].trimmed().toLower();
        if (name.contains("time")) { if (c.time < 0) c.time = i; }
        else if (name == "id" || name == "can id" || name == "identifier" || name.contains("arbitration_id")) { if (c.id < 0) c.id = i; }
        else if (name == "data") c.data = i;
        else if (name == "extended") c.extended = i;
        else if (name == "remote") c.remote = i;
        else if (name == "bus" || name == "channel") c.bus = i;
    }
    c.needed = qMax(qMax(c.time, c.id), qMax(c.data, qMax(c.extended, qMax(c.remote, c.bus))));
    return c;
}

// The header python-can's CSVWriter writes. Its data column is base64. Four base64 letters can
// also be valid hex, so the header decides this for the whole file, not the rows.
Columns pythonCanColumns()
{
    Columns c;
    c.time = 0;
    c.id = 1;
    c.extended = 2;
    c.remote = 3;
    c.error = 4;
    c.length = 5;
    c.data = 6;
    c.needed = 6;
    c.base64 = true;
    return c;
}

// Fills *payload from the data column. Returns the reason when it cannot be read.
QString readHex(const QByteArray &text, QByteArray *payload)
{
    if (text.size() % 2 != 0) return QStringLiteral("odd number of hex digits");
    for (char c : text)
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')))
            return QStringLiteral("non-hex data");
    *payload = QByteArray::fromHex(text);
    return QString();
}

QString readBase64(const QByteArray &text, QByteArray *payload)
{
    // QByteArray::fromBase64 skips bad characters, and its strict form needs Qt 5.15
    int letters = text.size();
    while (letters > 0 && text.size() - letters < 2 && text[letters - 1] == '=') letters--;
    bool ok = text.size() % 4 == 0;
    for (int i = 0; i < letters; i++)
    {
        const char c = text[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '+' || c == '/')) ok = false;
    }
    if (!ok) return QStringLiteral("bad base64 data");
    *payload = QByteArray::fromBase64(text);
    return QString();
}

bool isFlagOn(const QByteArray &text)
{
    const QByteArray t = text.trimmed().toLower();
    return t == "1" || t == "true" || t == "yes";
}
}

Result parseData(const QByteArray &content)
{
    Result result;
    result.opened = true;
    Columns columns;
    bool haveHeader = false;
    int lineNumber = 0;
    int pos = 0;
    while (pos < content.size())
    {
        int end = content.indexOf('\n', pos);
        if (end < 0) end = content.size();
        QByteArray line = content.mid(pos, end - pos);
        pos = end + 1;
        lineNumber++;
        line = line.trimmed();
        if (lineNumber == 1 && line.startsWith("\xEF\xBB\xBF")) line.remove(0, 3);
        if (line.isEmpty()) continue;

        const QList<QByteArray> fields = line.split(',');
        if (!haveHeader)
        {
            haveHeader = true;
            columns = line == "timestamp,arbitration_id,extended,remote,error,dlc,data"
                          ? pythonCanColumns() : readHeader(fields);
            if (!columns.complete())
            {
                result.errors.append({lineNumber, "missing required columns"});
                return result;
            }
            continue;
        }

        if (fields.size() <= columns.needed)
        {
            result.errors.append({lineNumber, "missing fields"});
            continue;
        }

        bool ok = false;
        const double seconds = fields[columns.time].trimmed().toDouble(&ok);
        if (!ok || seconds < 0)
        {
            result.errors.append({lineNumber, "bad timestamp"});
            continue;
        }

        QByteArray idText = fields[columns.id].trimmed();
        if (idText.startsWith("0x") || idText.startsWith("0X")) idText.remove(0, 2);
        const quint64 id = idText.toULongLong(&ok, 16);
        if (idText.isEmpty() || !ok || id > 0x1FFFFFFF)
        {
            result.errors.append({lineNumber, "bad ID"});
            continue;
        }

        const QByteArray dataText = fields[columns.data].trimmed();
        QByteArray payload;
        const QString dataProblem = columns.base64 ? readBase64(dataText, &payload)
                                                   : readHex(dataText, &payload);
        if (!dataProblem.isEmpty())
        {
            result.errors.append({lineNumber, dataProblem});
            continue;
        }
        if (payload.size() > 64)
        {
            result.errors.append({lineNumber, "too many data bytes"});
            continue;
        }

        int bus = 0;
        if (columns.bus >= 0)
        {
            bus = fields[columns.bus].trimmed().toInt(&ok);
            if (!ok || bus < 0)
            {
                result.errors.append({lineNumber, "bad bus"});
                continue;
            }
        }

        const bool remote = columns.remote >= 0 && isFlagOn(fields[columns.remote]);
        const bool errorFrame = columns.error >= 0 && isFlagOn(fields[columns.error]);
        if (columns.length >= 0)
        {
            const int length = fields[columns.length].trimmed().toInt(&ok);
            if (!ok || length < 0)
            {
                result.errors.append({lineNumber, "bad length"});
                continue;
            }
            // a remote frame asks for this many bytes and carries none
            if (!remote && length != payload.size())
            {
                result.errors.append({lineNumber, "data does not match the length"});
                continue;
            }
        }
        const bool extended = (columns.extended >= 0 && isFlagOn(fields[columns.extended])) || id > 0x7FF;

        CANFrame frame;
        frame.bus = bus;
        frame.setFrameId(quint32(id));
        frame.setExtendedFrameFormat(extended);
        frame.setFrameType(errorFrame ? QCanBusFrame::ErrorFrame
                           : remote ? QCanBusFrame::RemoteRequestFrame : QCanBusFrame::DataFrame);
        frame.setFlexibleDataRateFormat(payload.size() > 8);
        frame.setPayload(remote ? QByteArray() : payload);
        frame.setTimeStamp(QCanBusFrame::TimeStamp(0, qRound64(seconds * 1000000.0)));
        frame.isReceived = true;
        result.frames.append(frame);
    }
    return result;
}

Result parseFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return Result();
    return parseData(file.readAll());
}

}
