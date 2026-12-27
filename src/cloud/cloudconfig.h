#ifndef CLOUDCONFIG_H
#define CLOUDCONFIG_H

#include <QString>
#include <QHash>
#include <QUrl>

// Endpoints of the optional cloud backend, read once from the :/config/cloud-config.json
// resource. CMake bundles that resource only when BRAND_DIR/cloud-config.json exists (see
// config/cloud-config.example.json); without it every endpoint is empty and the app works offline.
namespace CloudConfig {

// True when the config was bundled and names at least one endpoint.
bool isConfigured();

// The URL configured for `name` (e.g. "sendPin"), or an empty QUrl when there is none.
QUrl endpoint(const QString& name);

// For a test that plays the server; the app itself only reads the bundled file
void setEndpointsForTests(const QHash<QString, QUrl>& replacement);

}

#endif // CLOUDCONFIG_H
