#include "zipextract.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <miniz.h>

namespace ZipExtract {
namespace {

constexpr quint16 utf8Flag = 1u << 11;
constexpr quint32 eocdSig = 0x06054b50u;
constexpr quint32 zip64EocdLocatorSig = 0x07064b50u;
constexpr quint32 zip64EocdSig = 0x06064b50u;
constexpr int eocdSize = 22;
constexpr int zip64EocdLocatorSize = 20;
const QString manifestFile = QStringLiteral("manifest.json");

// 1024-based units for limit messages: KB below 1 MiB (never "0 MB"), else MB / GB.
// Whole numbers have no decimal ("2 GB"); otherwise one decimal ("1.5 GB").
QString sizeAmount(std::int64_t bytes)
{
    constexpr std::int64_t kib = 1024;
    constexpr std::int64_t mib = kib * 1024;
    constexpr std::int64_t gib = mib * 1024;
    auto formatUnit = [](double amount, const char *unit) {
        const double rounded = std::round(amount * 10.0) / 10.0;
        if (std::abs(rounded - std::round(rounded)) < 1e-9)
            return QString::number(int(std::lround(rounded))) + QLatin1Char(' ') + QString::fromLatin1(unit);
        return QString::number(rounded, 'f', 1) + QLatin1Char(' ') + QString::fromLatin1(unit);
    };
    if (bytes >= gib)
        return formatUnit(double(bytes) / double(gib), "GB");
    if (bytes >= mib)
        return formatUnit(double(bytes) / double(mib), "MB");
    const std::int64_t kb = bytes <= 0 ? 0 : std::max(std::int64_t(1), (bytes + kib - 1) / kib);
    return QString::number(kb) + QStringLiteral(" KB");
}

size_t readFromQFile(void *opaque, mz_uint64 fileOfs, void *buf, size_t n)
{
    QFile *file = static_cast<QFile *>(opaque);
    if (!file->seek(qint64(fileOfs)))
        return 0;
    const qint64 got = file->read(static_cast<char *>(buf), qint64(n));
    return got < 0 ? 0 : size_t(got);
}

quint16 readU16(const QByteArray &b, int ofs)
{
    return quint16(uchar(b[ofs])) | (quint16(uchar(b[ofs + 1])) << 8);
}

quint32 readU32(const QByteArray &b, int ofs)
{
    return quint32(uchar(b[ofs])) | (quint32(uchar(b[ofs + 1])) << 8)
           | (quint32(uchar(b[ofs + 2])) << 16) | (quint32(uchar(b[ofs + 3])) << 24);
}

quint64 readU64(const QByteArray &b, int ofs)
{
    return quint64(readU32(b, ofs)) | (quint64(readU32(b, ofs + 4)) << 32);
}

// Fast-path entry count from the end-of-central-directory record (ZIP64 when the u16 field is
// 0xFFFF), so obvious oversize archives fail before mz_zip_reader_init. A second check against
// mz_zip_reader_get_num_files after init covers ZIP64 locator / decoy-EOCD understatements.
bool eocdEntryCount(QFile *file, quint64 *count, QString *error)
{
    const qint64 size = file->size();
    if (size < eocdSize) {
        *error = QStringLiteral("cannot read %1 as a zip file").arg(QFileInfo(file->fileName()).fileName());
        return false;
    }
    const qint64 scan = std::min(size, qint64(0xffff + eocdSize));
    if (!file->seek(size - scan)) {
        *error = QStringLiteral("cannot read %1 as a zip file").arg(QFileInfo(file->fileName()).fileName());
        return false;
    }
    const QByteArray tail = file->read(scan);
    if (tail.size() != scan) {
        *error = QStringLiteral("cannot read %1 as a zip file").arg(QFileInfo(file->fileName()).fileName());
        return false;
    }
    int eocd = -1;
    for (int i = tail.size() - eocdSize; i >= 0; --i) {
        if (readU32(tail, i) != eocdSig)
            continue;
        const quint16 commentLen = readU16(tail, i + 20);
        // Comment may be followed by trailing bytes (some writers append padding).
        if (i + eocdSize + commentLen <= tail.size()) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) {
        *error = QStringLiteral("cannot read %1 as a zip file").arg(QFileInfo(file->fileName()).fileName());
        return false;
    }
    const quint16 total16 = readU16(tail, eocd + 10);
    if (total16 != 0xffff) {
        *count = total16;
        return true;
    }
    // ZIP64: locator sits immediately before the EOCD; the EOCD64 offset is absolute in the file.
    if (eocd < zip64EocdLocatorSize || readU32(tail, eocd - zip64EocdLocatorSize) != zip64EocdLocatorSig) {
        *count = total16;
        return true;
    }
    const quint64 eocd64Ofs = readU64(tail, eocd - zip64EocdLocatorSize + 8);
    if (qint64(eocd64Ofs) < 0 || qint64(eocd64Ofs) + 56 > size) {
        *count = total16;
        return true;
    }
    if (!file->seek(qint64(eocd64Ofs))) {
        *count = total16;
        return true;
    }
    const QByteArray eocd64 = file->read(56);
    if (eocd64.size() != 56 || readU32(eocd64, 0) != zip64EocdSig) {
        *count = total16;
        return true;
    }
    *count = readU64(eocd64, 32);
    return true;
}

// APPNOTE default when the UTF-8 flag is clear and the bytes are not valid UTF-8.
static const char16_t cp437ToUnicode[256] = {
    0x0000, 0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006, 0x0007, 0x0008, 0x0009, 0x000a,
    0x000b, 0x000c, 0x000d, 0x000e, 0x000f, 0x0010, 0x0011, 0x0012, 0x0013, 0x0014, 0x0015,
    0x0016, 0x0017, 0x0018, 0x0019, 0x001a, 0x001b, 0x001c, 0x001d, 0x001e, 0x001f, 0x0020,
    0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026, 0x0027, 0x0028, 0x0029, 0x002a, 0x002b,
    0x002c, 0x002d, 0x002e, 0x002f, 0x0030, 0x0031, 0x0032, 0x0033, 0x0034, 0x0035, 0x0036,
    0x0037, 0x0038, 0x0039, 0x003a, 0x003b, 0x003c, 0x003d, 0x003e, 0x003f, 0x0040, 0x0041,
    0x0042, 0x0043, 0x0044, 0x0045, 0x0046, 0x0047, 0x0048, 0x0049, 0x004a, 0x004b, 0x004c,
    0x004d, 0x004e, 0x004f, 0x0050, 0x0051, 0x0052, 0x0053, 0x0054, 0x0055, 0x0056, 0x0057,
    0x0058, 0x0059, 0x005a, 0x005b, 0x005c, 0x005d, 0x005e, 0x005f, 0x0060, 0x0061, 0x0062,
    0x0063, 0x0064, 0x0065, 0x0066, 0x0067, 0x0068, 0x0069, 0x006a, 0x006b, 0x006c, 0x006d,
    0x006e, 0x006f, 0x0070, 0x0071, 0x0072, 0x0073, 0x0074, 0x0075, 0x0076, 0x0077, 0x0078,
    0x0079, 0x007a, 0x007b, 0x007c, 0x007d, 0x007e, 0x007f, 0x00c7, 0x00fc, 0x00e9, 0x00e2,
    0x00e4, 0x00e0, 0x00e5, 0x00e7, 0x00ea, 0x00eb, 0x00e8, 0x00ef, 0x00ee, 0x00ec, 0x00c4,
    0x00c5, 0x00c9, 0x00e6, 0x00c6, 0x00f4, 0x00f6, 0x00f2, 0x00fb, 0x00f9, 0x00ff, 0x00d6,
    0x00dc, 0x00a2, 0x00a3, 0x00a5, 0x20a7, 0x0192, 0x00e1, 0x00ed, 0x00f3, 0x00fa, 0x00f1,
    0x00d1, 0x00aa, 0x00ba, 0x00bf, 0x2310, 0x00ac, 0x00bd, 0x00bc, 0x00a1, 0x00ab, 0x00bb,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551,
    0x2557, 0x255d, 0x255c, 0x255b, 0x2510, 0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c,
    0x255e, 0x255f, 0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567, 0x2568,
    0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256b, 0x256a, 0x2518, 0x250c, 0x2588,
    0x2584, 0x258c, 0x2590, 0x2580, 0x03b1, 0x00df, 0x0393, 0x03c0, 0x03a3, 0x03c3, 0x00b5,
    0x03c4, 0x03a6, 0x0398, 0x03a9, 0x03b4, 0x221e, 0x03c6, 0x03b5, 0x2229, 0x2261, 0x00b1,
    0x2265, 0x2264, 0x2320, 0x2321, 0x00f7, 0x2248, 0x00b0, 0x2219, 0x00b7, 0x221a, 0x207f,
    0x00b2, 0x25a0, 0x00a0,
};

QString decodeCp437(const QByteArray &raw)
{
    QString out;
    out.resize(raw.size());
    for (int i = 0; i < raw.size(); ++i)
        out[i] = QChar(cp437ToUnicode[uchar(raw[i])]);
    return out;
}

QString decodeEntryName(const QByteArray &raw, quint16 bitFlag)
{
    // UTF-8 flag set: always UTF-8. Without it, many tools (Finder, Info-ZIP) still
    // store UTF-8 for non-ASCII names; use UTF-8 when the bytes are valid, else CP437
    // (APPNOTE default) so decoding stays lossless (no U+FFFD).
    if (bitFlag & utf8Flag)
        return QString::fromUtf8(raw);
    const QString asUtf8 = QString::fromUtf8(raw);
    if (asUtf8.toUtf8() == raw)
        return asUtf8;
    return decodeCp437(raw);
}

// Central-directory file name for index i: full length (not truncated at NUL), refused when
// longer than miniz's filename buffer or when the name contains a NUL byte.
bool entryNameBytes(mz_zip_archive *zip, mz_uint index, QByteArray *raw, QString *error)
{
    const mz_uint need = mz_zip_reader_get_filename(zip, index, nullptr, 0);
    if (need == 0) {
        *error = QStringLiteral("cannot read the zip central directory");
        return false;
    }
    const mz_uint len = need - 1; // get_filename returns length including a trailing NUL slot
    if (len >= MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE) {
        *error = QStringLiteral("a zip entry name is too long");
        return false;
    }
    raw->resize(int(len));
    if (len > 0) {
        mz_zip_reader_get_filename(zip, index, raw->data(), len + 1);
        raw->resize(int(len)); // drop the trailing NUL get_filename writes
    }
    if (raw->contains('\0')) {
        *error = QStringLiteral("a zip entry name contains a NUL byte");
        return false;
    }
    return true;
}

bool isUnixSymlink(const mz_zip_archive_file_stat &st)
{
    const quint16 host = quint16(st.m_version_made_by >> 8);
    const quint16 mode = quint16(st.m_external_attr >> 16);
    return host == 3 && (mode & 0170000) == 0120000;
}

// Directory iff the name ends with '/' or (Unix host) the external attributes say S_IFDIR.
// The DOS directory bit alone is not used: writers set it on files by mistake.
bool isDirectoryEntry(const mz_zip_archive_file_stat &st, const QString &path)
{
    if (path.endsWith(QLatin1Char('/')))
        return true;
    const quint16 host = quint16(st.m_version_made_by >> 8);
    if (host != 3) // Unix
        return false;
    const quint16 mode = quint16(st.m_external_attr >> 16);
    return (mode & 0170000) == 0040000;
}

struct ListedEntry {
    mz_uint index = 0;
    QString path;
    bool isDir = false;
    bool isSymLink = false;
    mz_uint64 uncompressedSize = 0;
    mz_uint32 crc32 = 0;
};

struct WriteState {
    QFile *out = nullptr;
    qint64 written = 0;
    qint64 declaredSize = 0;
    bool overDeclared = false;
    bool writeFailed = false;
};

size_t writeToQFile(void *opaque, mz_uint64, const void *buf, size_t n)
{
    WriteState *state = static_cast<WriteState *>(opaque);
    // Refuse before any byte past the declared size (no partial overflow write).
    if (n == 0)
        return 0;
    const qint64 room = state->declaredSize - state->written;
    if (room <= 0 || qint64(n) > room) {
        state->overDeclared = true;
        return 0;
    }
    if (state->out->write(static_cast<const char *>(buf), qint64(n)) != qint64(n)) {
        state->writeFailed = true;
        return 0;
    }
    state->written += qint64(n);
    return n;
}

bool openZip(QFile *file, mz_zip_archive *zip, QString *error)
{
    mz_zip_zero_struct(zip);
    zip->m_pRead = readFromQFile;
    zip->m_pIO_opaque = file;
    // No central-directory filename sort: pack import walks entries by index only.
    if (!mz_zip_reader_init(zip, mz_uint64(file->size()), MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY)) {
        *error = QStringLiteral("cannot read %1 as a zip file").arg(QFileInfo(file->fileName()).fileName());
        return false;
    }
    return true;
}

bool listEntries(mz_zip_archive *zip, QList<ListedEntry> *entries, QString *error)
{
    const mz_uint count = mz_zip_reader_get_num_files(zip);
    if (count == 0) {
        *error = QStringLiteral("the zip has no entries");
        return false;
    }

    entries->clear();
    entries->reserve(int(count));
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(zip, i, &st)) {
            *error = QStringLiteral("cannot read the zip central directory");
            return false;
        }
        if (st.m_is_encrypted) {
            *error = QStringLiteral("encrypted zip entries are not supported");
            return false;
        }

        QByteArray nameBytes;
        if (!entryNameBytes(zip, i, &nameBytes, error))
            return false;

        ListedEntry entry;
        entry.index = i;
        entry.path = decodeEntryName(nameBytes, st.m_bit_flag);
        entry.isDir = isDirectoryEntry(st, entry.path);
        entry.isSymLink = isUnixSymlink(st);
        entry.uncompressedSize = st.m_uncomp_size;
        entry.crc32 = st.m_crc32;
        entries->append(entry);
    }
    return true;
}

bool findPackPrefix(const QList<ListedEntry> &entries, QString *prefix, QString *error)
{
    QStringList folders;
    bool atRoot = false;
    for (const ListedEntry &entry : entries) {
        if (entry.isDir)
            continue;
        if (entry.path == manifestFile)
            atRoot = true;
        else if (entry.path.count(QLatin1Char('/')) == 1 && entry.path.endsWith(QLatin1Char('/') + manifestFile))
            folders.append(entry.path.left(entry.path.size() - manifestFile.size()));
    }
    if (atRoot) {
        *prefix = QString();
        return true;
    }
    if (folders.size() != 1) {
        *error = folders.isEmpty()
                     ? QStringLiteral("the zip has no manifest.json at its top or in one folder")
                     : QStringLiteral("the zip holds more than one pack");
        return false;
    }
    *prefix = folders.first();
    return true;
}

void setExtractError(mz_zip_archive *zip, const ListedEntry &entry, const WriteState &state,
                     const QString &destPath, QString *error)
{
    if (state.overDeclared) {
        *error = QStringLiteral("the zip is damaged: %1 is larger than it declares").arg(entry.path);
        return;
    }
    if (state.writeFailed) {
        *error = QStringLiteral("cannot write %1: %2").arg(destPath, state.out->errorString());
        return;
    }
    const mz_zip_error err = mz_zip_peek_last_error(zip);
    if (err == MZ_ZIP_UNSUPPORTED_METHOD) {
        *error = QStringLiteral(
                     "unsupported compression method in %1 — re-zip with standard (deflate) compression")
                     .arg(entry.path);
        return;
    }
    // Iterator withholds bytes past the declared size and sets DECOMPRESSION_FAILED; a full
    // write with that error (or CRC_CHECK_FAILED) is a CRC mismatch.
    if (err == MZ_ZIP_CRC_CHECK_FAILED
        || (err == MZ_ZIP_DECOMPRESSION_FAILED && state.written == state.declaredSize)) {
        *error = QStringLiteral("CRC mismatch for %1 in the zip").arg(entry.path);
        return;
    }
    if (err == MZ_ZIP_DECOMPRESSION_FAILED) {
        *error = QStringLiteral("the zip is damaged: %1 is larger than it declares").arg(entry.path);
        return;
    }
    if (err == MZ_ZIP_UNEXPECTED_DECOMPRESSED_SIZE) {
        *error = QStringLiteral("the zip is damaged: %1 does not match the size it declares")
                     .arg(entry.path);
        return;
    }
    *error = QStringLiteral("cannot unpack %1 from the zip").arg(entry.path);
}

bool extractOne(mz_zip_archive *zip, const ListedEntry &entry, const QString &destPath,
                qint64 *totalWritten, QString *error)
{
    if (!QDir().mkpath(QFileInfo(destPath).absolutePath())) {
        *error = QStringLiteral("cannot write %1").arg(destPath);
        return false;
    }

    QFile out(destPath);
    if (!out.open(QIODevice::WriteOnly)) {
        *error = QStringLiteral("cannot write %1: %2").arg(destPath, out.errorString());
        return false;
    }

    WriteState state;
    state.out = &out;
    state.declaredSize = qint64(entry.uncompressedSize);

    // Streaming iterator: does not skip DOS-directory-bit entries, checks the local header
    // and compressed-size bounds, and never inflates a whole stream into one heap buffer.
    mz_zip_reader_extract_iter_state *iter = mz_zip_reader_extract_iter_new(zip, entry.index, 0);
    if (!iter) {
        setExtractError(zip, entry, state, destPath, error);
        return false;
    }

    QByteArray buf;
    buf.resize(64 * 1024);
    for (;;) {
        const size_t n = mz_zip_reader_extract_iter_read(iter, buf.data(), size_t(buf.size()));
        if (n == 0)
            break;
        if (writeToQFile(&state, 0, buf.constData(), n) != n)
            break;
    }
    const mz_bool finished = mz_zip_reader_extract_iter_free(iter);
    if (state.overDeclared || state.writeFailed || !finished) {
        // Corrupt deflate leaves status != DONE without setting a zip error.
        // Use peek: get_last_error clears m_last_error.
        if (!finished && mz_zip_peek_last_error(zip) == MZ_ZIP_NO_ERROR)
            mz_zip_set_last_error(zip, MZ_ZIP_DECOMPRESSION_FAILED);
        setExtractError(zip, entry, state, destPath, error);
        return false;
    }
    if (state.written != state.declaredSize) {
        *error = QStringLiteral("the zip is damaged: %1 does not match the size it declares")
                     .arg(entry.path);
        return false;
    }
    if (!out.flush()) {
        *error = QStringLiteral("cannot write %1: %2").arg(destPath, out.errorString());
        return false;
    }
    *totalWritten += state.written;
    return true;
}

} // namespace

// Collision key for pack entry paths: NFC, strip trailing '.' / ' ' per segment, then case-fold
// (APFS and Windows treat those forms as one name).
QString pathCollisionKey(const QString &rel)
{
    const QString nfc = rel.normalized(QString::NormalizationForm_C);
    QStringList parts = nfc.split(QLatin1Char('/'));
    for (QString &part : parts) {
        while (part.endsWith(QLatin1Char('.')) || part.endsWith(QLatin1Char(' ')))
            part.chop(1);
    }
    return parts.join(QLatin1Char('/')).toCaseFolded();
}

bool isSafeRelativePath(const QString &path)
{
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\'))
        || path.contains(QLatin1Char(':')))
        return false;
    const QStringList parts = path.split(QLatin1Char('/'));
    return std::none_of(parts.cbegin(), parts.cend(), [](const QString &part) {
        return part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral("..");
    });
}

bool extractTo(const QString &zipPath, const QString &destDir, const Limits &limits, QString *error)
{
    QFile file(zipPath);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot read %1 as a zip file").arg(QFileInfo(zipPath).fileName());
        return false;
    }

    quint64 eocdCount = 0;
    if (!eocdEntryCount(&file, &eocdCount, error))
        return false;
    if (eocdCount > quint64(limits.maxEntries)) {
        *error = QStringLiteral("the zip has more than %1 entries").arg(limits.maxEntries);
        return false;
    }

    mz_zip_archive zip;
    if (!openZip(&file, &zip, error))
        return false;
    const auto endZip = qScopeGuard([&] { mz_zip_reader_end(&zip); });

    // EOCD pre-check is a fast path only: ZIP64 locator counts and decoy EOCD layouts can
    // understate the total that miniz actually loads.
    if (mz_zip_reader_get_num_files(&zip) > mz_uint(limits.maxEntries)) {
        *error = QStringLiteral("the zip has more than %1 entries").arg(limits.maxEntries);
        return false;
    }

    QList<ListedEntry> entries;
    if (!listEntries(&zip, &entries, error))
        return false;

    QString prefix;
    if (!findPackPrefix(entries, &prefix, error))
        return false;

    QList<ListedEntry> files;
    QSet<QString> seenPaths;
    qint64 claimedTotal = 0;
    for (const ListedEntry &entry : entries) {
        // Whole zip path (prefix included): rejects ../, /absolute, ./ segments before
        // stripping the pack folder.
        QString fullPath = entry.path;
        if (entry.isDir && fullPath.endsWith(QLatin1Char('/')))
            fullPath.chop(1);
        if (entry.isSymLink || (!fullPath.isEmpty() && !ZipExtract::isSafeRelativePath(fullPath))) {
            *error = QStringLiteral("the zip has an entry that points outside the pack: %1").arg(entry.path);
            return false;
        }
        if (!entry.path.startsWith(prefix))
            continue;
        QString rel = entry.path.mid(prefix.size());
        if (entry.isDir && rel.endsWith(QLatin1Char('/')))
            rel.chop(1);
        if (rel.isEmpty())
            continue;
        if (entry.isDir)
            continue;
        // NFC + strip trailing '.'/' ' per segment, then case-fold: model.onnx / model.onnx. /
        // MODEL.ONNX and NFC/NFD é collide on APFS and Windows.
        const QString folded = pathCollisionKey(rel);
        if (seenPaths.contains(folded)) {
            *error = QStringLiteral("the zip has duplicate entry paths: %1").arg(entry.path);
            return false;
        }
        seenPaths.insert(folded);
        // Size limits: one place (central-directory claims), before any extract write.
        if (qint64(entry.uncompressedSize) < 0
            || qint64(entry.uncompressedSize) > limits.maxEntryUncompressedBytes) {
            *error = QStringLiteral("a file in the zip is larger than %1 unpacked")
                         .arg(sizeAmount(limits.maxEntryUncompressedBytes));
            return false;
        }
        claimedTotal += qint64(entry.uncompressedSize);
        if (claimedTotal > limits.maxTotalUncompressedBytes) {
            *error = QStringLiteral("the pack is larger than %1 unpacked")
                         .arg(sizeAmount(limits.maxTotalUncompressedBytes));
            return false;
        }
        files.append(entry);
    }

    qint64 written = 0;
    for (const ListedEntry &entry : files) {
        const QString rel = entry.path.mid(prefix.size());
        const QString dest = destDir + QLatin1Char('/') + rel;
        if (!extractOne(&zip, entry, dest, &written, error))
            return false;
    }
    // Second guard: sum of bytes written must match the central-directory claim total.
    if (written != claimedTotal) {
        *error = QStringLiteral("the zip is damaged: unpacked size does not match the central directory");
        return false;
    }

    return true;
}

} // namespace ZipExtract
