#include <QDebug>
#include <QNetworkInformation>

#include "internetconnectivitychecker.h"


// implement the constructor
InternetConnectionChecker::InternetConnectionChecker(QObject *parent)
    : QObject(parent)
{
    // get the QNetworkInformation instance
    //networkInfo = QNetworkInformation::instance();

    // initialize the connection status
    //status = Nothing;

    // connect the reachabilityChanged signal to the updateConnectionStatus slot
    //connect(networkInfo, &QNetworkInformation::reachabilityChanged,
    //        this, &InternetConnectionChecker::updateConnectionStatus);
   /* QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability | QNetworkInformation::Feature::TransportMedium);
    auto networkInfoInstance = QNetworkInformation::instance();
    if (networkInfoInstance != nullptr) {
        connect(networkInfoInstance, &QNetworkInformation::reachabilityChanged, this, &InternetConnectionChecker::updateConnectionStatus);

        updateConnectionStatus();

    } else {
        qWarning() << "QNetworkInformation::instance() returned nullptr. Networking may not be initialized properly.";
    }*/
    //connect(QNetworkInformation::instance(), &QNetworkInformation::reachabilityChanged, this, &InternetConnectionChecker::updateConnectionStatus);

    // call the updateConnectionStatus slot once
    //QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability | QNetworkInformation::Feature::TransportMedium);
    /*if (auto info = QNetworkInformation::instance()) {
        connect(info, &QNetworkInformation::reachabilityChanged, this, &InternetConnectionChecker::updateConnectionStatus);
        connect(info, &QNetworkInformation::transportMediumChanged, this, &InternetConnectionChecker::updateConnectionStatus);
    } else {
        qWarning() << "QNetworkInformation has no backend. Is NetworkManager.service running?";
    }*/

}


// implement the connectionStatus method
//InternetConnectionChecker::ConnectedTo InternetConnectionChecker::checkConnection()

    /*bool ok = QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability | QNetworkInformation::Feature::TransportMedium);
    qWarning() << " InternetConnectionChecker result " << ok;
    auto networkInfoInstance = QNetworkInformation::instance();
    if (networkInfoInstance != nullptr) {
        connect(networkInfoInstance, &QNetworkInformation::reachabilityChanged, this, &InternetConnectionChecker::updateConnectionStatus);
        updateConnectionStatus();
    } else {
        qWarning() << "QNetworkInformation::instance() returned nullptr. Networking may not be initialized properly.";
    }*/

    // return the connection status
    void InternetConnectionChecker::checkConnection() {
        int connectionType = checkInternetConnectionNative(); // Call the JNI method
        qDebug() << "connectionType in checkConnection = " << connectionType;

        InternetConnectionChecker::ConnectedTo status;

        switch (connectionType) {
        case 0: {
            status = NoConnection;
            qDebug() << "connectionType in checkConnection NoConnection";
            break;
        }
        case 1: {
            status = WiFi;
            qDebug() << "connectionType in checkConnection WiFi";
            break;
        }
        case 2: {
            status = MobileData;
            qDebug() << "connectionType in checkConnection MobileData";
            break;
        }
        default:
            status = OtherConnection;
            qDebug() << "connectionType in checkConnection OtherConnection";
            break;

        }

        qDebug() << "emit status in checkConnection = " << status;
        emit connectionStatusChanged(status);
    }

// implement the updateConnectionStatus slot
void InternetConnectionChecker::updateConnectionStatus()
{
    // get the current reachability from the QNetworkInformation instance
    QNetworkInformation::Reachability reachability = networkInfo->reachability();

    // get the current transport medium from the QNetworkInformation instance
    QNetworkInformation::TransportMedium transportMedium = networkInfo->transportMedium();

    // declare a variable to store the new connection status
    ConnectedTo newStatus;

    // check the reachability and the transport medium and assign the new connection status accordingly
    if (reachability == QNetworkInformation::Reachability::Online) {
        if (transportMedium == QNetworkInformation::TransportMedium::WiFi) {
            newStatus = WiFi;
        } else if (transportMedium == QNetworkInformation::TransportMedium::Cellular) {
            newStatus = MobileData;
        } else {
            newStatus = OtherConnection;
        }
    } else {
        newStatus = NoConnection;
    }

    // check if the new connection status is different from the old one
    if (newStatus != status) {
        // update the connection status
        status = newStatus;

        // emit the connectionStatusChanged signal with the new connection status
        emit connectionStatusChanged(status);
    }
}
/*
#include "internetconnectivitychecker.h"

InternetConnectionChecker::InternetConnectionChecker(QObject *parent)
    : QObject(parent)
{
    connect(QNetworkInformation::instance(), &QNetworkInformation::reachabilityChanged, this, &InternetConnectionChecker::updateConnectionStatus);
    connect(QNetworkInformation::instance(), &QNetworkInformation::transportMediumChanged, this, &InternetConnectionChecker::updateConnectionStatus);
    //evaluateConnectionStatus(); // Initial check
}

void InternetConnectionChecker::updateConnectionStatus() {
    evaluateConnectionStatus();
}

void InternetConnectionChecker::evaluateConnectionStatus() {
    if (QNetworkInformation::instance()->reachability() == QNetworkInformation::Reachability::Online) {
        if (QNetworkInformation::instance()->transportMedium() == QNetworkInformation::TransportMedium::WiFi) {
            emit connectionStatusChanged(InternetWiFi);
        } else if (QNetworkInformation::instance()->transportMedium() == QNetworkInformation::TransportMedium::Cellular) {
            emit connectionStatusChanged(InternetMobile);
        }
    } else {
        emit connectionStatusChanged(Nothing);
    }
}

void InternetConnectionChecker::checkConnection() {
    evaluateConnectionStatus();
}
*/
