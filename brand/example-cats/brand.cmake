# Example brand layer — placeholder values only, no icons/packs/cloud-config.
# Configure with: cmake -B build-cats -S . -DBRAND_DIR=brand/example-cats ...
# Add res/mipmap-*/ic_launcher.png (and optional packs/, cloud-config.json, translations/)
# before an Android package build; see docs/own-build.md.

set(BRAND_APP_NAME "Example Cats")
set(BRAND_APPLICATION_ID "org.example.cats")
set(BRAND_GALLERY_FOLDER "ExampleCats")
set(BRAND_DATABASE_TAG "ExampleCats")
set(BRAND_DATABASE_FILE "examplecats.db")
set(BRAND_SETTINGS_GROUP "ExampleCats")
set(BRAND_TARGET_NAME "examplecats")
set(BRAND_TRANSLATIONS_BASENAME "examplecats_translation_ua")
# Empty: no in-tree .ts. Drop .ts files under translations/ in this brand dir to bundle them.
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Example Org")

# BRAND_JAVA_PACKAGE is set in cmake/Brand.cmake (shared; brand.h exposes BRAND_JAVA_PACKAGE_PATH).
set(BRAND_DEFAULT_PROFILE "full")
