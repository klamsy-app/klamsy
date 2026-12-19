#ifndef ZIPEXTRACT_H
#define ZIPEXTRACT_H

#include <QString>

#include <cstdint>

// Streaming unzip for pack import via miniz's zip reader: limits are checked from the
// central directory and while writing each entry, so a zip bomb is stopped before the
// whole payload sits in memory or on disk.
namespace ZipExtract {

struct Limits {
#ifdef Q_OS_ANDROID
    // Phone storage and RAM: 512 MiB per entry and in total is enough for ONNX packs.
    std::int64_t maxTotalUncompressedBytes = std::int64_t(512) * 1024 * 1024;
    std::int64_t maxEntryUncompressedBytes = std::int64_t(512) * 1024 * 1024;
#else
    // Desktop: 2 GiB per entry and in total.
    std::int64_t maxTotalUncompressedBytes = std::int64_t(2) * 1024 * 1024 * 1024;
    std::int64_t maxEntryUncompressedBytes = std::int64_t(2) * 1024 * 1024 * 1024;
#endif
    int maxEntries = 256;
};

// A relative path inside the pack: no absolute paths, no "..", "." or empty segments.
bool isSafeRelativePath(const QString &path);

// Unpacks the pack in zipPath into destDir. The zip holds manifest.json and the files it
// names at its root or inside exactly one top-level folder; entries outside that prefix
// (e.g. __MACOSX/) are skipped. Symlinks, absolute paths, '..', oversize entries and too
// many entries fail with *error and write nothing that outlives destDir.
bool extractTo(const QString &zipPath, const QString &destDir, const Limits &limits, QString *error);

}

#endif // ZIPEXTRACT_H
