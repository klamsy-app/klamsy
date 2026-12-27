#include "packlibrary.h"

#include <QLocale>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QtCore/private/qzipwriter_p.h>

#include <cstring>

#include <QElapsedTimer>

namespace {

using Entries = QList<QPair<QString, QByteArray>>;

QByteArray manifest(const QString &id, const QString &name, const QString &extra = QString())
{
    QString json = QStringLiteral("{\"name\": \"%1\", \"model\": \"model.onnx\"%2").arg(name, extra);
    if (!id.isNull())
        json += QStringLiteral(", \"id\": \"%1\"").arg(id);
    return (json + QLatin1Char('}')).toUtf8();
}

// Writes a zip with the given entries (path -> content).
QString writeZip(const QTemporaryDir &dir, const QString &name, const Entries &files)
{
    const QString path = dir.filePath(name);
    QZipWriter zip(path);
    for (const auto &[entry, content] : files)
        zip.addFile(entry, content);
    zip.close();
    return path;
}

void writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QStringList entries(const QString &dir)
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
}

void writeU16(QByteArray *out, quint16 v)
{
    out->append(char(v & 0xff));
    out->append(char((v >> 8) & 0xff));
}

void writeU32(QByteArray *out, quint32 v)
{
    out->append(char(v & 0xff));
    out->append(char((v >> 8) & 0xff));
    out->append(char((v >> 16) & 0xff));
    out->append(char((v >> 24) & 0xff));
}

void writeU64(QByteArray *out, quint64 v)
{
    writeU32(out, quint32(v & 0xffffffffu));
    writeU32(out, quint32(v >> 32));
}

quint32 crc32Of(const QByteArray &data)
{
    // IEEE CRC-32 (same polynomial as zip / miniz), computed in the test so the
    // crafted archive needs no zlib link.
    quint32 crc = 0xffffffffu;
    for (unsigned char b : data) {
        crc ^= b;
        for (int i = 0; i < 8; ++i)
            crc = (crc >> 1) ^ (0xedb88320u & (~(crc & 1u) + 1u));
    }
    return ~crc;
}

struct CraftedEntry {
    QByteArray name; // exact central/local file name bytes (may contain NUL)
    QByteArray content; // uncompressed bytes (CRC/size); empty when compressed-only
    QByteArray compressed; // if non-empty with method 8, stored as the deflate stream
    quint16 method = 0;
    quint16 bitFlag = 0;
    quint16 versionMadeBy = (3u << 8) | 20; // Unix
    quint32 externalAttr = 0100644u << 16;
    qint64 cdUncompSize = -1; // if >= 0, central-directory uncompressed size
    qint64 zip64CompSize = -1; // if >= 0 with zip64Sizes, ZIP64 compressed size
    quint32 forcedCrc = 0;
    bool useForcedCrc = false;
    QByteArray extra; // central (and local) extra field
    bool zip64Sizes = false; // 0xffffffff sizes + ZIP64 extra from content/comp sizes
};

// Minimal zip built in the test (no committed binary).
QString writeCraftedZipRaw(const QTemporaryDir &dir, const QString &name, const QList<CraftedEntry> &files,
                           int eocdEntryCount = -1)
{
    QByteArray local;
    QByteArray central;
    quint32 offset = 0;
    for (const CraftedEntry &e : files) {
        const QByteArray payload = !e.compressed.isEmpty() ? e.compressed : e.content;
        const quint32 realComp = quint32(payload.size());
        const quint32 realUncomp = quint32(e.content.size());
        const quint32 crc = e.useForcedCrc ? e.forcedCrc : crc32Of(e.content);
        quint32 compSize = realComp;
        quint32 uncompCd = e.cdUncompSize >= 0 ? quint32(e.cdUncompSize) : realUncomp;
        QByteArray extra = e.extra;
        if (e.zip64Sizes) {
            compSize = 0xffffffffu;
            uncompCd = 0xffffffffu;
            QByteArray zip64;
            writeU16(&zip64, 1); // ZIP64 extended information
            writeU16(&zip64, 16);
            const quint64 u = e.cdUncompSize >= 0 ? quint64(e.cdUncompSize) : quint64(realUncomp);
            const quint64 c = e.zip64CompSize >= 0 ? quint64(e.zip64CompSize) : quint64(realComp);
            writeU32(&zip64, quint32(u & 0xffffffffu));
            writeU32(&zip64, quint32(u >> 32));
            writeU32(&zip64, quint32(c & 0xffffffffu));
            writeU32(&zip64, quint32(c >> 32));
            extra = zip64 + extra;
        }

        writeU32(&local, 0x04034b50u);
        writeU16(&local, 20);
        writeU16(&local, e.bitFlag);
        writeU16(&local, e.method);
        writeU16(&local, 0);
        writeU16(&local, 0);
        writeU32(&local, crc);
        writeU32(&local, e.zip64Sizes ? 0xffffffffu : realComp);
        writeU32(&local, e.zip64Sizes ? 0xffffffffu : realUncomp);
        writeU16(&local, quint16(e.name.size()));
        writeU16(&local, quint16(extra.size()));
        local.append(e.name);
        local.append(extra);
        local.append(payload);

        writeU32(&central, 0x02014b50u);
        writeU16(&central, e.versionMadeBy);
        writeU16(&central, 20);
        writeU16(&central, e.bitFlag);
        writeU16(&central, e.method);
        writeU16(&central, 0);
        writeU16(&central, 0);
        writeU32(&central, crc);
        writeU32(&central, compSize);
        writeU32(&central, uncompCd);
        writeU16(&central, quint16(e.name.size()));
        writeU16(&central, quint16(extra.size()));
        writeU16(&central, 0);
        writeU16(&central, 0);
        writeU16(&central, 0);
        writeU32(&central, e.externalAttr);
        writeU32(&central, offset);
        central.append(e.name);
        central.append(extra);

        offset = quint32(local.size());
    }
    const int entriesForEocd = eocdEntryCount >= 0 ? eocdEntryCount : files.size();
    QByteArray eocd;
    writeU32(&eocd, 0x06054b50u);
    writeU16(&eocd, 0);
    writeU16(&eocd, 0);
    writeU16(&eocd, quint16(entriesForEocd));
    writeU16(&eocd, quint16(entriesForEocd));
    writeU32(&eocd, quint32(central.size()));
    writeU32(&eocd, quint32(local.size()));
    writeU16(&eocd, 0);

    const QString path = dir.filePath(name);
    QFile out(path);
    out.open(QIODevice::WriteOnly);
    out.write(local);
    out.write(central);
    out.write(eocd);
    out.close();
    return path;
}

// ZIP64 end records after local+central. eocdTotal16 is the u16 EOCD entry count (1 bypasses
// the ZIP64 branch of the pre-check; 0xFFFF forces it). locatorZip64Ofs overrides the locator's
// EOCD64 pointer (-1 = the real EOCD64 immediately before the locator).
QString writeCraftedZipWithZip64Eocd(const QTemporaryDir &dir, const QString &name,
                                     const QList<CraftedEntry> &files, quint16 eocdTotal16,
                                     qint64 locatorZip64Ofs = -1, quint64 eocd64EntryCount = 0,
                                     const QByteArray &trailingAfterEocd = QByteArray())
{
    QByteArray local;
    QByteArray central;
    quint32 offset = 0;
    for (const CraftedEntry &e : files) {
        const QByteArray payload = !e.compressed.isEmpty() ? e.compressed : e.content;
        const quint32 realComp = quint32(payload.size());
        const quint32 realUncomp = quint32(e.content.size());
        const quint32 crc = e.useForcedCrc ? e.forcedCrc : crc32Of(e.content);
        writeU32(&local, 0x04034b50u);
        writeU16(&local, 20);
        writeU16(&local, e.bitFlag);
        writeU16(&local, e.method);
        writeU16(&local, 0);
        writeU16(&local, 0);
        writeU32(&local, crc);
        writeU32(&local, realComp);
        writeU32(&local, realUncomp);
        writeU16(&local, quint16(e.name.size()));
        writeU16(&local, 0);
        local.append(e.name);
        local.append(payload);

        writeU32(&central, 0x02014b50u);
        writeU16(&central, e.versionMadeBy);
        writeU16(&central, 20);
        writeU16(&central, e.bitFlag);
        writeU16(&central, e.method);
        writeU16(&central, 0);
        writeU16(&central, 0);
        writeU32(&central, crc);
        writeU32(&central, realComp);
        writeU32(&central, e.cdUncompSize >= 0 ? quint32(e.cdUncompSize) : realUncomp);
        writeU16(&central, quint16(e.name.size()));
        writeU16(&central, 0);
        writeU16(&central, 0);
        writeU16(&central, 0);
        writeU16(&central, 0);
        writeU32(&central, e.externalAttr);
        writeU32(&central, offset);
        central.append(e.name);
        offset = quint32(local.size());
    }

    const quint64 cdOfs = quint64(local.size());
    const quint64 cdSize = quint64(central.size());
    const quint64 realCount = eocd64EntryCount > 0 ? eocd64EntryCount : quint64(files.size());
    const quint64 eocd64Ofs = cdOfs + cdSize;

    QByteArray eocd64;
    writeU32(&eocd64, 0x06064b50u);
    writeU64(&eocd64, 44); // size of rest of record
    writeU16(&eocd64, 45);
    writeU16(&eocd64, 45);
    writeU32(&eocd64, 0);
    writeU32(&eocd64, 0);
    writeU64(&eocd64, realCount);
    writeU64(&eocd64, realCount);
    writeU64(&eocd64, cdSize);
    writeU64(&eocd64, cdOfs);

    const quint64 locatorOfs = eocd64Ofs + quint64(eocd64.size());
    const quint64 pointed64 = locatorZip64Ofs >= 0 ? quint64(locatorZip64Ofs) : eocd64Ofs;
    QByteArray locator;
    writeU32(&locator, 0x07064b50u);
    writeU32(&locator, 0);
    writeU64(&locator, pointed64);
    writeU32(&locator, 1);

    QByteArray eocd;
    writeU32(&eocd, 0x06054b50u);
    writeU16(&eocd, 0);
    writeU16(&eocd, 0);
    writeU16(&eocd, eocdTotal16);
    writeU16(&eocd, eocdTotal16);
    writeU32(&eocd, 0xffffffffu);
    writeU32(&eocd, 0xffffffffu);
    writeU16(&eocd, 0);

    const QString path = dir.filePath(name);
    QFile out(path);
    out.open(QIODevice::WriteOnly);
    out.write(local);
    out.write(central);
    out.write(eocd64);
    out.write(locator);
    out.write(eocd);
    out.write(trailingAfterEocd);
    out.close();
    return path;
}

// Minimal zip built in the test (no committed binary). method 0 = store, 8 = raw deflate
// (compressed holds the deflate stream; content is the uncompressed bytes for CRC/size).
// If liedUncompressedForPath is set, that entry's central-directory uncompressed size is the
// lied value so an under-reported bomb is caught while streaming. If
// forcedCrcForPath is set, both local and central CRC fields use forcedCrc
// (for a deliberate mismatch after flipping payload bytes, or a wrong stored CRC).
QString writeCraftedZip(const QTemporaryDir &dir, const QString &name, const Entries &files,
                        quint16 method = 0, const QByteArray &compressedForLast = QByteArray(),
                        const QString &liedUncompressedForPath = QString(),
                        qint64 liedUncompressed = -1,
                        const QString &forcedCrcForPath = QString(),
                        quint32 forcedCrc = 0)
{
    QList<CraftedEntry> raw;
    for (int i = 0; i < files.size(); ++i) {
        CraftedEntry e;
        e.name = files[i].first.toUtf8();
        e.content = files[i].second;
        const bool useCompressed = method == 8 && i == files.size() - 1 && !compressedForLast.isEmpty();
        if (useCompressed) {
            e.method = 8;
            e.compressed = compressedForLast;
        }
        if (files[i].first == liedUncompressedForPath && liedUncompressed >= 0)
            e.cdUncompSize = liedUncompressed;
        if (files[i].first == forcedCrcForPath) {
            e.useForcedCrc = true;
            e.forcedCrc = forcedCrc;
        }
        raw.append(e);
    }
    return writeCraftedZipRaw(dir, name, raw);
}

// Clears the UTF-8 (EFS) flag on every local and central header (Finder/Info-ZIP style).
void clearUtf8Flags(const QString &zipPath)
{
    QFile file(zipPath);
    QVERIFY(file.open(QIODevice::ReadWrite));
    QByteArray data = file.readAll();
    for (const QByteArray &sig : {QByteArray("PK\x03\x04"), QByteArray("PK\x01\x02")}) {
        const int flagOfs = sig == QByteArray("PK\x03\x04") ? 6 : 8;
        int i = 0;
        while ((i = data.indexOf(sig, i)) >= 0) {
            const quint16 flags = quint16(uchar(data[i + flagOfs]))
                                  | (quint16(uchar(data[i + flagOfs + 1])) << 8);
            const quint16 cleared = flags & ~quint16(0x800);
            data[i + flagOfs] = char(cleared & 0xff);
            data[i + flagOfs + 1] = char((cleared >> 8) & 0xff);
            i += 4;
        }
    }
    file.seek(0);
    file.write(data);
    file.resize(data.size());
}

QByteArray mixedCompressibility(int size, double zeroFrac, quint32 seed)
{
    QByteArray data;
    data.resize(size);
    quint32 state = seed ? seed : 1u;
    auto next = [&]() {
        state = state * 1664525u + 1013904223u;
        return state;
    };
    for (int i = 0; i < size; ++i)
        data[i] = char(next() & 0xff);
    for (int blk = 0; blk < size; blk += 4096) {
        state = state * 1664525u + 1013904223u;
        const double u = (state >> 8) / double(1u << 24);
        if (u < zeroFrac) {
            const int n = qMin(4096, size - blk);
            memset(data.data() + blk, 0, size_t(n));
        }
    }
    return data;
}

// Raw deflate (ZIP method 8) of n zero bytes, for the DOS-dir-bit bomb tests
QByteArray rawDeflateZeros(int n)
{
    // qCompress adds a 4-byte length and a 2-byte zlib header before the deflate stream, and a
    // 4-byte checksum after it
    constexpr int before = 6;
    constexpr int after = 4;
    const QByteArray packed = qCompress(QByteArray(n, '\0'));
    return packed.mid(before, packed.size() - before - after);
}

bool zipDirectory(const QString &zipPath, const QString &sourceDir, QString *error)
{
    QZipWriter zip(zipPath);
    const QString root = QFileInfo(sourceDir).canonicalFilePath();
    if (root.isEmpty()) {
        *error = QStringLiteral("missing directory %1").arg(sourceDir);
        return false;
    }
    QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
    const QString prefix = root + QLatin1Char('/');
    while (it.hasNext()) {
        const QString filePath = QFileInfo(it.next()).canonicalFilePath();
        QFile in(filePath);
        if (!in.open(QIODevice::ReadOnly)) {
            *error = in.errorString();
            return false;
        }
        zip.addFile(filePath.mid(prefix.size()), in.readAll());
    }
    zip.close();
    return zip.status() == QZipWriter::NoError;
}

}

class TestPackLibrary : public QObject
{
    Q_OBJECT

private slots:
    void installsAPackAtTheZipRoot()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QString zip = writeZip(dir, QStringLiteral("p.zip"),
                                     {{QStringLiteral("manifest.json"), manifest(QStringLiteral("demo"), QStringLiteral("Demo"))},
                                      {QStringLiteral("model.onnx"), QByteArray("model")}});
        QString error;
        QCOMPARE(PackLibrary::installZip(zip, install, {}, &error), std::optional<QString>(QStringLiteral("demo")));
        QVERIFY(error.isEmpty());
        QCOMPARE(entries(install), QStringList{QStringLiteral("demo")});
        QCOMPARE(entries(install + QStringLiteral("/demo")),
                 (QStringList{QStringLiteral("manifest.json"), QStringLiteral("model.onnx")}));
    }

    void installsAZippedPackFolder()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QString zip = writeZip(dir, QStringLiteral("p.zip"),
                                     {{QStringLiteral("coco/manifest.json"), manifest(QStringLiteral("coco"), QStringLiteral("COCO"))},
                                      {QStringLiteral("coco/model.onnx"), QByteArray("model")},
                                      {QStringLiteral("coco/sub/notes.txt"), QByteArray("n")},
                                      {QStringLiteral("__MACOSX/coco/._model.onnx"), QByteArray("x")}});
        QString error;
        QVERIFY2(PackLibrary::installZip(zip, install, {}, &error), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("coco")});
        QVERIFY(QFile::exists(install + QStringLiteral("/coco/sub/notes.txt")));
    }

    void replacesAnInstalledPackWithTheSameId()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/demo/stale.txt"), "old");
        writeFile(install + QStringLiteral("/.import-abc/x"), "left over");
        const QString zip = writeZip(dir, QStringLiteral("p.zip"),
                                     {{QStringLiteral("manifest.json"), manifest(QStringLiteral("demo"), QStringLiteral("Demo 2"))},
                                      {QStringLiteral("model.onnx"), QByteArray("model")}});
        QString error;
        QVERIFY2(PackLibrary::installZip(zip, install, {}, &error), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("demo")});
        QVERIFY(!QFile::exists(install + QStringLiteral("/demo/stale.txt")));
        QCOMPARE(PackLibrary::list(QString(), install).first().name, QStringLiteral("Demo 2"));
    }

    void refusesABadZip_data()
    {
        QTest::addColumn<Entries>("files");
        QTest::addColumn<QString>("error"); // a regular expression
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QByteArray model("model");
        const QPair<QString, QByteArray> okManifest{QStringLiteral("manifest.json"), ok};
        const QPair<QString, QByteArray> okModel{QStringLiteral("model.onnx"), model};
        auto withManifest = [&](const QString &id) {
            return Entries{{QStringLiteral("manifest.json"), manifest(id, QStringLiteral("x"))}, okModel};
        };

        QTest::newRow("no manifest") << Entries{okModel} << QStringLiteral("no manifest.json");
        QTest::newRow("manifest too deep") << Entries{{QStringLiteral("a/b/manifest.json"), ok}}
                                           << QStringLiteral("no manifest.json");
        QTest::newRow("two packs") << Entries{{QStringLiteral("a/manifest.json"), ok}, {QStringLiteral("b/manifest.json"), ok}}
                                   << QStringLiteral("more than one pack");
        QTest::newRow("parent path") << Entries{okManifest, okModel, {QStringLiteral("../evil.txt"), model}}
                                     << QStringLiteral("outside the pack");
        QTest::newRow("absolute path") << Entries{okManifest, okModel, {QStringLiteral("/tmp/evil.txt"), model}}
                                       << QStringLiteral("outside the pack");
        QTest::newRow("no model") << Entries{okManifest} << QStringLiteral("has no model.onnx");
        QTest::newRow("no id") << withManifest(QString()) << QStringLiteral("needs an \"id\"");
        QTest::newRow("bad id") << withManifest(QStringLiteral("a/b")) << QStringLiteral("needs an \"id\"");
        QTest::newRow("dot id") << withManifest(QStringLiteral("..")) << QStringLiteral("needs an \"id\"");
        QTest::newRow("reserved id") << withManifest(QStringLiteral("builtin"))
                                     << QStringLiteral("belongs to the built-in pack");
        QTest::newRow("unnamed built-in id") << withManifest(QStringLiteral("bundled"))
                                             << QStringLiteral("belongs to the built-in pack");
        QTest::newRow("invalid manifest")
            << Entries{{QStringLiteral("manifest.json"),
                        manifest(QStringLiteral("demo"), QStringLiteral("x"), QStringLiteral(", \"format\": \"ssd\""))},
                       okModel}
            << QStringLiteral("unsupported format");
    }

    void refusesABadZip()
    {
        QFETCH(Entries, files);
        QFETCH(QString, error);
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/demo/manifest.json"), manifest(QStringLiteral("demo"), QStringLiteral("Kept")));
        const QString zip = writeZip(dir, QStringLiteral("p.zip"), files);

        QString message;
        QVERIFY(!PackLibrary::installZip(zip, install, {QStringLiteral("builtin")}, &message));
        QVERIFY2(message.contains(QRegularExpression(error)), qPrintable(message));
        // Nothing changed: the installed pack is kept, no staging folder is left, nothing
        // was written next to the install folder.
        QCOMPARE(entries(install), QStringList{QStringLiteral("demo")});
        QCOMPARE(entries(install + QStringLiteral("/demo")), QStringList{QStringLiteral("manifest.json")});
        QCOMPARE(entries(dir.path()), (QStringList{QStringLiteral("p.zip"), QStringLiteral("packs")}));
    }

    void refusesAFileThatIsNotAZip()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath(QStringLiteral("p.zip")), "not a zip");
        QString error;
        QVERIFY(!PackLibrary::installZip(dir.filePath(QStringLiteral("p.zip")), dir.filePath(QStringLiteral("packs")), {}, &error));
        QVERIFY2(error.contains(QStringLiteral("cannot read")), qPrintable(error));
    }

    void listsBundledFirstThenInstalledByName()
    {
        QTemporaryDir dir;
        const QString bundled = dir.filePath(QStringLiteral("bundled"));
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(bundled + QStringLiteral("/manifest.json"), manifest(QString(), QStringLiteral("Zeta")));
        writeFile(install + QStringLiteral("/b/manifest.json"), manifest(QStringLiteral("b"), QStringLiteral("Beta")));
        writeFile(install + QStringLiteral("/a/manifest.json"), manifest(QStringLiteral("a"), QStringLiteral("Gamma")));
        writeFile(install + QStringLiteral("/c/manifest.json"), manifest(QStringLiteral("other"), QStringLiteral("Alpha")));
        writeFile(install + QStringLiteral("/d/manifest.json"), "{");
        writeFile(install + QStringLiteral("/.import-x/manifest.json"), manifest(QStringLiteral(".import-x"), QStringLiteral("A")));

        QStringList errors;
        const QList<ModelPack> packs = PackLibrary::list(bundled, install, &errors);
        QCOMPARE(packs.size(), 3);
        QCOMPARE(PackLibrary::keyOf(packs[0]), QStringLiteral("bundled"));
        QCOMPARE(packs[1].id, QStringLiteral("b"));
        QCOMPARE(packs[2].id, QStringLiteral("a"));
        QCOMPARE(errors.size(), 2); // the id that does not match its folder, the broken manifest
    }

    void namesThePackInTheAppsLanguage()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath(QStringLiteral("manifest.json")),
                  R"({"id": "demo", "name": "Things", "model": "model.onnx", "format": "rfdetr",
                      "notice": "Check it.",
                      "translations": {"uk": {"name": "Речі", "notice": "Перевірте."}}})");
        const QLocale before;
        QString error;

        QLocale::setDefault(QLocale(QLocale::Ukrainian, QLocale::Ukraine));
        const auto ukrainian = ModelPack::load(dir.path(), &error);
        QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
        const auto german = ModelPack::load(dir.path(), &error);
        QLocale::setDefault(before);

        QVERIFY2(ukrainian && german, qPrintable(error));
        QCOMPARE(ukrainian->name, QStringLiteral("Речі"));
        QCOMPARE(ukrainian->notice, QStringLiteral("Перевірте."));
        QCOMPARE(german->name, QStringLiteral("Things"));
        QCOMPARE(german->notice, QStringLiteral("Check it."));
    }

    void listsWithoutABundledPack()
    {
        QTemporaryDir dir;
        QStringList errors;
        QVERIFY(PackLibrary::list(dir.filePath(QStringLiteral("none")), dir.filePath(QStringLiteral("packs")), &errors).isEmpty());
        QVERIFY(errors.isEmpty());
    }

    void removesAnInstalledPack()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/demo/manifest.json"), "{}");
        QString error;
        QVERIFY(!PackLibrary::remove(install, QStringLiteral(".."), &error));
        QVERIFY(!PackLibrary::remove(install, QStringLiteral("other"), &error));
        QVERIFY(PackLibrary::remove(install, QStringLiteral("demo"), &error));
        QVERIFY(entries(install).isEmpty());
        QVERIFY(QDir(dir.path()).exists());
    }

    void recoversAPackWhoseReplacementWasCutOff()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        // Killed between moving "demo" aside and moving its replacement in
        writeFile(install + QStringLiteral("/.old-a/manifest.json"), manifest(QStringLiteral("demo"), QStringLiteral("Demo")));
        writeFile(install + QStringLiteral("/.import-a/manifest.json"), manifest(QStringLiteral("demo"), QStringLiteral("New")));
        // Killed after the replacement was moved in, before the old one was deleted
        writeFile(install + QStringLiteral("/kept/manifest.json"), manifest(QStringLiteral("kept"), QStringLiteral("New")));
        writeFile(install + QStringLiteral("/.old-b/manifest.json"), manifest(QStringLiteral("kept"), QStringLiteral("Old")));
        writeFile(install + QStringLiteral("/.old-c/manifest.json"), "{");

        PackLibrary::recoverInterruptedImports(install);
        QCOMPARE(entries(install), (QStringList{QStringLiteral("demo"), QStringLiteral("kept")}));
        QVERIFY(QFile(install + QStringLiteral("/demo/manifest.json")).open(QIODevice::ReadOnly));
        QVERIFY(PackLibrary::list(QString(), install).size() == 2);
        QFile kept(install + QStringLiteral("/kept/manifest.json"));
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QVERIFY(kept.readAll().contains("New"));
    }
    void installsAPackThatIsOnlyAManifest()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QJsonObject manifest{{QStringLiteral("id"), QStringLiteral("rf")},
                                   {QStringLiteral("name"), QStringLiteral("Roboflow")},
                                   {QStringLiteral("cloud"), QJsonObject{{QStringLiteral("service"), QStringLiteral("roboflow")},
                                                                         {QStringLiteral("model"), QStringLiteral("proj/3")}}}};
        QString error;
        QCOMPARE(PackLibrary::installManifest(manifest, install, {}, &error), std::optional<QString>(QStringLiteral("rf")));
        QCOMPARE(entries(install), QStringList{QStringLiteral("rf")});
        const QList<ModelPack> packs = PackLibrary::list(QString(), install);
        QCOMPARE(packs.size(), 1);
        QVERIFY(packs.first().cloud.has_value());

        // The same id replaces the pack; nothing is left over
        QJsonObject renamed = manifest;
        renamed[QStringLiteral("name")] = QStringLiteral("Roboflow 2");
        QVERIFY2(PackLibrary::installManifest(renamed, install, {}, &error), qPrintable(error));
        QCOMPARE(PackLibrary::list(QString(), install).first().name, QStringLiteral("Roboflow 2"));
        QCOMPARE(QDir(install).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{QStringLiteral("rf")});
    }

    void aManifestIdCannotLeaveTheInstallFolder()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        QString error;
        for (const QString &id : {QStringLiteral("../escape"), QStringLiteral("a/b"), QStringLiteral(".hidden"), QString(65, QLatin1Char('a'))}) {
            const QJsonObject manifest{{QStringLiteral("id"), id},
                                       {QStringLiteral("cloud"), QJsonObject{{QStringLiteral("service"), QStringLiteral("roboflow")},
                                                                             {QStringLiteral("model"), QStringLiteral("proj/3")}}}};
            QVERIFY2(!PackLibrary::installManifest(manifest, install, {}, &error), qPrintable(id));
        }
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("escape"))));
        QVERIFY(QDir(install).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }

    void refusesAnInvalidOrReservedManifest()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        QString error;
        // No model and no cloud section
        QVERIFY(!PackLibrary::installManifest(QJsonObject{{QStringLiteral("id"), QStringLiteral("x")}}, install, {}, &error));
        QVERIFY(!error.isEmpty());
        const QJsonObject cloud{{QStringLiteral("id"), QStringLiteral("builtin")},
                                {QStringLiteral("cloud"), QJsonObject{{QStringLiteral("service"), QStringLiteral("roboflow")},
                                                                      {QStringLiteral("model"), QStringLiteral("proj/3")}}}};
        QVERIFY(!PackLibrary::installManifest(cloud, install, {QStringLiteral("builtin")}, &error));
        QVERIFY(error.contains(QStringLiteral("built-in")));
        QVERIFY(entries(install).isEmpty());
        QVERIFY(QDir(install).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }

    // Pack and class names are shown in controls that may render rich text
    void refusesMarkupInNames()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QJsonObject cloud{{QStringLiteral("service"), QStringLiteral("roboflow")},
                                {QStringLiteral("model"), QStringLiteral("proj/3")}};
        QString error;
        QVERIFY(!PackLibrary::installManifest(
            QJsonObject{{QStringLiteral("id"), QStringLiteral("m1")},
                        {QStringLiteral("name"), QStringLiteral("<img src=\"https://x.example/t.png\">")},
                        {QStringLiteral("cloud"), cloud}},
            install, {}, &error));
        QVERIFY2(error.contains(QStringLiteral("'<'")), qPrintable(error));

        QVERIFY2(PackLibrary::installManifest(QJsonObject{{QStringLiteral("id"), QStringLiteral("m2")},
                                                          {QStringLiteral("name"), QStringLiteral("Ok")},
                                                          {QStringLiteral("cloud"), cloud}},
                                              install, {}, &error),
                 qPrintable(error));
        QVERIFY(!PackLibrary::setLabels(install, QStringLiteral("m2"),
                                        QJsonObject{{QStringLiteral("0"), QStringLiteral("<b>x</b>")}},
                                        &error));
        QVERIFY2(error.contains(QStringLiteral("'<'")), qPrintable(error));
    }

    // Windows refuses to replace a file that is still open, so this can only fail there
    void setLabelsReplacesASeparateLabelsFile()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QString pack = install + QStringLiteral("/sep");
        QVERIFY(QDir().mkpath(pack));
        const auto write = [&](const QString &name, const QByteArray &data) {
            QFile file(pack + QLatin1Char('/') + name);
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        QVERIFY(write(QStringLiteral("model.onnx"), "model"));
        QVERIFY(write(QStringLiteral("labels.json"), "{\"0\": \"before\"}"));
        QVERIFY(write(QStringLiteral("manifest.json"),
                      "{\"id\": \"sep\", \"name\": \"Separate\", \"model\": \"model.onnx\", "
                      "\"labels\": \"labels.json\"}"));
        QString error;
        QVERIFY2(PackLibrary::setLabels(install, QStringLiteral("sep"),
                                        QJsonObject{{QStringLiteral("0"), QStringLiteral("after")}}, &error),
                 qPrintable(error));
        const auto packs = PackLibrary::list(QString(), install);
        QCOMPARE(packs.size(), 1);
        QCOMPARE(packs.first().labels.value(0).name, QStringLiteral("after"));
    }

    void setLabelsWritesInlineAndClearsThem()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QJsonObject manifest{{QStringLiteral("id"), QStringLiteral("rf")},
                                   {QStringLiteral("name"), QStringLiteral("Roboflow")},
                                   {QStringLiteral("cloud"), QJsonObject{{QStringLiteral("service"), QStringLiteral("roboflow")},
                                                                         {QStringLiteral("model"), QStringLiteral("proj/3")}}}};
        QString error;
        QVERIFY2(PackLibrary::installManifest(manifest, install, {}, &error), qPrintable(error));

        const QJsonObject labels{{QStringLiteral("16"), QStringLiteral("helmet")},
                                 {QStringLiteral("17"), QStringLiteral("vest")}};
        QVERIFY2(PackLibrary::setLabels(install, QStringLiteral("rf"), labels, &error), qPrintable(error));
        auto packs = PackLibrary::list(QString(), install);
        QCOMPARE(packs.size(), 1);
        QCOMPARE(packs.first().labels.value(16).name, QStringLiteral("helmet"));
        QCOMPARE(packs.first().labels.value(17).name, QStringLiteral("vest"));
        // Other manifest fields stay put
        QCOMPARE(packs.first().name, QStringLiteral("Roboflow"));
        QCOMPARE(packs.first().cloud->model, QStringLiteral("proj/3"));

        QVERIFY2(PackLibrary::setLabels(install, QStringLiteral("rf"), {}, &error), qPrintable(error));
        packs = PackLibrary::list(QString(), install);
        QVERIFY(packs.first().labels.isEmpty());
        QFile file(install + QStringLiteral("/rf/manifest.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!QJsonDocument::fromJson(file.readAll()).object().contains(QStringLiteral("labels")));
    }

    void setLabelsRewritesALabelsFileAndRollsBackABadOne()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/demo/model.onnx"), QByteArray("model"));
        writeFile(install + QStringLiteral("/demo/labels.json"),
                  QByteArray("{\"1\": \"person\"}"));
        writeFile(install + QStringLiteral("/demo/manifest.json"),
                  QByteArray("{\"id\": \"demo\", \"name\": \"Demo\", \"model\": \"model.onnx\", "
                             "\"labels\": \"labels.json\"}"));

        QString error;
        const QJsonObject labels{{QStringLiteral("1"), QStringLiteral("human")},
                                 {QStringLiteral("18"), QStringLiteral("dog")}};
        QVERIFY2(PackLibrary::setLabels(install, QStringLiteral("demo"), labels, &error), qPrintable(error));
        const auto packs = PackLibrary::list(QString(), install);
        QCOMPARE(packs.first().labels.value(1).name, QStringLiteral("human"));
        QCOMPARE(packs.first().labels.value(18).name, QStringLiteral("dog"));
        // Still a file reference, not inlined
        QFile manifest(install + QStringLiteral("/demo/manifest.json"));
        QVERIFY(manifest.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(manifest.readAll()).object().value(QStringLiteral("labels")).toString(),
                 QStringLiteral("labels.json"));

        // A labels object ModelPack refuses must leave the previous names
        const QJsonObject bad{{QStringLiteral("x"), QStringLiteral("nope")}};
        QVERIFY(!PackLibrary::setLabels(install, QStringLiteral("demo"), bad, &error));
        QVERIFY(error.contains(QStringLiteral("not valid")));
        QCOMPARE(PackLibrary::list(QString(), install).first().labels.value(1).name, QStringLiteral("human"));
    }

    void setLabelsRefusesAMissingOrBundledLookingId()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        QString error;
        QVERIFY(!PackLibrary::setLabels(install, QStringLiteral("missing"), {{QStringLiteral("1"), QStringLiteral("a")}}, &error));
        QVERIFY(!PackLibrary::setLabels(install, QStringLiteral("../x"), {{QStringLiteral("1"), QStringLiteral("a")}}, &error));
        QVERIFY(entries(install).isEmpty());
    }

    void refusesZipBombsAndSymlinks_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::newRow("too many entries") << QStringLiteral("entries");
        QTest::newRow("single entry over limit") << QStringLiteral("entry");
        QTest::newRow("total over limit") << QStringLiteral("total");
        QTest::newRow("symlink") << QStringLiteral("symlink");
        QTest::newRow("under-reported size") << QStringLiteral("lied");
        QTest::newRow("crc mismatch") << QStringLiteral("crc");
    }

    void refusesZipBombsAndSymlinks()
    {
        QFETCH(QString, kind);
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));

        ZipExtract::Limits limits;
        limits.maxEntries = 4;
        limits.maxEntryUncompressedBytes = 100;
        limits.maxTotalUncompressedBytes = 150;

        QString zip;
        QString expect;
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QByteArray model("model");
        if (kind == QLatin1String("entries")) {
            Entries files{{QStringLiteral("manifest.json"), ok}, {QStringLiteral("model.onnx"), model}};
            for (int i = 0; i < 5; ++i)
                files.append({QStringLiteral("extra%1.bin").arg(i), QByteArray("x")});
            zip = writeZip(dir, QStringLiteral("p.zip"), files);
            expect = QStringLiteral("more than");
        } else if (kind == QLatin1String("entry")) {
            zip = writeZip(dir, QStringLiteral("p.zip"),
                           {{QStringLiteral("manifest.json"), ok},
                            {QStringLiteral("model.onnx"), QByteArray(200, 'm')}});
            expect = QStringLiteral("larger than");
        } else if (kind == QLatin1String("total")) {
            zip = writeZip(dir, QStringLiteral("p.zip"),
                           {{QStringLiteral("manifest.json"), ok},
                            {QStringLiteral("model.onnx"), QByteArray(80, 'm')},
                            {QStringLiteral("extra.bin"), QByteArray(80, 'e')}});
            expect = QStringLiteral("larger than");
        } else if (kind == QLatin1String("symlink")) {
            const QString path = dir.filePath(QStringLiteral("p.zip"));
            QZipWriter w(path);
            w.addFile(QStringLiteral("manifest.json"), ok);
            w.addFile(QStringLiteral("model.onnx"), model);
            w.addSymLink(QStringLiteral("link"), QStringLiteral("/tmp/evil"));
            w.close();
            zip = path;
            expect = QStringLiteral("outside the pack");
        } else if (kind == QLatin1String("lied")) {
            // Deflate of 200 'm' bytes; CD claims 10 uncompressed. Store-method size lies are
            // refused by miniz when opening the zip, so the bomb must be deflated.
            const QByteArray rawDeflate = QByteArray::fromHex("cbcd1d1e0000");
            zip = writeCraftedZip(dir, QStringLiteral("p.zip"),
                                  {{QStringLiteral("manifest.json"), ok},
                                   {QStringLiteral("model.onnx"), QByteArray(200, 'm')}},
                                  8, rawDeflate, QStringLiteral("model.onnx"), 10);
            expect = QStringLiteral("larger than it declares");
        } else { // crc: flip one payload byte after writing the CRC of the original
            QByteArray modelPayload("model-bytes");
            const quint32 goodCrc = crc32Of(modelPayload);
            modelPayload[3] = char(modelPayload[3] ^ 0x01); // flipped
            zip = writeCraftedZip(dir, QStringLiteral("p.zip"),
                                  {{QStringLiteral("manifest.json"), ok},
                                   {QStringLiteral("model.onnx"), modelPayload}},
                                  0, QByteArray(), QString(), -1, QStringLiteral("model.onnx"), goodCrc);
            expect = QStringLiteral("CRC mismatch");
        }

        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error, limits));
        QVERIFY2(error.contains(QRegularExpression(expect)), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("evil"))));
    }

    void installsExistingPackFixtures()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QString builtinPack = QStringLiteral(PACK_FIXTURE_BUILTIN);
        if (!QFile::exists(builtinPack + QStringLiteral("/manifest.json"))
            || !QFile::exists(builtinPack + QStringLiteral("/model.onnx")))
            QSKIP("builtin pack fixture not present");

        QString zipError;
        const QString zip = dir.filePath(QStringLiteral("builtin.zip"));
        QVERIFY2(zipDirectory(zip, builtinPack, &zipError), qPrintable(zipError));
        QString error;
        const auto id = PackLibrary::installZip(zip, install, {}, &error);
        QVERIFY2(id.has_value(), qPrintable(error));
        QVERIFY(QFile::exists(install + QLatin1Char('/') + *id + QStringLiteral("/model.onnx")));

        // coco-demo recipe has no weights in-tree — refuse for the missing model, not limits.
        const QString coco = QStringLiteral(PACK_FIXTURE_COCO_DEMO);
        if (QFile::exists(coco + QStringLiteral("/manifest.json"))) {
            Entries files;
            for (const QString &name : {QStringLiteral("manifest.json"), QStringLiteral("labels.json")}) {
                QFile in(coco + QLatin1Char('/') + name);
                if (!in.open(QIODevice::ReadOnly))
                    continue;
                files.append({name, in.readAll()});
            }
            const QString cocoZip = writeZip(dir, QStringLiteral("coco.zip"), files);
            QVERIFY(!PackLibrary::installZip(cocoZip, install, {}, &error));
            QVERIFY2(error.contains(QStringLiteral("model.onnx")), qPrintable(error));
        }
    }

    void installsZeroFilledDeflatedModels_data()
    {
        QTest::addColumn<int>("bytes");
        QTest::newRow("70KB") << 70000;
        QTest::newRow("1MB") << (1 << 20);
    }

    void installsZeroFilledDeflatedModels()
    {
        QFETCH(int, bytes);
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QString zip = writeZip(dir, QStringLiteral("zeros.zip"),
                                     {{QStringLiteral("manifest.json"),
                                       manifest(QStringLiteral("demo"), QStringLiteral("Demo"))},
                                      {QStringLiteral("model.onnx"), QByteArray(bytes, '\0')}});
        QString error;
        QVERIFY2(PackLibrary::installZip(zip, install, {}, &error), qPrintable(error));
        QCOMPARE(QFileInfo(install + QStringLiteral("/demo/model.onnx")).size(), qint64(bytes));
    }

    void installsMixedCompressibilitySweep()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QList<double> fracs{0.0, 0.1, 0.3, 0.5, 0.8, 0.95};
        int installed = 0;
        for (int k = 0; k < 24; ++k) {
            const int size = 60000 + int((quint32(k * 2654435761u) % 2940001u));
            const double frac = fracs[k % fracs.size()];
            const QString id = QStringLiteral("s%1").arg(k, 2, 10, QLatin1Char('0'));
            const QString zip = writeZip(
                dir, id + QStringLiteral(".zip"),
                {{QStringLiteral("manifest.json"), manifest(id, QStringLiteral("Sweep"))},
                 {QStringLiteral("model.onnx"), mixedCompressibility(size, frac, quint32(1000 + k))}});
            QString error;
            QVERIFY2(PackLibrary::installZip(zip, install, {}, &error),
                     qPrintable(QStringLiteral("%1: %2").arg(id, error)));
            QCOMPARE(QFileInfo(install + QLatin1Char('/') + id + QStringLiteral("/model.onnx")).size(),
                     qint64(size));
            QVERIFY(PackLibrary::remove(install, id, &error));
            ++installed;
        }
        QCOMPARE(installed, 24);
    }

    void installsCyrillicFolderWithoutUtf8Flag()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QString folder = QStringLiteral("модель");
        const QString zip = writeZip(
            dir, QStringLiteral("cyr.zip"),
            {{folder + QStringLiteral("/manifest.json"),
              manifest(QStringLiteral("demo"), QStringLiteral("Demo"))},
             {folder + QStringLiteral("/model.onnx"), QByteArray("model")}});
        clearUtf8Flags(zip);
        QString error;
        QVERIFY2(PackLibrary::installZip(zip, install, {}, &error), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("demo")});
        QVERIFY(QFile::exists(install + QStringLiteral("/demo/model.onnx")));
    }

    void refusesDeflateBombWithOnlyLimitMessage()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        // 200 'm' bytes deflated; CD claims 10 uncompressed — damaged entry, not a size-cap hit.
        const QByteArray rawDeflate = QByteArray::fromHex("cbcd1d1e0000");
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QString zip = writeCraftedZip(dir, QStringLiteral("bomb.zip"),
                                            {{QStringLiteral("manifest.json"), ok},
                                             {QStringLiteral("model.onnx"), QByteArray(200, 'm')}},
                                            8, rawDeflate, QStringLiteral("model.onnx"), 10);
        ZipExtract::Limits limits;
        limits.maxEntryUncompressedBytes = 10 * 1024 * 1024;
        limits.maxTotalUncompressedBytes = 10 * 1024 * 1024;
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error, limits));
        QVERIFY2(error.contains(QStringLiteral("the zip is damaged:")), qPrintable(error));
        QVERIFY2(error.contains(QStringLiteral("is larger than it declares")), qPrintable(error));
        QVERIFY2(!error.contains(QStringLiteral("larger than allowed")), qPrintable(error));
        QVERIFY2(!error.contains(QStringLiteral("cannot unpack")), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void installsZipWithTrailingBytesAfterEocd()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QString zip = writeZip(dir, QStringLiteral("trail.zip"),
                                     {{QStringLiteral("manifest.json"),
                                       manifest(QStringLiteral("demo"), QStringLiteral("Demo"))},
                                      {QStringLiteral("model.onnx"), QByteArray("model")}});
        QFile file(zip);
        QVERIFY(file.open(QIODevice::Append));
        QVERIFY(file.write(QByteArray(16, '\0')) == 16);
        file.close();
        QString error;
        QVERIFY2(PackLibrary::installZip(zip, install, {}, &error), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("demo")});
    }

    void symlinkEntryDoesNotCreateALinkInThePack()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QString linkTarget = dir.filePath(QStringLiteral("evil-target"));
        writeFile(linkTarget, "x");
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QString zip = dir.filePath(QStringLiteral("sym.zip"));
        QZipWriter w(zip);
        w.addFile(QStringLiteral("manifest.json"), ok);
        w.addFile(QStringLiteral("model.onnx"), QByteArray("model"));
        w.addSymLink(QStringLiteral("link"), linkTarget);
        w.close();

        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QVERIFY2(error.contains(QStringLiteral("outside the pack")), qPrintable(error));
        QVERIFY(!QFileInfo::exists(install + QStringLiteral("/demo")));
        QDirIterator it(install, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            QVERIFY2(!it.fileInfo().isSymLink(), qPrintable(it.filePath()));
        }
        QVERIFY(QFileInfo::exists(linkTarget));
    }

    void doesNotWritePastDeclaredSizeOnInflateLie()
    {
        QTemporaryDir dir;
        const QByteArray rawDeflate = QByteArray::fromHex("cbcd1d1e0000");
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QString zip = writeCraftedZip(dir, QStringLiteral("bomb.zip"),
                                            {{QStringLiteral("manifest.json"), ok},
                                             {QStringLiteral("model.onnx"), QByteArray(200, 'm')}},
                                            8, rawDeflate, QStringLiteral("model.onnx"), 10);
        const QString dest = dir.filePath(QStringLiteral("out"));
        QDir().mkpath(dest);
        ZipExtract::Limits limits;
        limits.maxEntryUncompressedBytes = 10 * 1024 * 1024;
        limits.maxTotalUncompressedBytes = 10 * 1024 * 1024;
        QString error;
        QVERIFY(!ZipExtract::extractTo(zip, dest, limits, &error));
        const QString model = dest + QStringLiteral("/model.onnx");
        if (QFile::exists(model))
            QVERIFY2(QFileInfo(model).size() <= 10,
                     qPrintable(QStringLiteral("wrote %1 bytes past declared 10")
                                    .arg(QFileInfo(model).size())));
    }

    void sizeLimitMessagesUseKbBelowOneMib()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QString zip = writeZip(dir, QStringLiteral("p.zip"),
                                     {{QStringLiteral("manifest.json"), ok},
                                      {QStringLiteral("model.onnx"), QByteArray(200, 'm')}});
        ZipExtract::Limits limits;
        limits.maxEntryUncompressedBytes = 100;
        limits.maxTotalUncompressedBytes = 150;
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error, limits));
        QVERIFY2(error.contains(QStringLiteral("KB")), qPrintable(error));
        QVERIFY2(!error.contains(QStringLiteral("0 MB")), qPrintable(error));
    }

    void sizeLimitMessagesUseOneDecimalWhenNotWhole()
    {
        // 3/2 GiB must read as "1.5 GB", not integer-truncated "1 GB".
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        model.cdUncompSize = (qint64(3) * 1024 * 1024 * 1024) / 2 + 1; // just over 1.5 GiB
        model.zip64Sizes = true;
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("1p5.zip"), {man, model});
        ZipExtract::Limits limits;
        limits.maxEntryUncompressedBytes = (qint64(3) * 1024 * 1024 * 1024) / 2; // 1.5 GiB
        limits.maxTotalUncompressedBytes = qint64(4) * 1024 * 1024 * 1024;
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error, limits));
        QCOMPARE(error, QStringLiteral("a file in the zip is larger than 1.5 GB unpacked"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesEncryptedZipEntry()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        model.bitFlag = 1; // encrypted
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("enc.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QVERIFY2(error.contains(QStringLiteral("encrypted")), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesUnsupportedCompressionMethod()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        model.method = 12; // bzip2 — unsupported
        model.compressed = QByteArray("model"); // same bytes; method alone matters
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("bz.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QVERIFY2(error.contains(QStringLiteral("unsupported compression method")), qPrintable(error));
        QVERIFY2(error.contains(QStringLiteral("re-zip with standard (deflate) compression")),
                 qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesCaseFoldedDuplicatePaths()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QString zip = writeCraftedZipRaw(
            dir, QStringLiteral("case.zip"),
            {{QByteArray("manifest.json"), ok},
             {QByteArray("model.onnx"), QByteArray("model")},
             {QByteArray("MODEL.ONNX"), QByteArray("other")}});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("the zip has duplicate entry paths: MODEL.ONNX"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesTrailingDotDuplicatePaths()
    {
        // APFS / Windows treat model.onnx and model.onnx. as the same name.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QString zip = writeCraftedZipRaw(
            dir, QStringLiteral("dot.zip"),
            {{QByteArray("manifest.json"), ok},
             {QByteArray("model.onnx"), QByteArray("model")},
             {QByteArray("model.onnx."), QByteArray("other")}});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("the zip has duplicate entry paths: model.onnx."));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesNfcNfdDuplicatePaths()
    {
        // NFC é (U+00E9) and NFD e + combining acute collide after normalization.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        CraftedEntry nfc;
        nfc.name = QByteArray("caf") + QByteArray::fromHex("c3a9"); // café NFC
        nfc.content = QByteArray("A");
        nfc.bitFlag = 1u << 11;
        CraftedEntry nfd;
        nfd.name = QByteArray("cafe") + QByteArray::fromHex("cc81"); // café NFD
        nfd.content = QByteArray("B");
        nfd.bitFlag = 1u << 11;
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("nfc.zip"), {man, model, nfc, nfd});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("the zip has duplicate entry paths: cafe\u0301"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void keepsLegacyCodePageNamesDistinct()
    {
        // Two invalid-UTF-8 names (legacy code-page bytes). fromLocal8Bit turns each into
        // U+FFFD so they collide; CP437 must keep them distinct and never emit U+FFFD.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        CraftedEntry a;
        a.name = QByteArray(1, char(0xfe));
        a.content = QByteArray("A");
        CraftedEntry b;
        b.name = QByteArray(1, char(0xff));
        b.content = QByteArray("B");
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("cp.zip"), {man, model, a, b});
        QString error;
        QVERIFY2(PackLibrary::installZip(zip, install, {}, &error), qPrintable(error));
        const QStringList files = entries(install + QStringLiteral("/demo"));
        QVERIFY2(!files.contains(QString(QChar(0xfffd))), qPrintable(files.join(QLatin1Char(','))));
        QCOMPARE(files.size(), 4);
        QByteArray contents;
        for (const QString &name : files) {
            if (name == QLatin1String("manifest.json") || name == QLatin1String("model.onnx"))
                continue;
            QFile f(install + QStringLiteral("/demo/") + name);
            QVERIFY(f.open(QIODevice::ReadOnly));
            contents.append(f.readAll());
        }
        QCOMPARE(contents.size(), 2);
        QVERIFY(contents.contains('A') && contents.contains('B'));
    }

    void refusesDecodedEntryPathCollision()
    {
        // UTF-8 bytes for U+00E9 and CP437 byte 0x82 both decode to the same path "é".
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        CraftedEntry utf8Name;
        utf8Name.name = QByteArray::fromHex("c3a9"); // UTF-8 é
        utf8Name.content = QByteArray("A");
        CraftedEntry cp437Name;
        cp437Name.name = QByteArray(1, char(0x82)); // CP437 é
        cp437Name.content = QByteArray("B");
        const QString zip =
            writeCraftedZipRaw(dir, QStringLiteral("col.zip"), {man, model, utf8Name, cp437Name});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("the zip has duplicate entry paths: \u00e9"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void installsFileDespiteDosDirectoryBit()
    {
        // DOS directory attribute without a trailing '/' must not skip the entry as a folder.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        man.versionMadeBy = 20; // DOS host
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        model.versionMadeBy = 20; // DOS host
        model.externalAttr = 0x10; // DOS directory bit only (no trailing slash)
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("dosdir.zip"), {man, model});
        QString error;
        QVERIFY2(PackLibrary::installZip(zip, install, {}, &error), qPrintable(error));
        QCOMPARE(QFile(install + QStringLiteral("/demo/model.onnx")).size(), 5);
    }

    void refusesDosDirBitWithHugeZip64CompSize()
    {
        // DOS directory bit + ZIP64 compressed size with high 32 bits set: int(comp_size)
        // truncates the buffer while the read still uses size_t(comp_size) against the rest
        // of the archive (central directory), which is a heap overflow.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        man.versionMadeBy = 20;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        model.versionMadeBy = 20;
        model.externalAttr = 0x10; // DOS directory bit
        model.zip64Sizes = true;
        model.zip64CompSize = qint64(0x100000010LL); // 4 GiB + 16
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("dos64.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QVERIFY2(!error.isEmpty(), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesDosDirBitDeflateBombWithBoundedMemory()
    {
        // Declared 1 KiB uncompressed; payload is 2 MiB of zeros deflated. The DOS-dir-bit
        // fallback inflated the whole stream into a single heap buffer past every write limit.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QByteArray deflated = rawDeflateZeros(2 * 1024 * 1024);
        QVERIFY2(!deflated.isEmpty(), "raw deflate failed");
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        man.versionMadeBy = 20;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray(1024, '\0'); // declared size + CRC
        model.compressed = deflated;
        model.method = 8;
        model.versionMadeBy = 20;
        model.externalAttr = 0x10; // DOS directory bit
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("dosbomb.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QVERIFY2(error.contains(QStringLiteral("the zip is damaged:")), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesPackPrefixOutsideThePack()
    {
        // findPackPrefix treated "../" as the pack folder; relative paths after stripping
        // were then "safe". The whole entry path (prefix included) must be checked.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QString zip = writeCraftedZipRaw(
            dir, QStringLiteral("slip.zip"),
            {{QByteArray("../manifest.json"), ok},
             {QByteArray("../model.onnx"), QByteArray("model")}});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QVERIFY2(error.contains(QStringLiteral("outside the pack")), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("model.onnx"))));
    }

    void refusesEntryNameContainingNul()
    {
        // 'model.onnx\\0../../evil' — QByteArray(st.m_filename) stops at the first NUL and
        // would install as model.onnx. The full central-directory name length must be refused.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx\0../../evil", 22);
        model.content = QByteArray("model");
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("nul.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("a zip entry name contains a NUL byte"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesZip64DeclaredSizeLargerThanStored()
    {
        // ZIP64 extra claims 100 uncompressed bytes; the stored payload is empty. Accepting
        // that would install an empty model.onnx while believing the declared size.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray(); // nothing stored
        model.cdUncompSize = 100;
        model.zip64Sizes = true;
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("lie64.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("the zip is damaged: model.onnx does not match the size it declares"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesDeclaredZeroEntryWithPayload()
    {
        // Declared uncompressed size 0 with a non-empty deflate stream (and a wrong CRC).
        // Skipping extract_to_callback accepts the entry without checking CRC or payload.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        // Raw deflate of "secret-payload" is unnecessary: any non-empty compressed blob with
        // uncomp=0 is enough for the skip path; CRC is deliberately wrong.
        const QByteArray deflateJunk = QByteArray::fromHex("4b4c4a0600");
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray(); // declared uncomp 0
        model.compressed = deflateJunk;
        model.method = 8;
        model.useForcedCrc = true;
        model.forcedCrc = 0x12345678u;
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("zero.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("CRC mismatch for model.onnx in the zip"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesOverlongEntryName()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray(512, 'a') + QByteArray(".onnx");
        model.content = QByteArray("model");
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("long.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("a zip entry name is too long"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesEocdEntryCountOverMaxBeforeInit()
    {
        // EOCD claims 300 entries while the central directory only holds two; without an EOCD
        // pre-check, miniz init fails ("cannot read … as a zip"). With the check, maxEntries
        // is enforced from the EOCD alone.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        const QString zip = writeCraftedZipRaw(
            dir, QStringLiteral("eocd.zip"),
            {{QByteArray("manifest.json"), ok}, {QByteArray("model.onnx"), QByteArray("model")}},
            300);
        ZipExtract::Limits limits;
        limits.maxEntries = 256;
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error, limits));
        QVERIFY2(error.contains(QStringLiteral("more than")), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesShortInflateAsDamaged()
    {
        // Deflate stream ends after 5 bytes while the central directory declares 100.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray(100, 'x'); // declared size + CRC of 100 bytes
        model.compressed = QByteArray::fromHex("cb48cdc9c90700"); // raw deflate of "hello"
        model.method = 8;
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("short.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QCOMPARE(error, QStringLiteral("the zip is damaged: model.onnx does not match the size it declares"));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesCorruptDeflateAsDamaged()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        const QByteArray ok = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = ok;
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        model.compressed = QByteArray::fromHex("000102fffe");
        model.method = 8;
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("baddefl.zip"), {man, model});
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error));
        QVERIFY2(error.startsWith(QStringLiteral("the zip is damaged:")), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesZip64EocdWhenEocd16UnderstatesCount()
    {
        // EOCD u16 total is 1 (pre-check accepts) while a ZIP64 EOCD reports many entries that
        // miniz adopts from the locator — maxEntries must still be enforced after init.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        QList<CraftedEntry> files;
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        files.append(man);
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        files.append(model);
        for (int i = 0; i < 8; ++i) {
            CraftedEntry e;
            e.name = QByteArray("e") + QByteArray::number(i);
            files.append(e);
        }
        const QString zip =
            writeCraftedZipWithZip64Eocd(dir, QStringLiteral("eocd16.zip"), files, /*eocdTotal16=*/1);
        ZipExtract::Limits limits;
        limits.maxEntries = 4;
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error, limits));
        QVERIFY2(error.contains(QStringLiteral("more than")), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refusesDecoyZip64LocatorEntryCount()
    {
        // Locator points at a trailing decoy EOCD64 (count 1) that the pre-check trusts when
        // EOCD16 is 0xFFFF; miniz prefers the real EOCD64 immediately before the locator.
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        QList<CraftedEntry> files;
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        files.append(man);
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        files.append(model);
        for (int i = 0; i < 8; ++i) {
            CraftedEntry e;
            e.name = QByteArray("e") + QByteArray::number(i);
            files.append(e);
        }
        // Decoy EOCD64 (count 1) appended after the real EOCD; locator will point here.
        // Real EOCD64 sits at local+central size; compute decoy offset after full layout.
        // local+central size depends on names — build once with locator=-1 to measure, then rebuild.
        const QString probe = writeCraftedZipWithZip64Eocd(dir, QStringLiteral("probe.zip"), files,
                                                           0xffff, -1, 0, QByteArray());
        const qint64 probeSize = QFileInfo(probe).size();
        // probe layout ends with EOCD (22 bytes); decoy will start at probeSize.
        QByteArray decoy;
        writeU32(&decoy, 0x06064b50u);
        writeU64(&decoy, 44);
        writeU16(&decoy, 45);
        writeU16(&decoy, 45);
        writeU32(&decoy, 0);
        writeU32(&decoy, 0);
        writeU64(&decoy, 1); // disk entries
        writeU64(&decoy, 1); // total entries — what the pre-check should read via locator
        writeU64(&decoy, 0);
        writeU64(&decoy, 0);
        const QString zip = writeCraftedZipWithZip64Eocd(dir, QStringLiteral("decoy.zip"), files,
                                                         0xffff, probeSize, quint64(files.size()),
                                                         decoy);
        ZipExtract::Limits limits;
        limits.maxEntries = 4;
        QString error;
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error, limits));
        QVERIFY2(error.contains(QStringLiteral("more than")), qPrintable(error));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }

    void refuses65535EntryZipQuickly()
    {
        QTemporaryDir dir;
        const QString install = dir.filePath(QStringLiteral("packs"));
        writeFile(install + QStringLiteral("/kept/manifest.json"),
                  manifest(QStringLiteral("kept"), QStringLiteral("Kept")));
        QList<CraftedEntry> files;
        files.reserve(65535);
        CraftedEntry man;
        man.name = QByteArray("manifest.json");
        man.content = manifest(QStringLiteral("demo"), QStringLiteral("Demo"));
        files.append(man);
        CraftedEntry model;
        model.name = QByteArray("model.onnx");
        model.content = QByteArray("model");
        files.append(model);
        for (int i = 0; i < 65533; ++i) {
            CraftedEntry e;
            e.name = QByteArray("e") + QByteArray::number(i);
            files.append(e);
        }
        const QString zip = writeCraftedZipRaw(dir, QStringLiteral("many.zip"), files);
        ZipExtract::Limits limits;
        limits.maxEntries = 256;
        QString error;
        QElapsedTimer timer;
        timer.start();
        QVERIFY(!PackLibrary::installZip(zip, install, {}, &error, limits));
        const qint64 ms = timer.elapsed();
        QVERIFY2(error.contains(QStringLiteral("more than")), qPrintable(error));
        QVERIFY2(ms < 2000, qPrintable(QStringLiteral("took %1 ms").arg(ms)));
        QCOMPARE(entries(install), QStringList{QStringLiteral("kept")});
    }
};

QTEST_GUILESS_MAIN(TestPackLibrary)
#include "tst_packlibrary.moc"
