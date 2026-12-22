#ifndef TEXTSCAN_H
#define TEXTSCAN_H

#include <QByteArray>
#include <QVarLengthArray>
#include <climits>

// Helpers for the text log parsers. They work on views into the file's own bytes
// (QByteArray::fromRawData), so reading a line does not copy it or split it into new arrays.
// Two million lines have to load in a few seconds (issue #2), and copying every line and
// word was most of the time spent.
//
// A view is only valid while the array it points into is alive and unchanged.
namespace TextScan
{
    using Tokens = QVarLengthArray<QByteArray, 32>;

    // The same white space as QByteArray::trimmed() and simplified()
    inline bool isSpace(char c)
    {
        return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
    }

    inline QByteArray view(const char *begin, const char *end)
    {
        return QByteArray::fromRawData(begin, int(end - begin));
    }

    // The text without white space at either end, as a view into it.
    inline QByteArray trimmedView(const QByteArray &text)
    {
        const char *begin = text.constData();
        const char *end = begin + text.size();
        while (begin < end && isSpace(*begin)) begin++;
        while (end > begin && isSpace(end[-1])) end--;
        return view(begin, end);
    }

    // The words of the text, split at runs of white space, as views into it. Appends to
    // *tokens; gives the same words as text.simplified().split(' ') for text that has any.
    inline void tokenize(const QByteArray &text, Tokens *tokens)
    {
        const char *p = text.constData();
        const char *end = p + text.size();
        while (p < end)
        {
            while (p < end && isSpace(*p)) p++;
            const char *start = p;
            while (p < end && !isSpace(*p)) p++;
            if (p > start) tokens->append(view(start, p));
        }
    }

    inline int digitValue(char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return 99;
    }

    // Reads a whole word as a number in base 10 or 16, without sign, prefix or white space.
    // Words longer than 16 digits are refused, so the value always fits.
    inline bool readUnsigned(const QByteArray &text, int base, quint64 *value)
    {
        if (text.isEmpty() || text.size() > 16) return false;
        quint64 v = 0;
        for (char c : text)
        {
            const int digit = digitValue(c);
            if (digit >= base) return false;
            v = v * quint64(base) + quint64(digit);
        }
        *value = v;
        return true;
    }

    // Reads a decimal word with an optional sign, as QByteArray::toInt() does for a word
    // without white space: 0 and *ok false when it is not a number or does not fit an int.
    inline int toInt(const QByteArray &text, bool *ok)
    {
        *ok = false;
        const bool negative = text.startsWith('-');
        const QByteArray digits = (negative || text.startsWith('+'))
                                      ? view(text.constData() + 1, text.constData() + text.size())
                                      : text;
        quint64 value = 0;
        if (digits.size() > 10 || !readUnsigned(digits, 10, &value)) return 0;
        if (value > (negative ? quint64(INT_MAX) + 1 : quint64(INT_MAX))) return 0;
        *ok = true;
        return negative ? int(-qint64(value)) : int(value);
    }
}

#endif // TEXTSCAN_H
