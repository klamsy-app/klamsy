#ifndef PACKLIBRARY_H
#define PACKLIBRARY_H

#include "modelpack.h"
#include "zipextract.h"

#include <QJsonObject>
#include <QList>
#include <QString>

#include <optional>

// The model packs on the device: the bundled one (ModelPack::defaultDir()) and the ones the
// user installed from a .zip, each in <installDir>/<pack id>/. No Qt GUI dependency, so the
// desktop unit test can use it.
namespace PackLibrary {

// Id of a pack whose manifest has none. Only the bundled pack may lack an id.
inline constexpr char unnamedBundledId[] = "bundled";

// The key a pack is stored and remembered under: its manifest id, or unnamedBundledId.
QString keyOf(const ModelPack &pack);

// The bundled pack (if it loads) first, then the installed packs sorted by name. A pack that
// fails to load is left out and its error is appended to *errors, if given.
QList<ModelPack> list(const QString &bundledDir, const QString &installDir, QStringList *errors = nullptr);

// An id an installed pack may have: 1 to 64 letters, digits, '.', '_' or '-', not starting
// with '.'.
bool isValidId(const QString &id);

// Installs the pack in zipPath into <installDir>/<id>/, replacing an installed pack with the
// same id. The zip holds manifest.json and the files it names, at its root or inside one
// folder. Nothing is changed unless the pack loads. reservedIds (the bundled pack's key) and
// unnamedBundledId cannot be used. Returns the pack's id, or std::nullopt and sets *error.
// Symlinks, absolute paths, ".." segments, oversize entries and too many entries are rejected.
std::optional<QString> installZip(const QString &zipPath, const QString &installDir,
                                  const QStringList &reservedIds, QString *error,
                                  const ZipExtract::Limits &limits = ZipExtract::Limits());

// Installs a pack that is only a manifest (a cloud pack, which needs no model file), the way
// installZip installs a zip. Returns the pack's id, or std::nullopt and sets *error.
std::optional<QString> installManifest(const QJsonObject &manifest, const QString &installDir,
                                       const QStringList &reservedIds, QString *error);

// Sets the class names of an installed pack. labels is the same object as a manifest "labels"
// value ({"16": "helmet"} or {"16": {"name": "helmet", ...}}); an empty object clears them. When the
// pack names a labels file, that file is rewritten and the manifest is left pointing at it;
// otherwise the labels are written inline in the manifest. The pack is re-loaded before this
// returns, so a bad labels object leaves the previous names. The built-in pack cannot be changed.
bool setLabels(const QString &installDir, const QString &id, const QJsonObject &labels, QString *error);

// Deletes the installed pack <installDir>/<id>/.
bool remove(const QString &installDir, const QString &id, QString *error);

// Cleans up after an import that was cut off (the app was killed): deletes unfinished
// imports, and moves back a replaced pack whose replacement never arrived. Call it when no
// import is running.
void recoverInterruptedImports(const QString &installDir);

}

#endif // PACKLIBRARY_H
