#ifndef FRAMESEARCH_H
#define FRAMESEARCH_H

#include <QString>
#include <QVector>
#include "can_structs.h"

class DBC_SIGNAL;

// Finding frames in a list of frames, loaded or captured, by id, bus and data pattern.
// Nothing here touches the user interface, so the same search works on live and loaded
// traffic and can run on a worker thread.
namespace FrameSearch
{
    // A pattern for the first bytes of a frame's payload, written as space-separated
    // bytes in hex: "0A 0F ?? ?? ?? ?? ?? ??". "??" matches any byte, and a single "?"
    // matches any nibble ("A?" matches 0xA0 to 0xAF). A frame matches when its payload
    // has at least as many bytes as the pattern and every byte fits; an empty pattern
    // matches every frame.
    class DataPattern
    {
    public:
        // Reads the pattern text. On failure returns false and, when error is given,
        // says which byte could not be read ("byte 3: \"G1\" is not hex").
        bool parse(const QString &text, QString *error = nullptr);

        bool matches(const CANFrame &frame) const;
        bool matches(const QByteArray &payload) const;

        int length() const { return values.size(); }
        bool isEmpty() const { return values.isEmpty(); }

        // The pattern written back in the form parse() reads, upper case.
        QString toString() const;

    private:
        QVector<quint8> values;
        QVector<quint8> masks; // bits that must equal the value; 0x00 for "??"
    };

    // A comparison of a decoded signal value with a number, written as an operator and
    // a number: ">= 2700", "< -3.5", "== 0", "!= 1". "=" is read as "==". Equality
    // allows for the rounding of a scaled value: 0.1 * 3 equals 0.3.
    class SignalCondition
    {
    public:
        enum Operator { Less, LessOrEqual, Equal, NotEqual, GreaterOrEqual, Greater };

        // Reads the condition text. On failure returns false, keeps the previous
        // condition and, when error is given, says what is wrong with the text.
        bool parse(const QString &text, QString *error = nullptr);

        bool holds(double value) const;

        Operator op() const { return oper; }
        double value() const { return number; }

        // The condition written back in the form parse() reads.
        QString toString() const;

    private:
        Operator oper = Equal;
        double number = 0.0;
    };

    // Number of payload bytes a frame needs to hold every bit of the signal, worked out
    // the way the signal is read (Intel or Motorola order, and 32 or 64 bits for floats).
    int bytesNeeded(const DBC_SIGNAL &signal);

    // What to look for. Unset parts match every frame.
    struct Query
    {
        bool anyId = true;
        quint32 id = 0;
        int bus = -1;          // -1 for any bus
        DataPattern pattern;

        // When set, only frames of the signal's message whose payload holds the signal,
        // that carry it (for a multiplexed signal, with the right multiplexor value) and
        // whose decoded value fits the condition match. The signal belongs to a loaded
        // database and must outlive the query.
        DBC_SIGNAL *signal = nullptr;
        SignalCondition condition;

        bool matches(const CANFrame &frame) const;
    };

    // Indexes of every matching frame, in list order.
    QVector<int> findAll(const QVector<CANFrame> &frames, const Query &query);

    // Index of the next matching frame after (forward) or before (backward) the frame
    // at index from, or -1 when there is none. Pass from = -1 to search forward from the
    // first frame, or frames.size() to search backward from the last one.
    int findNext(const QVector<CANFrame> &frames, const Query &query, int from, bool forward = true);
}

#endif // FRAMESEARCH_H
