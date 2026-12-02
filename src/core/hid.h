// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

struct HidDeviceInfo {
    QString path;
    QString name;
    QString manufacturer;
    QString serial;
    quint16 vendorId = 0;
    quint16 productId = 0;
    int bus = 0;
    bool rawHid = false;
};

struct DeviceDescriptor {
    QString name;
    QString manufacturer;
    QString serial;
    QString path;
    quint16 vendorId = 0;
    quint16 productId = 0;
    bool demo = false;

    QString idString() const;
};

// A transport exchanges fixed 32 byte VIA reports.
class Transport
{
public:
    virtual ~Transport() = default;

    virtual DeviceDescriptor descriptor() const = 0;
    virtual bool open(QString *error = nullptr) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;

    // Sends one 32 byte report. Implementations may prepend a report ID.
    virtual bool sendReport(const QByteArray &report, QString *error = nullptr) = 0;

    // Waits for one 32 byte report. Returns an empty array on timeout.
    virtual QByteArray readReport(int timeoutMs, QString *error = nullptr) = 0;

    virtual bool supportsReset() const { return true; }
    virtual bool supportsBootloader() const { return true; }
};

namespace Hid {

// Enumerates /dev/hidraw* devices and parses their HID report descriptors.
QVector<HidDeviceInfo> enumerate();
bool isRawHidDescriptor(const QByteArray &descriptor);
QString describeError();

class HidTransport : public Transport
{
public:
    explicit HidTransport(const HidDeviceInfo &info);
    ~HidTransport() override;

    DeviceDescriptor descriptor() const override;
    bool open(QString *error = nullptr) override;
    void close() override;
    bool isOpen() const override { return m_fd >= 0; }
    bool sendReport(const QByteArray &report, QString *error = nullptr) override;
    QByteArray readReport(int timeoutMs, QString *error = nullptr) override;

    const HidDeviceInfo &info() const { return m_info; }

private:
    HidDeviceInfo m_info;
    int m_fd = -1;
    bool m_useReportId = true;
};

} // namespace Hid
