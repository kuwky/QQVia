// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "hid.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

namespace {

QString readTextFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(f.readAll()).trimmed();
}

QByteArray readBinaryFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return f.readAll();
}

QString errnoText(int code)
{
    return QString::fromLocal8Bit(std::strerror(code));
}

quint32 readItemValue(const QByteArray &descriptor, int start, int size)
{
    quint32 value = 0;
    for (int i = 0; i < size; ++i) {
        value |= static_cast<quint32>(static_cast<unsigned char>(descriptor.at(start + i))) << (8 * i);
    }
    return value;
}

} // namespace

QString DeviceDescriptor::idString() const
{
    return QStringLiteral("%1:%2")
        .arg(vendorId, 4, 16, QLatin1Char('0'))
        .arg(productId, 4, 16, QLatin1Char('0'))
        .toUpper();
}

namespace Hid {

bool isRawHidDescriptor(const QByteArray &descriptor)
{
    if (descriptor.isEmpty()) {
        return false;
    }
    int usagePage = 0;
    QVector<quint32> localUsages;
    int index = 0;
    while (index < descriptor.size()) {
        const int prefix = static_cast<unsigned char>(descriptor.at(index));
        ++index;
        if (prefix == 0xFE) {
            // Long item: data size, tag, then data.
            if (index + 1 >= descriptor.size()) {
                break;
            }
            const int dataSize = static_cast<unsigned char>(descriptor.at(index));
            index += 2 + dataSize;
            continue;
        }
        int size = prefix & 0x03;
        if (size == 3) {
            size = 4;
        }
        if (index + size > descriptor.size()) {
            break;
        }
        const quint32 value = readItemValue(descriptor, index, size);
        index += size;
        const int type = (prefix >> 2) & 0x03;
        const int tag = (prefix >> 4) & 0x0F;

        if (type == 1) { // global
            if (tag == 0) {
                usagePage = static_cast<int>(value);
            }
        } else if (type == 2) { // local
            if (tag == 0) {
                localUsages.append(value);
            }
        } else if (type == 0) { // main
            const bool collection = tag == 10;
            const bool endCollection = tag == 12;
            if (collection) {
                for (quint32 usage : localUsages) {
                    int page = usagePage;
                    int id = static_cast<int>(usage & 0xFFFF);
                    if (size == 4) {
                        page = static_cast<int>((usage >> 16) & 0xFFFF);
                        id = static_cast<int>(usage & 0xFFFF);
                    }
                    if (page == 0xFF60 && id == 0x61) {
                        return true;
                    }
                }
            }
            if (collection || endCollection || tag == 8 || tag == 9 || tag == 11) {
                localUsages.clear();
            }
        }
    }
    return false;
}

QVector<HidDeviceInfo> enumerate()
{
    QVector<HidDeviceInfo> devices;
    QDir dir(QStringLiteral("/sys/class/hidraw"));
    const QStringList entries = dir.entryList(QStringList() << QStringLiteral("hidraw*"), QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        const QString base = dir.absoluteFilePath(entry);
        const QString uevent = readTextFile(base + QStringLiteral("/device/uevent"));
        if (uevent.isEmpty()) {
            continue;
        }
        HidDeviceInfo info;
        info.path = QStringLiteral("/dev/") + entry;
        for (const QString &line : uevent.split(QLatin1Char('\n'))) {
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq <= 0) {
                continue;
            }
            const QString key = line.left(eq);
            const QString value = line.mid(eq + 1);
            if (key == QLatin1String("HID_ID")) {
                const QStringList parts = value.split(QLatin1Char(':'));
                if (parts.size() == 3) {
                    info.bus = parts.at(0).toInt(nullptr, 16);
                    info.vendorId = static_cast<quint16>(parts.at(1).toUInt(nullptr, 16));
                    info.productId = static_cast<quint16>(parts.at(2).toUInt(nullptr, 16));
                }
            } else if (key == QLatin1String("HID_NAME")) {
                info.name = value;
            } else if (key == QLatin1String("HID_UNIQ")) {
                info.serial = value;
            }
        }
        if (info.vendorId == 0 && info.productId == 0) {
            continue;
        }
        info.rawHid = isRawHidDescriptor(readBinaryFile(base + QStringLiteral("/device/report_descriptor")));

        // Manufacturer lives a couple of directories up in the USB device.
        const QStringList candidates = {
            base + QStringLiteral("/device/../../manufacturer"),
            base + QStringLiteral("/device/../../../manufacturer"),
            base + QStringLiteral("/device/manufacturer"),
        };
        for (const QString &candidate : candidates) {
            const QString text = readTextFile(candidate);
            if (!text.isEmpty()) {
                info.manufacturer = text;
                break;
            }
        }
        devices.append(info);
    }

    std::sort(devices.begin(), devices.end(), [](const HidDeviceInfo &a, const HidDeviceInfo &b) {
        if (a.rawHid != b.rawHid) {
            return a.rawHid;
        }
        if (a.name != b.name) {
            return a.name < b.name;
        }
        return a.path < b.path;
    });
    return devices;
}

QString describeError()
{
    const int code = errno;
    switch (code) {
    case EACCES:
        return QStringLiteral("Permission denied. Install the udev rule from the Device menu "
                              "or grant read/write access to /dev/hidraw*.");
    case ENOENT:
        return QStringLiteral("The device disappeared. Reconnect it and refresh.");
    case EBUSY:
        return QStringLiteral("The device is busy. Close other configurators using it.");
    default:
        return errnoText(code);
    }
}

HidTransport::HidTransport(const HidDeviceInfo &info)
    : m_info(info)
{
}

HidTransport::~HidTransport()
{
    close();
}

DeviceDescriptor HidTransport::descriptor() const
{
    DeviceDescriptor d;
    d.name = m_info.name;
    if (d.name.isEmpty()) {
        d.name = QStringLiteral("HID keyboard");
    }
    d.manufacturer = m_info.manufacturer;
    d.serial = m_info.serial;
    d.path = m_info.path;
    d.vendorId = m_info.vendorId;
    d.productId = m_info.productId;
    d.demo = false;
    return d;
}

bool HidTransport::open(QString *error)
{
    close();
    m_fd = ::open(m_info.path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (m_fd < 0) {
        if (error) {
            *error = QStringLiteral("Cannot open %1: %2").arg(m_info.path, describeError());
        }
        return false;
    }
    return true;
}

void HidTransport::close()
{
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
}

bool HidTransport::sendReport(const QByteArray &report, QString *error)
{
    if (m_fd < 0) {
        if (error) {
            *error = QStringLiteral("Device is not open.");
        }
        return false;
    }
    QByteArray payload = report;
    payload.resize(32);
    for (int attempt = 0; attempt < 2; ++attempt) {
        QByteArray buffer;
        if (m_useReportId) {
            buffer.append('\0');
        }
        buffer += payload;
        int written = 0;
        bool failed = false;
        while (written < buffer.size()) {
            const ssize_t n = ::write(m_fd, buffer.constData() + written, static_cast<size_t>(buffer.size() - written));
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    pollfd pfd{};
                    pfd.fd = m_fd;
                    pfd.events = POLLOUT;
                    if (::poll(&pfd, 1, 500) <= 0) {
                        failed = true;
                        break;
                    }
                    continue;
                }
                if (errno == EINVAL || errno == EOPNOTSUPP) {
                    // Some devices expose the report without a leading report ID.
                    m_useReportId = !m_useReportId;
                    failed = true;
                    break;
                }
                if (error) {
                    *error = QStringLiteral("USB write failed: %1").arg(describeError());
                }
                return false;
            }
            written += static_cast<int>(n);
        }
        if (!failed) {
            return true;
        }
    }
    if (error) {
        *error = QStringLiteral("USB write failed after retrying both report layouts.");
    }
    return false;
}

QByteArray HidTransport::readReport(int timeoutMs, QString *error)
{
    if (m_fd < 0) {
        if (error) {
            *error = QStringLiteral("Device is not open.");
        }
        return {};
    }
    pollfd pfd{};
    pfd.fd = m_fd;
    pfd.events = POLLIN;
    const int ready = ::poll(&pfd, 1, timeoutMs);
    if (ready == 0) {
        return {};
    }
    if (ready < 0) {
        if (errno == EINTR) {
            return {};
        }
        if (error) {
            *error = QStringLiteral("USB poll failed: %1").arg(describeError());
        }
        return {};
    }
    unsigned char buffer[64];
    const ssize_t n = ::read(m_fd, buffer, sizeof(buffer));
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return {};
        }
        if (error) {
            *error = QStringLiteral("USB read failed: %1").arg(describeError());
        }
        return {};
    }
    QByteArray data(reinterpret_cast<const char *>(buffer), static_cast<int>(n));
    // Numbered reports include the report number as the first byte.
    if (data.size() > 32 && static_cast<unsigned char>(data.at(0)) == 0) {
        data.remove(0, 1);
    }
    if (data.size() > 32) {
        data.truncate(32);
    }
    return data;
}

} // namespace Hid
