#ifndef FILEUTILS_H
#define FILEUTILS_H

#include <QLatin1String>
#include <QString>
#include <QUrl>

// One form for photo locations handed to QML: a file:// URL. QML resolves a bare path against
// its qrc: base, and on Windows reads the drive letter of "C:/x.jpg" as a URL scheme.
namespace FileUtils {

// file:// URL for a local path ("C:/x.jpg" -> "file:///C:/x.jpg", "/x.jpg" -> "file:///x.jpg");
// '#' and '%' in names are percent-encoded.
inline QString localFileUrl(const QString &path)
{
    return QUrl::fromLocalFile(path).toString();
}

// file://, content:// and qrc: locations pass through; a bare local path becomes a file:// URL.
inline QString ensureFileUrl(const QString &pathOrUrl)
{
    const QUrl url(pathOrUrl);
    if (url.isLocalFile() || url.scheme() == QLatin1String("content")
            || url.scheme() == QLatin1String("qrc"))
        return pathOrUrl;
    return localFileUrl(pathOrUrl);
}

// Local path of a file:// URL; a bare path or another scheme comes back unchanged.
inline QString localPathOf(const QString &pathOrUrl)
{
    const QUrl url(pathOrUrl);
    return url.isLocalFile() ? url.toLocalFile() : pathOrUrl;
}

} // namespace FileUtils

#endif // FILEUTILS_H
