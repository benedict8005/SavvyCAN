#include "fileloadjob.h"
#include <QFileInfo>
#include <QTimer>
#include "asynclogloader.h"
#include "framefileio.h"
#include "logformat.h"

FileLoadJob::FileLoadJob(QObject *parent) : QObject(parent)
{
    reader = new AsyncLogLoader(this);
    connect(reader, &AsyncLogLoader::finished, this, &FileLoadJob::onReaderDone);
}

bool FileLoadJob::start(const QString &newPath)
{
    if (running) return false;
    running = true;
    filePath = newPath;
    loadedFrames.clear();
    problemText.clear();
    orderText.clear();
    formatText = FrameFileIO::detectedFormatMessage(filePath);
    ok = false;

    // The same formats autoDetectLoadFile sends to LogReader.
    const LogFormat::Format detected = LogFormat::detectFile(filePath);
    threaded = detected == LogFormat::Candump || detected == LogFormat::Asc ||
               detected == LogFormat::Trc || detected == LogFormat::GenericCsv ||
               detected == LogFormat::GvretCsv || detected == LogFormat::Blf;
    if (threaded)
        reader->start(filePath);
    else
        QTimer::singleShot(0, this, &FileLoadJob::loadWithOlderLoaders);
    return true;
}

void FileLoadJob::onReaderDone()
{
    const LogReader::Result &read = reader->result();
    if (read.frames.isEmpty() && read.format != LogFormat::Blf)
    {
        // Nothing the new parser could use, for example the long candump screen format.
        loadWithOlderLoaders();
        return;
    }
    loadedFrames = read.frames;
    problemText = read.problemSummary();
    orderText = read.orderSummary();
    // as autoDetectLoadFile: a BLF file damaged before its first frame is not loaded
    ok = !read.frames.isEmpty() || read.problems.isEmpty();
    running = false;
    emit finished();
}

void FileLoadJob::loadWithOlderLoaders()
{
    // Some of the older loaders stop the program on a file they cannot open.
    const QFileInfo info(filePath);
    if (info.isFile() && info.isReadable())
    {
        ok = FrameFileIO::autoDetectLoadFile(filePath, &loadedFrames);
        problemText = FrameFileIO::lastLoadProblems();
        orderText = FrameFileIO::lastLoadOrderNotice();
    }
    running = false;
    emit finished();
}
