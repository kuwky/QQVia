// QQVia core self-test. Builds without the GUI.
// SPDX-License-Identifier: MIT

#include "core/definition.h"
#include "core/definitionstore.h"
#include "core/demo.h"
#include "core/keycodes.h"
#include "core/macros.h"
#include "core/via.h"

#include <QCoreApplication>
#include <QFile>
#include <QTextStream>
#include <memory>

namespace {

int failures = 0;

void check(bool condition, const QString &message)
{
    QTextStream out(stdout);
    if (condition) {
        out << "  ok   " << message << "\n";
    } else {
        out << "  FAIL " << message << "\n";
        ++failures;
    }
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);

    out << "QQVia core test\n";

    KeycodeDatabase &db = KeycodeDatabase::instance();
    check(db.isLoaded(), QStringLiteral("keycode database loads"));
    check(db.valueFor(QStringLiteral("KC_A"), 13) == 0x04, QStringLiteral("KC_A has value 4"));
    check(db.codeFor(0x29, 13) == QStringLiteral("KC_ESC"), QStringLiteral("0x29 is KC_ESC"));
    check(db.label(db.valueFor(QStringLiteral("KC_ESC"), 13), 13) == QStringLiteral("Esc"),
          QStringLiteral("KC_ESC label is Esc"));

    quint16 advanced = 0;
    check(db.parseExpression(QStringLiteral("MO(1)"), 13, &advanced) &&
              advanced == (db.rangesForProtocol(13).momentary | 1),
          QStringLiteral("MO(1) parses"));
    check(db.parseExpression(QStringLiteral("LCTL(KC_C)"), 13, &advanced) && advanced == 0x0106,
          QStringLiteral("LCTL(KC_C) parses"));
    check(db.parseExpression(QStringLiteral("MT(MOD_LCTL, KC_A)"), 13, &advanced) &&
              advanced == (db.rangesForProtocol(13).modTap | 0x0104),
          QStringLiteral("MT parses"));
    check(db.advancedExpression(db.rangesForProtocol(13).momentary | 2, 13) == QStringLiteral("MO(2)"),
          QStringLiteral("MO(2) formats"));

    QString macroError;
    MacroSequence seq;
    check(Macros::parseExpression(QStringLiteral("{KC_LCTL,KC_C} {100} hi"), &seq, &macroError),
          QStringLiteral("macro expression parses (%1)").arg(macroError));
    const QByteArray bytes = Macros::toBytes(seq, 13, db);
    const MacroList back = Macros::parseBuffer(bytes + QByteArray(64, '\0'), 13, 2, db);
    check(!back.isEmpty() && !back.first().isEmpty(), QStringLiteral("macro buffer round-trips"));
    check(Macros::toExpression(seq).contains(QStringLiteral("{+KC_LCTL}")),
          QStringLiteral("macro chord serializes"));

    QString error;
    const Definition def = Definition::fromFile(QStringLiteral(QQVIA_SOURCE_DIR "/data/demo.json"),
                                                loadBuiltinMenus(), &error);
    check(def.valid, QStringLiteral("demo definition loads (%1)").arg(error));
    check(def.rows == 5 && def.cols == 15, QStringLiteral("demo matrix is 5x15"));
    check(def.layout.keys.size() + def.layout.optionKeys.value(0).value(0).size() >= 60, QStringLiteral("demo layout has keys (%1 base + %2 option)").arg(def.layout.keys.size()).arg(def.layout.optionKeys.value(0).value(0).size()));
    check(def.layout.optionKeys.contains(0), QStringLiteral("demo has a layout option group"));
    check(def.layout.width > 16.49 && def.layout.width < 16.51,
          QStringLiteral("demo layout is 16.5 units wide (%1)").arg(def.layout.width));
    check(def.layout.height > 4.99 && def.layout.height < 5.01,
          QStringLiteral("demo rows are packed one unit apart (%1)").arg(def.layout.height));
    check(!def.rawMenus.isEmpty(), QStringLiteral("demo menus expanded"));

    DefinitionStore &store = DefinitionStore::instance();
    const bool storeLoaded = store.load(&error);
    check(storeLoaded, QStringLiteral("definition index loads (%1)").arg(error));
    check(store.entries().size() > 1000, QStringLiteral("definition index has %1 entries")
                                              .arg(store.entries().size()));

    auto transport = std::make_unique<DemoTransport>();
    Via::Client client(std::move(transport));
    check(client.connect(&error), QStringLiteral("demo connects (%1)").arg(error));
    check(client.state().protocol == 13, QStringLiteral("demo protocol is 13"));
    check(client.state().layerCount == 4, QStringLiteral("demo has 4 layers"));
    check(client.state().keycodesVersion == 0x09, QStringLiteral("demo keycodes version is 9"));
    check(client.state().macroCount == 8 && client.state().macroBufferSize == 512,
          QStringLiteral("demo macro info"));

    QVector<QVector<quint16>> keymap;
    check(client.readKeymap(5, 15, 4, &keymap, &error), QStringLiteral("keymap reads (%1)").arg(error));
    check(keymap.size() == 4 && keymap.first().size() == 75, QStringLiteral("keymap shape"));
    check(keymap.at(0).at(1) == db.valueFor(QStringLiteral("KC_1"), 13), QStringLiteral("keymap content"));

    check(client.writeKeycode(0, 0, 1, db.valueFor(QStringLiteral("KC_F13"), 13), &error),
          QStringLiteral("keycode writes"));
    quint16 readBack = 0;
    check(client.readKeycode(0, 0, 1, &readBack, &error) &&
              readBack == db.valueFor(QStringLiteral("KC_F13"), 13),
          QStringLiteral("keycode read back"));

    quint32 layout = 0;
    check(client.readLayoutOptions(&layout, &error), QStringLiteral("layout options read"));
    check(client.writeLayoutOptions(3, &error), QStringLiteral("layout options write"));
    check(client.readLayoutOptions(&layout, &error) && layout == 3, QStringLiteral("layout options persist"));

    quint16 encoder = 0;
    check(client.readEncoder(0, 0, true, &encoder, &error) && encoder == db.valueFor(QStringLiteral("KC_VOLU"), 13),
          QStringLiteral("encoder reads"));

    QByteArray macroBuffer = client.readMacroBuffer(&error);
    check(macroBuffer.size() == 512, QStringLiteral("macro buffer reads"));

    QByteArray custom;
    check(client.getCustomValue(0, 1, &custom, &error) && custom.size() == 1 &&
              static_cast<unsigned char>(custom.at(0)) == 200,
          QStringLiteral("custom value reads"));
    check(client.setCustomValue(0, 1, QByteArray(1, char(90)), &error), QStringLiteral("custom value writes"));
    check(client.getCustomValue(0, 1, &custom, &error) && static_cast<unsigned char>(custom.at(0)) == 90,
          QStringLiteral("custom value persists"));

    const QByteArray matrix = client.readMatrixState(0, &error);
    check(!matrix.isEmpty(), QStringLiteral("matrix state reads"));

    client.disconnect();
    check(!client.isConnected(), QStringLiteral("client disconnects"));

    out << (failures == 0 ? "All core tests passed.\n" : "Core tests FAILED.\n");
    return failures == 0 ? 0 : 1;
}
