#include "ascparser.h"

#include <QFile>

namespace AscParser
{

static bool isHex(const QByteArray &text)
{
    if (text.isEmpty()) return false;
    for (char c : text)
    {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
        if (!ok) return false;
    }
    return true;
}

static bool isDecimal(const QByteArray &text)
{
    if (text.isEmpty()) return false;
    for (char c : text)
        if (c < '0' || c > '9') return false;
    return true;
}

// Reads one data byte written in the base of the file.
static bool readByte(const QByteArray &text, int base, char *byte)
{
    if (base == 10 ? !isDecimal(text) : (!isHex(text) || text.size() > 2)) return false;
    bool ok = false;
    const uint value = text.toUInt(&ok, base);
    if (!ok || value > 255) return false;
    *byte = char(value);
    return true;
}

static bool isNumber(const QByteArray &text, double *value = nullptr)
{
    bool ok = false;
    const double v = text.toDouble(&ok);
    if (ok && value) *value = v;
    return ok;
}

static bool isHeaderOrEvent(const QByteArray &line)
{
    static const char *prefixes[] = {"date ", "base ", "internal events", "no internal events", "//",
                                     "Begin ", "End ", "begin ", "end "};
    for (const char *prefix : prefixes)
        if (line.startsWith(prefix)) return true;
    static const char *events[] = {"Start of measurement", "Statistic:", "TriggerBlock"};
    for (const char *event : events)
        if (line.contains(event)) return true;
    return false;
}

// Timed events that carry no frame: chip status, system variables and overload frames
static bool isTimedEvent(const QList<QByteArray> &tokens)
{
    if (tokens.size() < 3) return false;
    if (tokens[1] == "SV:") return true;
    if (tokens[2] == "OverloadFrame") return true;
    return tokens[1] == "CAN" && tokens.size() > 3 && tokens[3].startsWith("Status:");
}

LineKind parseLine(const QByteArray &rawLine, CANFrame *frame, QString *error, int base)
{
    const QByteArray trimmed = rawLine.trimmed();
    if (trimmed.isEmpty() || isHeaderOrEvent(trimmed)) return Skipped;

    const QList<QByteArray> tokens = trimmed.simplified().split(' ');
    double seconds = 0;
    if (tokens.size() < 2 || !isNumber(tokens[0], &seconds) || seconds < 0)
    {
        *error = "no structure";
        return Bad;
    }
    if (isTimedEvent(tokens)) return Skipped;

    // "<time> <channel> ErrorFrame ...": the bus saw an error, there is no id or data
    if (tokens.size() >= 3 && tokens[2].startsWith("ErrorFrame"))
    {
        bool channelOk = false;
        const int errorChannel = tokens[1].toInt(&channelOk);
        if (!channelOk || errorChannel < 0)
        {
            *error = "bad channel";
            return Bad;
        }
        CANFrame errorFrame;
        errorFrame.bus = errorChannel;
        errorFrame.setFrameType(QCanBusFrame::ErrorFrame);
        errorFrame.setTimeStamp(QCanBusFrame::TimeStamp(0, qRound64(seconds * 1000000.0)));
        *frame = errorFrame;
        return Frame;
    }

    const bool fd = tokens[1] == "CANFD";
    // classic: time chan id dir type [len data...]
    // fd:      time CANFD chan dir id [name] brs esi dlc len data... (trailing timing columns)
    // The symbolic name is optional; a column after the id that is not a BRS flag is taken as one.
    const auto isFlag = [](const QByteArray &text) { return text == "0" || text == "1"; };
    const int name = (fd && tokens.size() > 5 && !isFlag(tokens[5])) ? 1 : 0;
    const int minimum = fd ? 9 + name : 5;
    if (tokens.size() < minimum)
    {
        *error = "missing fields";
        return Bad;
    }

    bool ok = false;
    const int channel = tokens[fd ? 2 : 1].toInt(&ok);
    if (!ok || channel < 0)
    {
        *error = "bad channel";
        return Bad;
    }
    const QByteArray &direction = tokens[3];
    QByteArray idText = tokens[fd ? 4 : 2];
    if (!fd && direction != "Rx" && direction != "Tx" && direction != "TxRq")
    {
        // some writers put the direction before the id; this reader needs the standard order
        *error = "no structure";
        return Bad;
    }
    const bool marked = idText.endsWith('x') || idText.endsWith('X');
    if (marked) idText.chop(1);
    if (base == 10 ? !isDecimal(idText) : (!isHex(idText) || idText.size() > 8))
    {
        *error = base == 10 ? "bad decimal ID" : "bad hex ID";
        return Bad;
    }
    const quint32 id = idText.toUInt(&ok, base);
    if (!ok || id > 0x1FFFFFFF)
    {
        *error = "ID too large";
        return Bad;
    }
    // some writers leave the "x" off; an id that does not fit in 11 bits is extended anyway
    const bool extended = marked || id > 0x7FF;

    bool remote = false;
    bool brs = false;
    bool esi = false;
    int length = 0;
    int firstData = 0;
    if (fd)
    {
        if (name && !(isFlag(tokens[6]) && isFlag(tokens[7])))
        {
            *error = "no structure";
            return Bad;
        }
        brs = tokens[5 + name] == "1";
        esi = tokens[6 + name] == "1";
        length = tokens[8 + name].toInt(&ok);
        if (!ok || length < 0 || length > 64)
        {
            *error = "bad FD length";
            return Bad;
        }
        firstData = 9 + name;
    }
    else if (tokens[4] == "r" || tokens[4] == "R")
    {
        remote = true;
    }
    else if (tokens[4] != "d" && tokens[4] != "D")
    {
        *error = "no structure";
        return Bad;
    }
    else
    {
        if (tokens.size() < 6)
        {
            *error = "missing fields";
            return Bad;
        }
        length = tokens[5].toInt(&ok);
        if (!ok || length < 0)
        {
            *error = "bad length";
            return Bad;
        }
        if (length > 8)
        {
            *error = QString("classic frame with DLC %1").arg(length);
            return Bad;
        }
        firstData = 6;
    }

    QByteArray payload;
    const char *badData = base == 10 ? "non-decimal data" : "non-hex data";
    char value = 0;
    if (!remote)
    {
        if (tokens.size() - firstData < length)
        {
            // check the bytes that are there before complaining about their number
            for (int i = firstData; i < tokens.size(); i++)
                if (!readByte(tokens[i], base, &value))
                {
                    *error = badData;
                    return Bad;
                }
            *error = "fewer data bytes than the length";
            return Bad;
        }
        for (int i = 0; i < length; i++)
        {
            if (!readByte(tokens[firstData + i], base, &value))
            {
                *error = badData;
                return Bad;
            }
            payload.append(value);
        }
    }

    CANFrame result;
    result.bus = channel;
    result.setFrameId(id);
    result.setExtendedFrameFormat(extended);
    result.setFrameType(remote ? QCanBusFrame::RemoteRequestFrame : QCanBusFrame::DataFrame);
    result.setFlexibleDataRateFormat(fd);
    result.setBitrateSwitch(brs);
    result.setErrorStateIndicator(esi);
    result.setPayload(payload);
    result.setTimeStamp(QCanBusFrame::TimeStamp(0, qRound64(seconds * 1000000.0)));
    result.isReceived = !direction.startsWith("Tx");
    *frame = result;
    return Frame;
}

Result parseData(const QByteArray &content)
{
    Result result;
    result.opened = true;
    result.frames.reserve(content.count('\n')); // one frame per line at most, avoids regrowing
    int lineNumber = 0;
    int base = 16;
    bool relative = false;
    qint64 clock = 0; // time of the last timed line of a file with relative times, in microseconds
    int pos = 0;
    while (pos < content.size())
    {
        int end = content.indexOf('\n', pos);
        if (end < 0) end = content.size();
        const QByteArray line = QByteArray::fromRawData(content.constData() + pos, end - pos);
        pos = end + 1;
        lineNumber++;

        const QByteArray trimmed = line.trimmed();
        if (trimmed.startsWith("base "))
        {
            base = trimmed.simplified().split(' ')[1] == "dec" ? 10 : 16;
            relative = trimmed.endsWith("relative");
        }
        else if (relative)
        {
            // every timed line moves the clock on, also the events and bad lines left out below
            double step = 0;
            if (isNumber(trimmed.simplified().split(' ')[0], &step) && step > 0)
                clock += qRound64(step * 1000000.0);
        }

        CANFrame frame;
        QString message;
        switch (parseLine(line, &frame, &message, base))
        {
        case Frame:
            if (relative) frame.setTimeStamp(QCanBusFrame::TimeStamp(0, clock));
            result.frames.append(frame);
            break;
        case Skipped: break;
        case Bad: result.errors.append({lineNumber, message}); break;
        }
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
