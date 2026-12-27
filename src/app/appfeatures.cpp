#include "appfeatures.h"

AppFeatures::Features AppFeatures::forProfile(const QString &profile)
{
    Features features;
    if (profile == QLatin1String("simple")) {
        // Allow-list: local export and edit/remove of user-installed packs; no pack
        // adding, Service menu, or logging. Cloud sync follows cloud config at the
        // AppFeatures boundary (see constructor).
        features.packEditing = true;
        features.packAdding = false;
        features.serviceMenu = false;
        features.logging = false;
        features.localExport = true;
        features.cloudSync = true;
        return features;
    }
    // full (and any unknown value treated as full at configure time)
    features.packEditing = true;
    features.packAdding = true;
    features.serviceMenu = true;
    features.logging = true;
    features.localExport = true;
    features.cloudSync = true;
    return features;
}

AppFeatures::AppFeatures(const QString &profile, bool cloudConfigured, QObject *parent,
                         const BrandServices &services)
    : QObject(parent), m_services(services)
{
    const Features features = forProfile(profile);
    m_packEditing = features.packEditing;
    m_packAdding = features.packAdding;
    m_serviceMenu = features.serviceMenu;
    m_logging = features.logging;
    m_localExport = features.localExport;
    m_cloudSync = features.cloudSync && cloudConfigured;
    m_sending = features.cloudSync && (cloudConfigured || m_services.ownTargets);
}
