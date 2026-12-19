// Tracked lupdate marker for the Example Cats brand. Keep the source string in sync with
// BRAND_DISPLAY_NAME (default BRAND_APP_NAME) in brand.cmake. Living under the brand dir (not the build tree) keeps
// lupdate from writing build-directory paths into the tracked .ts files.

#include <QtGlobal>

static const char *const brandAppNameForLupdate = QT_TRANSLATE_NOOP("Brand", "Example Cats");

const char *brandTranslationMarker()
{
    return brandAppNameForLupdate;
}
