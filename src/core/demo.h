// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "hid.h"

#include <QByteArray>
#include <QVector>

// Emulates a complete VIA 3 keyboard in process. The demo speaks the exact
// same 32 byte report protocol as real hardware, so the rest of the
// application cannot tell the difference.
class DemoTransport : public Transport
{
public:
    DemoTransport();

    static constexpr int Rows = 5;
    static constexpr int Cols = 15;
    static constexpr int Layers = 4;
    static constexpr int Encoders = 1;

    DeviceDescriptor descriptor() const override;
    bool open(QString *error = nullptr) override;
    void close() override;
    bool isOpen() const override { return m_open; }
    bool sendReport(const QByteArray &report, QString *error = nullptr) override;
    QByteArray readReport(int timeoutMs, QString *error = nullptr) override;
    bool supportsReset() const override { return true; }
    bool supportsBootloader() const override { return false; }

    static void resetDemoState();

private:
    QByteArray handle(const QByteArray &command);

    bool m_open = false;
    QByteArray m_pending;
};
