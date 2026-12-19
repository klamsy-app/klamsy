# Klamsy — public default brand (-DBRAND_DIR=brand/klamsy, or omit BRAND_DIR).
# No cloud-config and no built-in packs in the tree; build packs locally if needed.

set(BRAND_APP_NAME "Klamsy")
set(BRAND_APPLICATION_ID "org.klamsy.app")
set(BRAND_GALLERY_FOLDER "Klamsy")
set(BRAND_DATABASE_TAG "Klamsy")
set(BRAND_DATABASE_FILE "klamsy.db")
set(BRAND_SETTINGS_GROUP "Klamsy")
set(BRAND_TARGET_NAME "klamsy")
set(BRAND_TRANSLATIONS_BASENAME "klamsy_translation_ua")
# Empty: every .ts under translations/ in this brand dir is picked up at configure.
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Klamsy")

# BRAND_JAVA_PACKAGE is set in cmake/Brand.cmake (shared; brand.h exposes BRAND_JAVA_PACKAGE_PATH).
set(BRAND_DEFAULT_PROFILE "full")
