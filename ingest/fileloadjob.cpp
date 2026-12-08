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

bool FileLoadJob::start(const QString &filePath)
{
    if (running) return false;
    running = true;
    path = filePath;
    loadedFrames.clear();
    problemText.clear();
    formatText = FrameFileIO::detectedFormatMessage(path);
    ok = false;

    // The same formats autoDetectLoadFile sends to LogReader.
    const LogFormat::Format detected = LogFormat::detectFile(path);
    threaded = detected == LogFormat::Candump || detected == LogFormat::Asc ||
               detected == LogFormat::Trc || detected == LogFormat::GenericCsv;
    if (threaded)
        reader->start(path);
    else
        QTimer::singleShot(0, this, &FileLoadJob::loadWithOlderLoaders);
    return true;
}

void FileLoadJob::onReaderDone()
{
    const LogReader::Result &read = reader->result();
    if (read.frames.isEmpty())
    {
        // Nothing the new parser could use, for example the long candump screen format.
        loadWithOlderLoaders();
        return;
    }
    loadedFrames = read.frames;
    problemText = read.problemSummary();
    ok = true;
    running = false;
    emit finished();
}

void FileLoadJob::loadWithOlderLoaders()
{
    // Some of the older loaders stop the program on a file they cannot open.
    const QFileInfo info(path);
    if (info.isFile() && info.isReadable())
    {
        ok = FrameFileIO::autoDetectLoadFile(path, &loadedFrames);
        problemText = FrameFileIO::lastLoadProblems();
    }
    running = false;
    emit finished();
}
