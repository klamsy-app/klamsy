#ifndef INTERNETCONNECTIONCHECKER_H
#define INTERNETCONNECTIONCHECKER_H
// include the necessary headers
#include <QNetworkInformation>
#include <QObject>

#include "javanativeutils.h"

// define a class that inherits from QObject
class InternetConnectionChecker : public QObject
{
    // use the Q_OBJECT macro to enable signals and slots
    Q_OBJECT

    // declare the enum type for the connection status


public:
    // define the enum values for the connection status
    enum ConnectedTo {
        NoConnection = 0,
        WiFi,
        MobileData,
        OtherConnection,
    };

    Q_ENUM(ConnectedTo)

    // define a constructor that takes a parent object
    InternetConnectionChecker(QObject *parent = nullptr);

    // define a method that returns the current connection status
    //ConnectedTo connectionStatus() const;

    Q_INVOKABLE void checkConnection();

signals:
    // define a signal that emits the connection status
    void connectionStatusChanged(InternetConnectionChecker::ConnectedTo status);

private slots:
    // define a slot that updates the connection status
    void updateConnectionStatus();

private:
    // declare a pointer to the QNetworkInformation instance
    QNetworkInformation *networkInfo;

    // declare a variable to store the connection status
    ConnectedTo status;
};

/*
#include <QObject>
#include <QNetworkInformation>

class InternetConnectionChecker : public QObject
{
    Q_OBJECT
public:
    enum ConnectedTo {
        Nothing = 1,
        InternetMobile = 2,
        InternetWiFi = 3,
    };
private:
    Q_ENUM(ConnectedTo) // Corrected macro for exposing enum

public:
    explicit InternetConnectionChecker(QObject *parent = nullptr);

    Q_INVOKABLE void checkConnection();

signals:
    void connectionStatusChanged(InternetConnectionChecker::ConnectedTo status);

private slots:
    void updateConnectionStatus();

private:
    void evaluateConnectionStatus();
};
*/
#endif // INTERNETCONNECTIONCHECKER_H
