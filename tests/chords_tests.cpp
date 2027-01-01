#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

const QString kStart = QStringLiteral("-- >>> chords >>>");
const QString kEnd = QStringLiteral("-- <<< chords <<<");

bool write(const QString &path, const QByteArray &contents) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QByteArray readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

void copyDirectory(const QString &from, const QString &to) {
    QDir().mkpath(to);
    QDirIterator it(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString source = it.next();
        const QString target = to + "/" + QDir(from).relativeFilePath(source);
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile::copy(source, target);
    }
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

void clickItem(QQuickWindow *window, QQuickItem *target) {
    if (!target)
        return;
    // Scroll any Flickable ancestors so the item is really in view, as a
    // pointer would after scrolling a tab or button into sight.
    for (QQuickItem *ancestor = target->parentItem(); ancestor; ancestor = ancestor->parentItem()) {
        const QVariant contentX = ancestor->property("contentX");
        const QVariant contentY = ancestor->property("contentY");
        const QVariant contentWidth = ancestor->property("contentWidth");
        const QVariant contentHeight = ancestor->property("contentHeight");
        if (!contentX.isValid() || !contentY.isValid() || !contentWidth.isValid() || !contentHeight.isValid())
            continue;
        const QRectF bounds(ancestor->mapToScene(QPointF(0, 0)),
                            QSizeF(ancestor->width(), ancestor->height()));
        const QRectF item(target->mapToScene(QPointF(0, 0)),
                          QSizeF(target->width(), target->height()));
        double x = contentX.toDouble();
        double y = contentY.toDouble();
        if (item.left() < bounds.left())
            x += item.left() - bounds.left();
        else if (item.right() > bounds.right())
            x += item.right() - bounds.right();
        if (item.top() < bounds.top())
            y += item.top() - bounds.top();
        else if (item.bottom() > bounds.bottom())
            y += item.bottom() - bounds.bottom();
        x = qBound(0.0, x, std::max(0.0, contentWidth.toDouble() - ancestor->width()));
        y = qBound(0.0, y, std::max(0.0, contentHeight.toDouble() - ancestor->height()));
        ancestor->setProperty("contentX", x);
        ancestor->setProperty("contentY", y);
    }
    // Click the middle of the visible part of the item.
    QRectF visible(target->mapToScene(QPointF(0, 0)), QSizeF(target->width(), target->height()));
    for (QQuickItem *ancestor = target->parentItem(); ancestor; ancestor = ancestor->parentItem()) {
        if (!ancestor->clip())
            continue;
        const QRectF bounds(ancestor->mapToScene(QPointF(0, 0)),
                            QSizeF(ancestor->width(), ancestor->height()));
        visible = visible.intersected(bounds);
    }
    if (visible.isEmpty())
        return;
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, visible.center().toPoint());
}


// QTest only types text into widgets. Send the same key and text events a
// window gets from a keyboard, one character at a time.
void typeText(QWindow *window, const QString &text) {
    for (const QChar ch : text) {
        Qt::Key key = static_cast<Qt::Key>(ch.unicode());
        Qt::KeyboardModifiers modifiers;
        if (ch.isLetter() && ch.unicode() < 128) {
            key = static_cast<Qt::Key>(Qt::Key_A + (ch.toUpper().unicode() - 'A'));
            if (ch.isUpper())
                modifiers = Qt::ShiftModifier;
        } else if (ch.isDigit() && ch.unicode() < 128) {
            key = static_cast<Qt::Key>(Qt::Key_0 + (ch.unicode() - '0'));
        } else if (ch == ' ') {
            key = Qt::Key_Space;
        } else if (QStringLiteral("~!@#$%^&*()_+{}|:\"<>?").contains(ch)) {
            modifiers = Qt::ShiftModifier;
        }
        QTest::sendKeyEvent(QTest::Click, window, key, QString(ch), modifiers);
    }
}

// A hyprctl that logs its arguments, answers reload and configerrors from
// files in its folder, and mirrors response.json for Theme's getoption call.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    const QString script = "#!/bin/bash\n"
                           "echo \"$1\" >> '" + directory + "/calls'\n"
                           "case \"$1\" in\n"
                           "  reload) cat '" + directory + "/reload.out' 2>/dev/null; exit $(cat '" + directory + "/reload.code' 2>/dev/null || echo 0);;\n"
                           "  configerrors) cat '" + directory + "/errors.out' 2>/dev/null; exit 0;;\n"
                           "  *) cat '" + directory + "/response.json' 2>/dev/null; exit 0;;\n"
                           "esac\n";
    write(command, script.toUtf8());
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    return QJsonDocument::fromJson(readAll(path)).object();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

struct World {
    QTemporaryDir dir;
    QString home;
    QString omarchy;
    QString tools;
    QString hyprctl;
    QString lua;

    bool setUp() {
        lua = QStandardPaths::findExecutable("lua");
        if (lua.isEmpty())
            return false;
        const QString found = QFINDTESTDATA("fixtures/omarchy/default/hypr/helpers.lua");
        if (found.isEmpty())
            return false;
        const QString fixtures = QDir::cleanPath(QFileInfo(found).absolutePath() + "/../../..");
        home = dir.path() + "/home";
        omarchy = dir.path() + "/omarchy";
        tools = dir.path() + "/tools";
        QDir().mkpath(tools);
        copyDirectory(fixtures + "/home/.config", home + "/.config");
        copyDirectory(fixtures + "/omarchy", omarchy);
        hyprctl = fakeHyprctl(tools);
        return true;
    }

    QString bindingsFile() const { return home + "/.config/hypr/bindings.lua"; }
    QString calls() const { return tools + "/calls"; }
};

QVariantMap bindingById(Backend &backend, const QString &id) {
    const QVariantList list = backend.bindings();
    for (const QVariant &value : list)
        if (value.toMap().value("id").toString() == id)
            return value.toMap();
    return {};
}

QString stateOf(Backend &backend, const QString &id) {
    return bindingById(backend, id).value("state").toString();
}

QString idFor(Backend &backend, const QString &description, const QString &keys = {}) {
    const QVariantList list = backend.bindings();
    for (const QVariant &value : list) {
        const QVariantMap map = value.toMap();
        if (map.value("description").toString() == description
            && (keys.isEmpty() || map.value("keys").toString() == keys))
            return map.value("id").toString();
    }
    return {};
}

void waitUntil(const std::function<bool()> &condition, int timeout = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeout)
        QTest::qWait(10);
}

void waitForScan(Backend &backend) {
    waitUntil([&] { return !backend.scanning(); });
    QTest::qWait(10);
}

} // namespace

class ChordsTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    // ------------------------------------------------------------------
    // Theme, translator and catalogs

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    // ------------------------------------------------------------------
    // Backend

    void scannerReadsTheWorld() {
        World w;
        QVERIFY(w.setUp());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        QTRY_VERIFY(!backend.scanning());
        QCOMPARE(backend.error(), QString());
        QCOMPARE(backend.scanWarning(), QString());
        QCOMPARE(backend.bindings().size(), 14);
        QVERIFY(!backend.dirty());
        QVERIFY(!backend.canResetAll());
        QVERIFY(backend.bindingsFile().endsWith("/.config/hypr/bindings.lua"));

        const QString terminal = idFor(backend, "Terminal", "SUPER + RETURN");
        const QVariantMap term = bindingById(backend, terminal);
        QCOMPARE(term.value("shownDescription").toString(), QString("Terminal"));
        QCOMPARE(term.value("actionKind").toString(), QString("exec"));
        QCOMPARE(term.value("action").toString(), QString("omarchy-launch-terminal"));
        QCOMPARE(term.value("state").toString(), QString("default"));

        const QString full = idFor(backend, "Full screen");
        const QVariantMap fullMap = bindingById(backend, full);
        QCOMPARE(fullMap.value("actionKind").toString(), QString("lua"));
        QVERIFY(fullMap.value("action").toString().contains("hl.dsp.window.fullscreen"));

        const QString close = idFor(backend, "Close window");
        const QVariantMap closeMap = bindingById(backend, close);
        QCOMPARE(closeMap.value("options").toMap().value("locked").toBool(), true);

        const QString copy = idFor(backend, "Universal copy");
        QCOMPARE(bindingById(backend, copy).value("actionKind").toString(), QString("opaque"));

        // Two defaults share ALT + TAB, and the loop produced three workspaces.
        QCOMPARE(idFor(backend, "Focus on next window"), idFor(backend, "Reveal active window on top") == ""
                     ? QString() : bindingById(backend, idFor(backend, "Focus on next window")).value("keys").toString() == "ALT + TAB"
                     ? idFor(backend, "Focus on next window") : QString());
        QVERIFY(!idFor(backend, "Switch to workspace 3").isEmpty());
        QCOMPARE(bindingById(backend, idFor(backend, "Switch to workspace 3")).value("keys").toString(), QString("SUPER + code:12"));
        QCOMPARE(idFor(backend, "Notes"), QString("b13"));
    }

    void chordRulesAndEditing() {
        World w;
        QVERIFY(w.setUp());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);

        QCOMPARE(backend.normalizeKeys("super+shift+k"), QString("SUPER + SHIFT + K"));
        QCOMPARE(backend.normalizeKeys("Ctrl + Alt + enter"), QString("CTRL + ALT + RETURN"));
        QCOMPARE(backend.validateKeys("SUPER + F"), QString());
        QCOMPARE(backend.validateKeys("F"), QString("needs-modifier"));
        QCOMPARE(backend.validateKeys("SUPER +"), QString("bad-key"));
        QCOMPARE(backend.validateKeys("SUPER + A + B"), QString("bad-key"));
        QCOMPARE(backend.validateKeys(""), QString("empty"));
        QCOMPARE(backend.validateKeys("F11"), QString());

        const QString full = idFor(backend, "Full screen");
        QVERIFY(!backend.changeKeys(full, "f"));
        QCOMPARE(backend.editError(), QString("needs-modifier"));
        backend.clearEditError();
        QVERIFY(!backend.changeKeys(full, "SUPER +"));
        QCOMPARE(backend.editError(), QString("bad-key"));
        QVERIFY(!backend.changeDescription(full, "   "));
        QCOMPARE(backend.editError(), QString("needs-name"));
        QVERIFY(!backend.changeCommand(full, "echo no"));
        QVERIFY(!backend.changeDescription(idFor(backend, "Universal copy"), "Other"));
        QCOMPARE(backend.editError(), QString("builtin-action"));
        QVERIFY(!backend.changeKeys(idFor(backend, "Universal copy"), "SUPER + J"));
        QCOMPARE(backend.editError(), QString("builtin-action"));

        // Moving Full screen to a free chord marks it modified, not custom.
        QVERIFY(backend.changeKeys(full, "super + shift + g"));
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("SUPER + SHIFT + G"));
        QCOMPARE(stateOf(backend, full), QString("modified"));
        QVERIFY(backend.dirty());
        QVERIFY(backend.canResetAll());

        // Renaming and changing the command of an exec binding.
        const QString terminal = idFor(backend, "Terminal", "SUPER + RETURN");
        QVERIFY(backend.changeDescription(terminal, "Shell"));
        QVERIFY(backend.changeCommand(terminal, "foot"));
        QCOMPARE(bindingById(backend, terminal).value("shownDescription").toString(), QString("Shell"));
        QCOMPARE(stateOf(backend, terminal), QString("modified"));
        QVERIFY(!backend.changeCommand(terminal, " "));
        QCOMPARE(backend.editError(), QString("needs-command"));

        // Taking an occupied chord replaces its occupant, which stays listed as removed.
        const QString browser = idFor(backend, "File manager");
        QVERIFY(backend.changeKeys(browser, "SUPER + SHIFT + G"));
        QCOMPARE(bindingById(backend, browser).value("keys").toString(), QString("SUPER + SHIFT + G"));
        QCOMPARE(stateOf(backend, browser), QString("modified"));
        QCOMPARE(stateOf(backend, full), QString("removed"));
        QVERIFY(backend.conflicts("SUPER + SHIFT + G", browser).isEmpty());
        QCOMPARE(backend.conflicts("SUPER + SHIFT + G", terminal).size(), 1);

        // Undo and redo walk the edits, and clean is judged against the saved state.
        backend.undo();
        QCOMPARE(stateOf(backend, browser), QString("default"));
        QCOMPARE(stateOf(backend, full), QString("modified"));
        backend.undo();
        QVERIFY(backend.canRedo());
        backend.undo();
        backend.undo();
        backend.undo();
        QVERIFY(!backend.canUndo());
        QVERIFY(!backend.dirty());
        QCOMPARE(stateOf(backend, terminal), QString("default"));
        QCOMPARE(stateOf(backend, full), QString("default"));
        backend.redo();
        QCOMPARE(stateOf(backend, full), QString("modified"));
        QVERIFY(backend.dirty());

        backend.resetAll();
        QCOMPARE(stateOf(backend, full), QString("default"));
        QVERIFY(backend.canUndo());
        backend.undo();
        QCOMPARE(stateOf(backend, full), QString("modified"));
    }

    void saveRemovesRestoresAndRoundTrips() {
        World w;
        QVERIFY(w.setUp());
        const QByteArray original = readAll(w.bindingsFile());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);

        const QString full = idFor(backend, "Full screen");
        QVERIFY(backend.removeBinding(full));
        QCOMPARE(stateOf(backend, full), QString("removed"));
        QCOMPARE(backend.changeCount(), 1);
        backend.save();
        QCOMPARE(backend.saveError(), QString());
        QVERIFY(!backend.dirty());

        const QString text = QString::fromUtf8(readAll(w.bindingsFile()));
        QVERIFY(text.startsWith("-- Keep personal notes above the managed section."));
        QCOMPARE(text.count(kStart), 1);
        QCOMPARE(text.count(kEnd), 1);
        QVERIFY(text.contains("hl.unbind(\"SUPER + F\")\n"));
        QVERIFY(!text.contains("o.bind(\"SUPER + F\""));
        QTRY_COMPARE(lines(w.calls()), 2);
        QCOMPARE(QString::fromUtf8(readAll(w.tools + "/calls")).trimmed(), QString("reload\nconfigerrors"));

        // A fresh backend reads the block back as the same removed binding.
        Backend second(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(second);
        QCOMPARE(stateOf(second, full), QString("removed"));
        QVERIFY(second.canResetAll());
        QCOMPARE(second.changeCount(), 1);
        QVERIFY(second.restoreBinding(full));
        QCOMPARE(stateOf(second, full), QString("default"));
        second.save();
        QCOMPARE(second.saveError(), QString());
        QCOMPARE(readAll(w.bindingsFile()), original);
        QTRY_VERIFY(lines(w.calls()) >= 4);
    }

    void rawModifierOrderIsUnboundForEveryBaseSpelling() {
        World w;
        QVERIFY(w.setUp());
        QFile defaults(w.omarchy + "/default/hypr/bindings.lua");
        QVERIFY(defaults.open(QIODevice::Append));
        defaults.write("\no.bind(\"SUPER + SHIFT + ALT + B\", \"Raw B1\", \"true\")\n"
                       "o.bind(\"SUPER + ALT + SHIFT + B\", \"Raw B2\", \"true\")\n"
                       "o.bind(\"SUPER + SHIFT + ALT + C\", \"Raw C\", \"true\")\n"
                       "o.bind(\"SUPER + SHIFT + CTRL + A\", \"Raw A\", \"true\")\n"
                       "o.bind(\"CTRL + SUPER + XF86TouchpadToggle\", \"Touchpad\", \"true\")\n");
        defaults.close();

        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);
        const QString rawB1 = idFor(backend, "Raw B1");
        const QString rawB2 = idFor(backend, "Raw B2");
        const QString rawC = idFor(backend, "Raw C");
        const QString rawA = idFor(backend, "Raw A");
        const QString touchpad = idFor(backend, "Touchpad");
        QVERIFY(!rawB1.isEmpty() && !rawB2.isEmpty() && !rawC.isEmpty() && !rawA.isEmpty() && !touchpad.isEmpty());
        QCOMPARE(bindingById(backend, rawB1).value("keys").toString(), QString("SUPER + SHIFT + ALT + B"));
        QCOMPARE(stateOf(backend, rawC), QString("default"));

        QVERIFY(backend.removeBinding(rawB1));
        QVERIFY(backend.removeBinding(rawB2));
        QVERIFY(backend.changeDescription(rawC, "Raw C changed"));
        QVERIFY(backend.changeKeys(rawA, "SUPER + SHIFT + CTRL + Z"));
        QVERIFY(backend.removeBinding(touchpad));
        backend.save();
        QCOMPARE(backend.saveError(), QString());

        const QString text = QString::fromUtf8(readAll(w.bindingsFile()));
        QVERIFY(text.contains("hl.unbind(\"SUPER + SHIFT + ALT + B\")\n"));
        QVERIFY(text.contains("hl.unbind(\"SUPER + ALT + SHIFT + B\")\n"));
        QVERIFY(!text.contains("o.bind(\"SUPER + SHIFT + ALT + B\""));
        QVERIFY(text.contains("hl.unbind(\"SUPER + SHIFT + ALT + C\")\n"));
        QVERIFY(text.contains("o.bind(\"SUPER + ALT + SHIFT + C\", \"Raw C changed\""));
        QVERIFY(text.contains("hl.unbind(\"SUPER + SHIFT + CTRL + A\")\n"));
        QVERIFY(!text.contains("hl.unbind(\"SUPER + CTRL + SHIFT + A\")\n"));
        QVERIFY(text.contains("hl.unbind(\"SUPER + CTRL + SHIFT + Z\")\n"));
        QVERIFY(text.contains("o.bind(\"SUPER + CTRL + SHIFT + Z\", \"Raw A\""));
        QVERIFY(text.contains("hl.unbind(\"CTRL + SUPER + XF86TouchpadToggle\")\n"));
        QVERIFY(!text.contains("hl.unbind(\"SUPER + CTRL + XF86TouchpadToggle\")\n"));

        Backend second(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(second);
        QCOMPARE(stateOf(second, rawB1), QString("removed"));
        QCOMPARE(stateOf(second, rawB2), QString("removed"));
        QCOMPARE(stateOf(second, rawC), QString("modified"));
        QCOMPARE(bindingById(second, rawC).value("keys").toString(), QString("SUPER + ALT + SHIFT + C"));
        QCOMPARE(stateOf(second, rawA), QString("modified"));
        QCOMPARE(bindingById(second, rawA).value("keys").toString(), QString("SUPER + CTRL + SHIFT + Z"));
        QCOMPARE(stateOf(second, touchpad), QString("removed"));
    }

    void unbindMatchingFollowsHyprlandDisplayKey() {
        World w;
        QVERIFY(w.setUp());
        QFile defaults(w.omarchy + "/default/hypr/bindings.lua");
        QVERIFY(defaults.open(QIODevice::Append));
        defaults.write("\no.bind(\"SUPER + SHIFT + ALT + D\", \"Keep me\", \"true\")\n"
                       "o.bind(\"SUPER + SHIFT + ALT + E\", \"Unbind me\", \"true\")\n"
                       "o.bind(\"SUPER + SHIFT + ALT + F\", \"Managed keep\", \"true\")\n"
                       "o.bind(\"SUPER + SHIFT + ALT + G\", \"Managed unbind\", \"true\")\n");
        defaults.close();

        const QByteArray original = readAll(w.bindingsFile());
        const QString contents = QString::fromUtf8(original)
                                 + "hl.unbind(\"SUPER + ALT + SHIFT + D\")\n"
                                 + "hl.unbind(\"super+shift+alt+e\")\n"
                                 + kStart + "\n"
                                 + "hl.unbind(\"SUPER + ALT + SHIFT + F\")\n"
                                 + "hl.unbind(\"super+shift+alt+g\")\n"
                                 + kEnd + "\n";
        QVERIFY(write(w.bindingsFile(), contents.toUtf8()));

        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);

        // Different modifier order does not match in Hyprland, so the binding stays.
        const QString keep = idFor(backend, "Keep me");
        QVERIFY(!keep.isEmpty());
        QCOMPARE(stateOf(backend, keep), QString("default"));
        QVERIFY(idFor(backend, "Unbind me").isEmpty());
        const QString managedKeep = idFor(backend, "Managed keep");
        QVERIFY(!managedKeep.isEmpty());
        QCOMPARE(stateOf(backend, managedKeep), QString("default"));
        const QString managedUnbind = idFor(backend, "Managed unbind");
        QVERIFY(!managedUnbind.isEmpty());
        QCOMPARE(stateOf(backend, managedUnbind), QString("removed"));
    }

    void movingAddingAndResetWritesADiffBlock() {
        World w;
        QVERIFY(w.setUp());
        const QByteArray original = readAll(w.bindingsFile());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);

        const QString full = idFor(backend, "Full screen");
        const QString close = idFor(backend, "Close window");
        QVERIFY(backend.changeKeys(full, "SUPER + SHIFT + G"));
        const QString customId = backend.addBinding("super + alt + k", "Run thing", "echo \"a b\"");
        QVERIFY(!customId.isEmpty());
        QCOMPARE(bindingById(backend, customId).value("state").toString(), QString("custom"));
        QCOMPARE(bindingById(backend, customId).value("keys").toString(), QString("SUPER + ALT + K"));
        QVERIFY(backend.removeBinding(close));
        backend.save();
        QCOMPARE(backend.saveError(), QString());

        const QString text = QString::fromUtf8(readAll(w.bindingsFile()));
        QVERIFY(text.startsWith("-- Keep personal notes above the managed section."));
        // The hand-written Notes line outside the block is left as written.
        QVERIFY(text.contains("o.bind(\"SUPER + SHIFT + N\", \"Notes\", \"xdg-terminal-exec nvim ~/notes.md\")"));
        QCOMPARE(text.count(kStart), 1);
        // The default moved: its old chord is only unbound, the new one bound.
        QVERIFY(text.contains("hl.unbind(\"SUPER + F\")\n"));
        QVERIFY(text.contains("hl.unbind(\"SUPER + SHIFT + G\")\n"));
        QVERIFY(text.contains("o.bind(\"SUPER + SHIFT + G\", \"Full screen\", hl.dsp.window.fullscreen({mode = \"fullscreen\"})) -- id:" + full + "\n"));
        // The removed one is only unbound.
        QVERIFY(text.contains("hl.unbind(\"SUPER + W\")\n"));
        QVERIFY(!text.contains("o.bind(\"SUPER + W\""));
        // The new one is quoted safely.
        QVERIFY(text.contains("hl.unbind(\"SUPER + ALT + K\")\n"));
        QVERIFY(text.contains("o.bind(\"SUPER + ALT + K\", \"Run thing\", hl.dsp.exec_cmd(\"echo \\\"a b\\\"\")) -- id:" + customId + "\n"));

        // Reloading from the file keeps states, ids and next custom number.
        Backend second(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(second);
        QCOMPARE(stateOf(second, full), QString("modified"));
        QCOMPARE(bindingById(second, full).value("baseKeys").toString(), QString("SUPER + F"));
        QCOMPARE(bindingById(second, customId).value("state").toString(), QString("custom"));
        QCOMPARE(bindingById(second, customId).value("action").toString(), QString("echo \"a b\""));
        QCOMPARE(bindingById(second, customId).value("actionKind").toString(), QString("exec"));
        QCOMPARE(stateOf(second, close), QString("removed"));
        QCOMPARE(second.changeCount(), 3);
        const QString nextId = second.addBinding("SUPER + ALT + J", "Another", "true");
        QVERIFY(nextId != customId);
        QVERIFY(nextId.startsWith('c'));

        second.resetAll();
        QVERIFY(second.canResetAll() == false);
        QCOMPARE(stateOf(second, full), QString("default"));
        second.save();
        QCOMPARE(second.saveError(), QString());
        QCOMPARE(readAll(w.bindingsFile()), original);
    }

    void outsideContentSurvivesABlockRewrite() {
        World w;
        QVERIFY(w.setUp());
        const QByteArray original = readAll(w.bindingsFile());
        const QString prefix = QString::fromUtf8(original) + "\n-- personal section\n"
                               + "o.bind(\"CTRL + ALT + T\", \"My terminal\", \"alacritty\")\n";
        const QString oldBlock = kStart + "\n"
                                 + "hl.unbind(\"SUPER + F\")\n"
                                 + "o.bind(\"SUPER + G\", \"Full screen\", hl.dsp.window.fullscreen({mode = \"fullscreen\"})) -- id:b2\n"
                                 + kEnd + "\n";
        const QString suffix = "-- footer comment\n";
        QVERIFY(write(w.bindingsFile(), (prefix + oldBlock + suffix).toUtf8()));

        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);
        const QString full = idFor(backend, "Full screen");
        QCOMPARE(stateOf(backend, full), QString("modified"));
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("SUPER + G"));
        const QString mine = idFor(backend, "My terminal");
        QVERIFY(!mine.isEmpty());

        QVERIFY(backend.changeKeys(mine, "CTRL + ALT + Y"));
        backend.save();
        QCOMPARE(backend.saveError(), QString());
        const QString result = QString::fromUtf8(readAll(w.bindingsFile()));
        QVERIFY(result.startsWith(prefix));
        QVERIFY(result.endsWith(suffix));
        QCOMPARE(result.count(kStart), 1);
        QCOMPARE(result.count(kEnd), 1);
        QVERIFY(result.contains("o.bind(\"CTRL + ALT + Y\", \"My terminal\", hl.dsp.exec_cmd(\"alacritty\")) -- id:" + mine + "\n"));
        QVERIFY(result.contains("hl.unbind(\"CTRL + ALT + T\")\n"));
        QVERIFY(result.contains("-- id:" + full + "\n"));
        // Nothing outside the markers changed, including the old footer.
        QVERIFY(result.indexOf(kStart) >= prefix.size());
        QCOMPARE(result.left(result.indexOf(kStart)).trimmed(), prefix.trimmed());
        QVERIFY(result.indexOf(suffix) > result.indexOf(kEnd));

        Backend second(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(second);
        QCOMPARE(stateOf(second, mine), QString("modified"));
        QCOMPARE(bindingById(second, mine).value("keys").toString(), QString("CTRL + ALT + Y"));
    }

    void damagedMarkersRefuseToSave() {
        World w;
        QVERIFY(w.setUp());
        const QByteArray broken = (QStringLiteral("-- top\n") + kStart + "\nhl.unbind(\"SUPER + F\")\n-- no end marker\n").toUtf8();
        QVERIFY(write(w.bindingsFile(), broken));
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);
        const QString terminal = idFor(backend, "Terminal", "SUPER + RETURN");
        QVERIFY(backend.changeDescription(terminal, "Shell"));
        backend.save();
        QVERIFY(backend.saveError().contains("damaged"));
        QCOMPARE(readAll(w.bindingsFile()), broken);
        QVERIFY(backend.dirty());
        QVERIFY(!backend.canRevertLastSave());
    }

    void reloadErrorsCanBeRetriedOrUndone() {
        World w;
        QVERIFY(w.setUp());
        const QByteArray original = readAll(w.bindingsFile());
        QVERIFY(write(w.tools + "/errors.out", "Invalid dispatcher 'oops'\n"));
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);

        const QString terminal = idFor(backend, "Terminal", "SUPER + RETURN");
        QVERIFY(backend.changeDescription(terminal, "Shell"));
        backend.save();
        QCOMPARE(backend.saveError(), QString());
        QVERIFY(!backend.dirty());
        QTRY_VERIFY(backend.reloadError().contains("Invalid dispatcher"));
        QTRY_COMPARE(lines(w.calls()), 2);
        QVERIFY(backend.canRevertLastSave());
        QVERIFY(readAll(w.bindingsFile()) != original);

        // Retrying after the error is fixed clears the warning.
        QVERIFY(write(w.tools + "/errors.out", ""));
        backend.retryReload();
        QTRY_VERIFY(backend.reloadError().isEmpty());
        QTRY_COMPARE(lines(w.calls()), 4);
        QVERIFY(backend.canRevertLastSave());

        // Undo save puts the previous file back and rescans it.
        backend.revertLastSave();
        QTRY_VERIFY(backend.reloadError().isEmpty());
        QCOMPARE(readAll(w.bindingsFile()), original);
        QVERIFY(!backend.canRevertLastSave());
        waitForScan(backend);
        QCOMPARE(stateOf(backend, terminal), QString("default"));
        QVERIFY(!backend.dirty());

        // A reload that exits non-zero is reported too, and any edit makes the
        // old file no longer safe to restore.
        QVERIFY(write(w.tools + "/reload.code", "1"));
        QVERIFY(write(w.tools + "/reload.out", "reload failed\n"));
        QVERIFY(backend.changeDescription(terminal, "Shell"));
        backend.save();
        QTRY_VERIFY(backend.reloadError().contains("reload failed"));
        QVERIFY(backend.canRevertLastSave());
        QVERIFY(backend.changeDescription(terminal, "Shell 2"));
        QVERIFY(!backend.canRevertLastSave());
    }

    void localizesDefaultDescriptions() {
        World w;
        QVERIFY(w.setUp());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);

        const QString full = idFor(backend, "Full screen");
        const QString ws = idFor(backend, "Switch to workspace 2");
        const QString notes = idFor(backend, "Notes");
        backend.setLanguage("ru");
        QCOMPARE(bindingById(backend, full).value("shownDescription").toString(), QString("Полный экран"));
        QCOMPARE(bindingById(backend, ws).value("shownDescription").toString(), QString("Перейти к рабочему столу 2"));
        QCOMPARE(bindingById(backend, notes).value("shownDescription").toString(), QString("Notes"));
        QCOMPARE(backend.localizedDescription("Full screen"), QString("Полный экран"));
        QCOMPARE(backend.localizedDescription("Нечто своё"), QString("Нечто своё"));

        backend.setLanguage("en");
        QCOMPARE(bindingById(backend, full).value("shownDescription").toString(), QString("Full screen"));
        QCOMPARE(bindingById(backend, ws).value("shownDescription").toString(), QString("Switch to workspace 2"));
    }

    void addBindingValidatesItsFields() {
        World w;
        QVERIFY(w.setUp());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);

        QCOMPARE(backend.addBinding("k", "Name", "true"), QString());
        QCOMPARE(backend.editError(), QString("needs-modifier"));
        QCOMPARE(backend.addBinding("SUPER + ALT + P", "", "true"), QString());
        QCOMPARE(backend.editError(), QString("needs-name"));
        QCOMPARE(backend.addBinding("SUPER + ALT + P", "Name", "  "), QString());
        QCOMPARE(backend.editError(), QString("needs-command"));
        QVERIFY(!backend.dirty());
        const QString id = backend.addBinding("SUPER + ALT + P", "Thing", "true");
        QVERIFY(!id.isEmpty());
        QCOMPARE(backend.editError(), QString());
        QCOMPARE(stateOf(backend, id), QString("custom"));
        const QString copy = idFor(backend, "Universal copy");
        // A custom binding is deleted through restoreBinding; a default gets restored.
        QVERIFY(backend.removeBinding(id));
        QVERIFY(!backend.restoreBinding(id));
        QVERIFY(backend.removeBinding(copy));
        QCOMPARE(stateOf(backend, copy), QString("removed"));
        QVERIFY(backend.restoreBinding(copy));
        QCOMPARE(stateOf(backend, copy), QString("default"));
    }

    void opaqueActionCannotBeRewritten() {
        World w;
        QVERIFY(w.setUp());
        QFile defaults(w.omarchy + "/default/hypr/bindings.lua");
        QVERIFY(defaults.open(QIODevice::Append));
        defaults.write("\no.bind(\"SUPER + O\", \"Built in\", function() end)\n"
                       "o.bind(\"SUPER + O\", \"Editable twin\", \"echo twin\")\n");
        defaults.close();

        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);
        const QString twin = idFor(backend, "Editable twin");
        const QString builtIn = idFor(backend, "Built in");
        QVERIFY(!twin.isEmpty());
        QVERIFY(!builtIn.isEmpty());
        QCOMPARE(bindingById(backend, builtIn).value("actionKind").toString(), QString("opaque"));
        const QByteArray before = readAll(w.bindingsFile());

        // Moving the twin rewrites SUPER + O, which would drop the built-in
        // action beside it; the save is refused instead of losing it.
        QVERIFY(backend.changeKeys(twin, "SUPER + P"));
        backend.save();
        QVERIFY(backend.saveError().contains("cannot write back"));
        QCOMPARE(readAll(w.bindingsFile()), before);
        QVERIFY(backend.dirty());

        // Removing the built-in action makes the chord safe to rewrite.
        QVERIFY(backend.removeBinding(builtIn));
        backend.clearSaveError();
        backend.save();
        QCOMPARE(backend.saveError(), QString());
        const QString text = QString::fromUtf8(readAll(w.bindingsFile()));
        QVERIFY(text.contains("hl.unbind(\"SUPER + O\")\n"));
        QVERIFY(!text.contains("Built in"));
        QVERIFY(text.contains("o.bind(\"SUPER + P\", \"Editable twin\", hl.dsp.exec_cmd(\"echo twin\")) -- id:" + twin + "\n"));
    }

    void foldersOrganizeBindingsAndPersist() {
        World w;
        QVERIFY(w.setUp());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);
        const QByteArray bindingsBefore = readAll(w.bindingsFile());

        QVariantList folders = backend.folders();
        QCOMPARE(folders.size(), 1);
        QCOMPARE(folders.first().toMap().value("id").toString(), QString("default"));
        QCOMPARE(folders.first().toMap().value("name").toString(), QString("Default"));
        QCOMPARE(folders.first().toMap().value("builtin").toBool(), true);
        QCOMPARE(folders.first().toMap().value("count").toInt(), backend.bindings().size());
        for (const QVariant &value : backend.bindings()) {
            const QVariantMap map = value.toMap();
            QCOMPARE(map.value("folder").toString(), QString("default"));
            QCOMPARE(map.value("folderName").toString(), QString("Default"));
        }

        QCOMPARE(backend.addFolder("   "), QString());
        QCOMPARE(backend.editError(), QString("needs-folder-name"));
        QCOMPARE(backend.addFolder("default"), QString());
        QCOMPARE(backend.editError(), QString("folder-exists"));
        const QString work = backend.addFolder(" Work ");
        const QString play = backend.addFolder("Play");
        QVERIFY(!work.isEmpty() && !play.isEmpty());
        QCOMPARE(backend.editError(), QString());
        QCOMPARE(backend.folders().size(), 3);

        const QString full = idFor(backend, "Full screen");
        QVERIFY(backend.setBindingFolder(full, work));
        QCOMPARE(bindingById(backend, full).value("folder").toString(), work);
        QCOMPARE(bindingById(backend, full).value("folderName").toString(), QString("Work"));
        QVERIFY(!backend.dirty());
        folders = backend.folders();
        QCOMPARE(folders.at(0).toMap().value("count").toInt(), backend.bindings().size() - 1);
        QCOMPARE(folders.at(1).toMap().value("count").toInt(), 1);
        QCOMPARE(folders.at(2).toMap().value("count").toInt(), 0);
        QVERIFY(QFileInfo::exists(w.home + "/.config/chords/folders.json"));

        QVERIFY(!backend.renameFolder(play, "work"));
        QCOMPARE(backend.editError(), QString("folder-exists"));
        QVERIFY(!backend.renameFolder(work, " "));
        QCOMPARE(backend.editError(), QString("needs-folder-name"));
        QVERIFY(backend.renameFolder(work, "Office"));
        QCOMPARE(bindingById(backend, full).value("folderName").toString(), QString("Office"));

        Backend second(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(second);
        QCOMPARE(second.folders().size(), 3);
        QCOMPARE(second.folders().at(1).toMap().value("name").toString(), QString("Office"));
        QCOMPARE(bindingById(second, full).value("folder").toString(), work);
        QVERIFY(!second.renameFolder("default", "Other"));
        QVERIFY(!second.removeFolder("default"));
        QVERIFY(second.removeFolder(work));
        QCOMPARE(bindingById(second, full).value("folder").toString(), QString("default"));
        QCOMPARE(second.folders().size(), 2);

        Backend third(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(third);
        QCOMPARE(third.folders().size(), 2);
        QCOMPARE(bindingById(third, full).value("folder").toString(), QString("default"));
        QCOMPARE(readAll(w.bindingsFile()), bindingsBefore);
    }

    void brokenFoldersFileFallsBackToDefault() {
        World w;
        QVERIFY(w.setUp());
        const QString path = w.home + "/.config/chords/folders.json";
        QVERIFY(write(path, "{not json"));
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);
        QVERIFY(backend.folderError().contains("Could not read folders"));
        QCOMPARE(backend.folders().size(), 1);
        QCOMPARE(backend.folders().first().toMap().value("id").toString(), QString("default"));
        backend.clearFolderError();
        QCOMPARE(backend.folderError(), QString());
        const QString work = backend.addFolder("Work");
        QVERIFY(!work.isEmpty());
        QCOMPARE(backend.folderError(), QString());
        QVERIFY(backend.setBindingFolder(idFor(backend, "Terminal"), work));
        QVERIFY(backend.setBindingFolder(idFor(backend, "Terminal"), "default"));
        QCOMPARE(bindingById(backend, idFor(backend, "Terminal")).value("folder").toString(), QString("default"));
        QVERIFY(!backend.setBindingFolder(idFor(backend, "Terminal"), "missing"));
    }

    void foldersFollowBindingsWhenDefaultOrderChanges() {
        World w;
        QVERIFY(w.setUp());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);

        const QString work = backend.addFolder("Work");
        QVERIFY(!work.isEmpty());
        const QString full = idFor(backend, "Full screen");
        QVERIFY(backend.setBindingFolder(full, work));

        const QString defaultsPath = w.omarchy + "/default/hypr/bindings.lua";
        const QByteArray original = readAll(defaultsPath);
        QVERIFY(write(defaultsPath, QByteArray("o.bind(\"SUPER + SHIFT + Y\", \"Inserted\", \"true\")\n") + original));

        Backend second(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(second);
        const QString movedFull = idFor(second, "Full screen");
        QVERIFY(!movedFull.isEmpty());
        QVERIFY(movedFull != full);
        QCOMPARE(bindingById(second, movedFull).value("folder").toString(), work);
        const QVariantMap oldSlot = bindingById(second, full);
        QVERIFY(!oldSlot.isEmpty());
        QCOMPARE(oldSlot.value("folder").toString(), QString("default"));
    }

    void foldersExportAndImportShareSettings() {
        QTemporaryDir files;
        const QString folderFile = files.filePath("work folder.json");
        World source;
        QVERIFY(source.setUp());
        Backend first(source.home, source.omarchy, source.lua, source.hyprctl);
        waitForScan(first);
        const QByteArray sourceBefore = readAll(source.bindingsFile());

        const QString work = first.addFolder(" Work / Apps ");
        QVERIFY(!work.isEmpty());
        QVERIFY(QUrl(first.suggestedFolderFile(work)).toLocalFile().endsWith("Work - Apps.json"));
        const QString terminal = idFor(first, "Terminal", "SUPER + RETURN");
        const QString full = idFor(first, "Full screen");
        const QString close = idFor(first, "Close window");
        QVERIFY(!terminal.isEmpty() && !full.isEmpty() && !close.isEmpty());
        QVERIFY(first.changeDescription(terminal, "Shell"));
        QVERIFY(first.changeCommand(terminal, "foot"));
        QVERIFY(first.changeKeys(terminal, "super + shift + return"));
        QVERIFY(first.setBindingFolder(terminal, work));
        QVERIFY(first.changeKeys(full, "super + alt + f"));
        QVERIFY(first.setBindingFolder(full, work));
        const QString custom = first.addBinding("SUPER + ALT + K", "Run thing", "echo \"hi\"");
        QVERIFY(!custom.isEmpty());
        QVERIFY(first.setBindingFolder(custom, work));
        QVERIFY(first.removeBinding(close));
        QVERIFY(first.setBindingFolder(close, work));

        // Exporting writes only the chosen file; folders and bindings.lua stay put.
        QVERIFY(first.exportFolder(work, QUrl::fromLocalFile(folderFile)));
        QCOMPARE(first.folderError(), QString());
        QVERIFY(QFileInfo::exists(folderFile));
        QCOMPARE(readAll(source.bindingsFile()), sourceBefore);
        QVERIFY(first.dirty());
        const QJsonObject exported = QJsonDocument::fromJson(readAll(folderFile)).object();
        QCOMPARE(exported.value("format").toString(), QString("chords-folder"));
        QCOMPARE(exported.value("version").toInt(), 1);
        QCOMPARE(exported.value("name").toString(), QString("Work / Apps"));
        const QJsonArray exportedBindings = exported.value("bindings").toArray();
        QCOMPARE(exportedBindings.size(), 4);
        bool sawShell = false;
        for (const QJsonValue &value : exportedBindings) {
            const QJsonObject object = value.toObject();
            if (object.value("description").toString() != "Shell")
                continue;
            sawShell = true;
            QVERIFY(object.contains("keys"));
            QVERIFY(object.contains("actionKind"));
            QVERIFY(object.contains("action"));
            QVERIFY(object.contains("options"));
            QVERIFY(object.contains("removed"));
            QVERIFY(object.contains("baseKeys"));
            QVERIFY(object.contains("baseDescription"));
            QVERIFY(object.contains("baseActionKind"));
            QVERIFY(object.contains("baseAction"));
            QVERIFY(object.contains("baseOptions"));
        }
        QVERIFY(sawShell);

        // Opening it on another install adds a folder even if a name collides,
        // and applies the shared shortcuts to the working copy only.
        World target;
        QVERIFY(target.setUp());
        Backend second(target.home, target.omarchy, target.lua, target.hyprctl);
        waitForScan(second);
        const QString existing = second.addFolder("Work / Apps");
        QVERIFY(!existing.isEmpty());
        const QByteArray receiverBefore = readAll(target.bindingsFile());
        const int beforeList = second.bindings().size();
        const QVariantList beforeFolders = second.folders();
        const QString imported = second.importFolder(QUrl::fromLocalFile(folderFile));
        QVERIFY(!imported.isEmpty());
        QVERIFY(imported != existing);
        QCOMPARE(second.folderError(), QString());
        QCOMPARE(second.bindings().size(), beforeList + 1);
        QCOMPARE(second.folders().size(), beforeFolders.size() + 1);
        QString importedName;
        QVariantMap importedFolder;
        for (const QVariant &value : second.folders())
            if (value.toMap().value("id").toString() == imported) {
                importedFolder = value.toMap();
                importedName = importedFolder.value("name").toString();
            }
        QCOMPARE(importedName, QString("Work / Apps (2)"));
        QCOMPARE(importedFolder.value("count").toInt(), 4);

        const QString shell = idFor(second, "Shell", "SUPER + SHIFT + RETURN");
        QVERIFY(!shell.isEmpty());
        QCOMPARE(bindingById(second, shell).value("action").toString(), QString("foot"));
        QCOMPARE(bindingById(second, shell).value("state").toString(), QString("modified"));
        QCOMPARE(bindingById(second, shell).value("folder").toString(), imported);

        const QString customAfter = idFor(second, "Run thing", "SUPER + ALT + K");
        QVERIFY(!customAfter.isEmpty());
        QCOMPARE(bindingById(second, customAfter).value("action").toString(), QString("echo \"hi\""));
        QCOMPARE(bindingById(second, customAfter).value("state").toString(), QString("custom"));
        QCOMPARE(bindingById(second, customAfter).value("folder").toString(), imported);

        const QString fullAfter = idFor(second, "Full screen");
        QVERIFY(!fullAfter.isEmpty());
        QCOMPARE(bindingById(second, fullAfter).value("keys").toString(), QString("SUPER + ALT + F"));
        QCOMPARE(bindingById(second, fullAfter).value("actionKind").toString(), QString("lua"));
        QVERIFY(bindingById(second, fullAfter).value("action").toString().contains("hl.dsp.window.fullscreen"));
        QCOMPARE(bindingById(second, fullAfter).value("state").toString(), QString("modified"));
        QCOMPARE(bindingById(second, fullAfter).value("folder").toString(), imported);

        const QString closeAfter = idFor(second, "Close window");
        QVERIFY(!closeAfter.isEmpty());
        QCOMPARE(stateOf(second, closeAfter), QString("removed"));
        QCOMPARE(bindingById(second, closeAfter).value("folder").toString(), imported);

        QVERIFY(second.dirty());
        QCOMPARE(readAll(target.bindingsFile()), receiverBefore);
        // The existing folder and its contents survive.
        QString existingName;
        for (const QVariant &value : second.folders())
            if (value.toMap().value("id").toString() == existing)
                existingName = value.toMap().value("name").toString();
        QCOMPARE(existingName, QString("Work / Apps"));

        // Import is one undoable edit in memory until Save writes bindings.lua.
        second.undo();
        QVERIFY(!second.dirty());
        QCOMPARE(stateOf(second, closeAfter), QString("default"));
        QCOMPARE(stateOf(second, shell), QString("default"));
        QCOMPARE(bindingById(second, fullAfter).value("keys").toString(), QString("SUPER + F"));
        QVERIFY(second.canRedo());
        second.redo();
        QVERIFY(second.dirty());
        QCOMPARE(stateOf(second, closeAfter), QString("removed"));

        second.save();
        QCOMPARE(second.saveError(), QString());
        QTRY_VERIFY(lines(target.calls()) >= 2);
        QVERIFY(QString::fromUtf8(readAll(target.bindingsFile())).contains("Run thing"));
        Backend third(target.home, target.omarchy, target.lua, target.hyprctl);
        waitForScan(third);
        QCOMPARE(bindingById(third, shell).value("folder").toString(), imported);
        QCOMPARE(bindingById(third, customAfter).value("folder").toString(), imported);
        QCOMPARE(bindingById(third, fullAfter).value("folder").toString(), imported);
        QCOMPARE(stateOf(third, shell), QString("modified"));
        QCOMPARE(stateOf(third, closeAfter), QString("removed"));
        QCOMPARE(stateOf(third, customAfter), QString("custom"));
        QVERIFY(!third.dirty());

        // An imported folder can be saved again and shared further.
        const QString again = files.filePath("again.json");
        QVERIFY(third.exportFolder(imported, QUrl::fromLocalFile(again)));
        QVERIFY(QFileInfo::exists(again));
        QCOMPARE(QJsonDocument::fromJson(readAll(again)).object().value("name").toString(),
                 QString("Work / Apps (2)"));

        // Bad export choices report why and write nothing.
        const QString bad = files.filePath("bad.json");
        QVERIFY(!third.exportFolder("all", QUrl::fromLocalFile(bad)));
        QCOMPARE(third.folderError(), QString("That folder no longer exists."));
        third.clearFolderError();
        QVERIFY(!third.exportFolder("f999", QUrl::fromLocalFile(bad)));
        QVERIFY(third.folderError().contains("no longer exists"));
        third.clearFolderError();
        QVERIFY(!third.exportFolder("default", QUrl("https://example.com/folder.json")));
        QCOMPARE(third.folderError(), QString("Choose a local file."));
        third.clearFolderError();
        QVERIFY(!third.exportFolder("default", QUrl::fromLocalFile(files.path())));
        QVERIFY(third.folderError().contains("Could not save folder"));
        QVERIFY(!QFileInfo::exists(bad));
    }

    void folderFilesRejectBrokenInput() {
        World w;
        QVERIFY(w.setUp());
        Backend backend(w.home, w.omarchy, w.lua, w.hyprctl);
        waitForScan(backend);
        const QByteArray beforeBindings = readAll(w.bindingsFile());
        const QVariantList beforeList = backend.bindings();
        QTemporaryDir files;

        auto rejects = [&](const QByteArray &contents, const QString &message) {
            const QString path = files.filePath("try.json");
            QVERIFY(write(path, contents));
            QCOMPARE(backend.importFolder(QUrl::fromLocalFile(path)), QString());
            QCOMPARE(backend.folderError(), message);
            backend.clearFolderError();
            QCOMPARE(backend.folders().size(), 1);
            QCOMPARE(backend.bindings(), beforeList);
            QCOMPARE(readAll(w.bindingsFile()), beforeBindings);
            QVERIFY(!backend.dirty());
        };
        rejects("{not json", "The folder file is damaged.");
        rejects("{\"hello\": 1}", "That is not a Chords folder file.");
        rejects("{\"format\": \"chords-folder\", \"version\": 2, \"name\": \"Future\", \"bindings\": []}",
                "The folder file was made by a newer version of Chords.");
        rejects("{\"format\": \"chords-folder\", \"version\": 1, \"name\": \" \", \"bindings\": []}",
                "The folder file has no name.");
        rejects("{\"format\": \"chords-folder\", \"version\": 1, \"name\": \"Bad\", \"bindings\": [{}]}",
                "The folder file contains a shortcut Chords cannot read.");
        rejects("{\"format\": \"chords-folder\", \"version\": 1, \"name\": \"Bad\", \"bindings\": ["
                "{\"keys\": \"NOPE\", \"description\": \"Bad\", \"actionKind\": \"exec\", \"action\": \"true\"}]}",
                "The folder file contains a shortcut Chords cannot read.");
        rejects("{\"format\": \"chords-folder\", \"version\": 1, \"name\": \"Bad\", \"bindings\": ["
                "{\"keys\": \"SUPER + F + G\", \"description\": \"Bad\", \"actionKind\": \"exec\", \"action\": \"true\"}]}",
                "The folder file contains a shortcut Chords cannot read.");

        QCOMPARE(backend.importFolder(QUrl::fromLocalFile(files.filePath("missing.json"))), QString());
        QVERIFY(backend.folderError().contains("Could not open folder"));
        backend.clearFolderError();
        QCOMPARE(backend.importFolder(QUrl("https://example.com/folder.json")), QString());
        QCOMPARE(backend.folderError(), QString("Choose a local file."));
        backend.clearFolderError();

        // A valid empty folder still gets added automatically and stays clean.
        const QString empty = files.filePath("empty.json");
        QVERIFY(write(empty, "{\"format\": \"chords-folder\", \"version\": 1, \"name\": \"Empty\", \"bindings\": []}"));
        const QString id = backend.importFolder(QUrl::fromLocalFile(empty));
        QVERIFY(!id.isEmpty());
        QCOMPARE(backend.folders().size(), 2);
        QCOMPARE(backend.folders().at(1).toMap().value("name").toString(), QString("Empty"));
        QCOMPARE(backend.folders().at(1).toMap().value("count").toInt(), 0);
        QCOMPARE(backend.folderError(), QString());
        QVERIFY(!backend.dirty());
        QCOMPARE(readAll(w.bindingsFile()), beforeBindings);

        // An opaque action this install does not have is skipped, not guessed.
        const QString opaque = files.filePath("opaque.json");
        QVERIFY(write(opaque, "{\"format\": \"chords-folder\", \"version\": 1, \"name\": \"Opaque\", \"bindings\": ["
                             "{\"keys\": \"SUPER + ALT + U\", \"description\": \"Mystery\", "
                             "\"actionKind\": \"opaque\", \"action\": \"\"}]}"));
        const QString opaqueId = backend.importFolder(QUrl::fromLocalFile(opaque));
        QVERIFY(!opaqueId.isEmpty());
        QCOMPARE(backend.folders().at(2).toMap().value("name").toString(), QString("Opaque"));
        QCOMPARE(backend.folders().at(2).toMap().value("count").toInt(), 0);
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.bindings(), beforeList);
    }

    // ------------------------------------------------------------------
    // The window

    void windowDrivesTheWholeApp() {
        World world;
        QVERIFY(world.setUp());
        QTemporaryDir themeDir, langDir, folderFiles;
        Translator translator(langDir.path() + "/language");
        Theme theme(themeDir.path());
        Backend backend(world.home, world.omarchy, world.lua, world.hyprctl);
        QCoreApplication::installTranslator(&translator);
        QQmlApplicationEngine engine;
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError> &errors) {
            for (const QQmlError &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1040, 720);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTRY_VERIFY(!backend.scanning());
        QTest::qWait(50);

        auto find = [&](const QString &name) { return item(window->contentItem(), name); };
        auto selectedId = [&] { return window->property("selectedId").toString(); };
        auto fieldText = [&](const QString &name) {
            auto *field = find(name);
            return field ? field->property("text").toString() : QString();
        };
        auto focused = [&](const QString &name) {
            auto *field = find(name);
            return field && field->property("activeFocus").toBool();
        };
        auto listCount = [&] {
            auto *list = find("bindingList");
            return list ? list->property("count").toInt() : -1;
        };
        auto title = [&] {
            auto *label = find("detailTitle");
            return label ? label->property("text").toString() : QString();
        };
        auto badge = [&] {
            auto *label = find("stateBadge");
            return label ? label->property("text").toString() : QString();
        };
        auto button = [&](const QString &name) { return window->findChild<QObject *>(name); };
        auto openMenu = [&](const QString &picker, const QString &menuName) {
            clickItem(window, find(picker));
            QElapsedTimer wait;
            wait.start();
            while (wait.elapsed() < 5000) {
                auto *popup = window->findChild<QObject *>(menuName);
                if (popup && popup->property("opened").toBool()) {
                    QTest::qWait(40);
                    return true;
                }
                QTest::qWait(10);
            }
            return false;
        };
        auto keyIn = [&](const QString &keyboard, const QString &token) {
            auto *pad = find(keyboard);
            return pad ? item(pad, "key_" + token) : nullptr;
        };
        auto search = [&](const QString &query, const QString &expectId) {
            QTest::keyClick(window, Qt::Key_Slash);
            QTest::qWait(30);
            if (!focused("searchField"))
                return false;
            typeText(window, query);
            QTest::qWait(40);
            const bool matched = selectedId() == expectId;
            QTest::keyClick(window, Qt::Key_Escape);
            QTest::qWait(40);
            return matched && !focused("searchField") && selectedId() == expectId;
        };

        // Opening state: all 14 bindings, the first one (Terminal) loaded.
        QCOMPARE(listCount(), 14);
        auto *list = find("bindingList");
        QCOMPARE(list->property("currentIndex").toInt(), 0);
        QCOMPARE(selectedId(), QString("b0"));
        QCOMPARE(title(), QString("Terminal"));
        QCOMPARE(badge(), QString("Default"));
        QCOMPARE(fieldText("commandField"), QString("omarchy-launch-terminal"));
        QVERIFY(!button("saveButton")->property("enabled").toBool());
        QVERIFY(!button("undoButton")->property("enabled").toBool());
        // Text on the accent reads in accentForeground.
        auto *saveItem = find("saveButton");
        auto *saveLabel = saveItem->property("contentItem").value<QQuickItem *>();
        QCOMPARE(saveLabel->property("color").value<QColor>(), theme.accentForeground());
        QCOMPARE(window->color(), theme.background());

        // The on-screen keyboard previews the chord and selects keys by click:
        // modifiers toggle, a regular key replaces the main key.
        auto *detailKeyboard = find("detailKeyboard");
        QVERIFY(detailKeyboard);
        QCOMPARE(detailKeyboard->property("keys").toString(), QString("SUPER + RETURN"));
        QVERIFY(keyIn("detailKeyboard", "SUPER") && keyIn("detailKeyboard", "SUPER")->property("active").toBool());
        QVERIFY(keyIn("detailKeyboard", "RETURN") && keyIn("detailKeyboard", "RETURN")->property("active").toBool());
        QVERIFY(keyIn("detailKeyboard", "K") && !keyIn("detailKeyboard", "K")->property("active").toBool());
        clickItem(window, keyIn("detailKeyboard", "SHIFT"));
        QTRY_COMPARE(fieldText("keysField"), QString("SUPER + SHIFT + RETURN"));
        QCOMPARE(bindingById(backend, QStringLiteral("b0")).value("keys").toString(), QString("SUPER + SHIFT + RETURN"));
        QTRY_VERIFY(keyIn("detailKeyboard", "SHIFT")->property("active").toBool());
        clickItem(window, keyIn("detailKeyboard", "K"));
        QTRY_COMPARE(fieldText("keysField"), QString("SUPER + SHIFT + K"));
        QCOMPARE(bindingById(backend, QStringLiteral("b0")).value("keys").toString(), QString("SUPER + SHIFT + K"));
        QTRY_VERIFY(keyIn("detailKeyboard", "K")->property("active").toBool());
        clickItem(window, keyIn("detailKeyboard", "SUPER"));
        QTRY_COMPARE(fieldText("keysField"), QString("SHIFT + K"));
        QCOMPARE(bindingById(backend, QStringLiteral("b0")).value("keys").toString(), QString("SHIFT + K"));
        clickItem(window, keyIn("detailKeyboard", "CTRL"));
        QTRY_COMPARE(fieldText("keysField"), QString("CTRL + SHIFT + K"));
        QCOMPARE(bindingById(backend, QStringLiteral("b0")).value("keys").toString(), QString("CTRL + SHIFT + K"));
        clickItem(window, keyIn("detailKeyboard", "SHIFT"));
        QTRY_COMPARE(fieldText("keysField"), QString("CTRL + K"));
        QCOMPARE(bindingById(backend, QStringLiteral("b0")).value("keys").toString(), QString("CTRL + K"));
        QVERIFY(!keyIn("detailKeyboard", "SHIFT")->property("active").toBool());
        QTest::keyClick(window, Qt::Key_R);
        QTRY_COMPARE(fieldText("keysField"), QString("SUPER + RETURN"));
        QCOMPARE(badge(), QString("Default"));
        QVERIFY(!backend.dirty());
        QVERIFY(keyIn("detailKeyboard", "SUPER")->property("active").toBool());
        QVERIFY(keyIn("detailKeyboard", "RETURN")->property("active").toBool());
        QVERIFY(!keyIn("detailKeyboard", "K")->property("active").toBool());

        // Arrow keys walk the sorted list: the second Terminal is next.
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(selectedId(), QString("b7"));
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(selectedId(), QString("b1"));
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(selectedId(), QString("b7"));
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(selectedId(), QString("b0"));

        // Searching narrows the list; Escape clears it but keeps the choice.
        QTest::keyClick(window, Qt::Key_Slash);
        QVERIFY(focused("searchField"));
        typeText(window, "workspace 2");
        QCOMPARE(listCount(), 1);
        QCOMPARE(selectedId(), idFor(backend, "Switch to workspace 2"));
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!focused("searchField"));
        QCOMPARE(listCount(), 14);
        const QString ws2 = idFor(backend, "Switch to workspace 2");
        const QString ws3 = idFor(backend, "Switch to workspace 3");
        QCOMPARE(selectedId(), ws2);
        QCOMPARE(title(), QString("Switch to workspace 2"));
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(selectedId(), ws3);
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(selectedId(), ws2);

        // Changed filter hides untouched bindings.
        QTest::keyClick(window, Qt::Key_C);
        QCOMPARE(listCount(), 0);
        auto *empty = find("emptyList");
        QVERIFY(empty && empty->isVisible());
        QTest::keyClick(window, Qt::Key_A);
        QCOMPARE(listCount(), 14);
        QVERIFY(empty && !empty->isVisible());

        // Removing and restoring from the keyboard.
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(badge(), QString("Removed"));
        QVERIFY(button("restoreRemovedButton") != nullptr);
        auto *restoreRemoved = find("restoreRemovedButton");
        QVERIFY(restoreRemoved && restoreRemoved->isVisible());
        QVERIFY(button("saveButton")->property("enabled").toBool());
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(badge(), QString("Default"));
        QVERIFY(!backend.dirty());

        // Edit the name through the keyboard: Tab reaches search, keys, name.
        const QString full = idFor(backend, "Full screen");
        QVERIFY(search("Full screen", full));
        QCOMPARE(title(), QString("Full screen"));
        QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(focused("searchField"));
        QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(focused("keysField"));
        QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(focused("nameField"));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeText(window, "Zen mode");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(backend.bindings().isEmpty(), false);
        QCOMPARE(badge(), QString("Modified"));
        QCOMPARE(title(), QString("Zen mode"));
        QVERIFY(backend.dirty());
        QVERIFY(button("saveButton")->property("enabled").toBool());
        QVERIFY(button("undoButton")->property("enabled").toBool());
        // Escape leaves the field and commits; R restores the default name.
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!focused("nameField"));
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(badge(), QString("Default"));
        QCOMPARE(title(), QString("Full screen"));
        QVERIFY(!backend.dirty());

        // Invalid shortcut typed into the field shows an error and reverts on blur.
        QTest::keyClick(window, Qt::Key_Tab); // search
        QTest::keyClick(window, Qt::Key_Tab); // keysField
        QVERIFY(focused("keysField"));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeText(window, "k");
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(find("detailError")->isVisible());
        QCOMPARE(backend.editError(), QString("needs-modifier"));
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!focused("keysField"));
        QCOMPARE(fieldText("keysField"), QString("SUPER + F"));
        QCOMPARE(backend.editError(), QString());
        QVERIFY(!backend.dirty());

        // Typing a conflicting shortcut warns inline before it is applied.
        QTest::keyClick(window, Qt::Key_Tab); // search
        QTest::keyClick(window, Qt::Key_Tab); // keysField
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeText(window, "super+shift+t");
        QTRY_VERIFY(find("detailConflict")->isVisible());
        QVERIFY(find("detailConflict")->property("text").toString().contains("Terminal"));
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!backend.dirty());

        // Recording a free shortcut: Space, wait for the recorder, press keys.
        QVERIFY(selectedId() == full);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(find("recorderArea") && find("recorderArea")->isVisible());
        QTRY_VERIFY(find("recorderArea")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(!find("recorderArea")->isVisible());
        QCOMPARE(badge(), QString("Modified"));
        QCOMPARE(fieldText("keysField"), QString("CTRL + SHIFT + K"));
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("CTRL + SHIFT + K"));
        QVERIFY(button("undoButton")->property("enabled").toBool());

        // A recorded chord without a modifier is refused, and Escape cancels.
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(find("recorderArea") && find("recorderArea")->isVisible());
        QTRY_VERIFY(find("recorderArea")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_J);
        QTest::qWait(30);
        QVERIFY(find("recorderArea")->isVisible());
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("CTRL + SHIFT + K"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!find("recorderArea")->isVisible());
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("CTRL + SHIFT + K"));

        // Recording a taken chord asks for it twice, so a stray combo doesn't move it.
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(find("recorderArea") && find("recorderArea")->isVisible());
        QTRY_VERIFY(find("recorderArea")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_S, Qt::MetaModifier); // SUPER + S: unused here
        QTRY_VERIFY(!find("recorderArea")->isVisible());
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("SUPER + S"));
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(find("recorderArea") && find("recorderArea")->isVisible());
        QTRY_VERIFY(find("recorderArea")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_F, Qt::MetaModifier); // SUPER + F: workspace? full's old slot now free
        QTRY_VERIFY(!find("recorderArea")->isVisible());
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("SUPER + F"));

        // Record a chord that is taken by Toggle top bar: first press warns and waits.
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(find("recorderArea") && find("recorderArea")->isVisible());
        QTRY_VERIFY(find("recorderArea")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space, Qt::MetaModifier | Qt::ShiftModifier); // SUPER + SHIFT + SPACE
        QTest::qWait(40);
        QVERIFY(find("recorderArea")->isVisible());
        QVERIFY(find("recorderConflict")->isVisible());
        QVERIFY(find("recorderConflict")->property("text").toString().contains("Toggle top bar"));
        QTest::keyClick(window, Qt::Key_Space, Qt::MetaModifier | Qt::ShiftModifier);
        QTRY_VERIFY(!find("recorderArea")->isVisible());
        const QString topBar = idFor(backend, "Toggle top bar");
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("SUPER + SHIFT + SPACE"));
        QCOMPARE(stateOf(backend, topBar), QString("removed"));
        QCOMPARE(bindingById(backend, full).value("state").toString(), QString("modified"));

        // Undo puts the displaced binding back.
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("SUPER + F"));
        QCOMPARE(stateOf(backend, topBar), QString("default"));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(bindingById(backend, full).value("keys").toString(), QString("SUPER + SHIFT + SPACE"));
        QCOMPARE(stateOf(backend, topBar), QString("removed"));

        // Lua actions show read-only details and still allow renaming and moving.
        const QString focusNext = idFor(backend, "Focus on next window");
        QVERIFY(search("Focus on next window", focusNext));
        QCOMPARE(badge(), QString("Default"));
        QVERIFY(find("luaAction") && find("luaAction")->isVisible());
        QVERIFY(find("luaAction")->property("text").toString().contains("hl.dsp.window.cycle_next"));
        QVERIFY(!find("commandField")->isVisible());
        // This one shares ALT + TAB with a companion; move its companion first
        // by typing its own name to see the built-in action cannot be renamed.
        const QString universal = idFor(backend, "Universal copy");
        QVERIFY(search("Universal copy", universal));
        auto *nameField = find("nameField");
        QVERIFY(nameField->property("readOnly").toBool());
        auto *keysField = find("keysField");
        QVERIFY(keysField->property("readOnly").toBool());
        auto *recordButton = window->findChild<QObject *>("recordButton");
        QVERIFY(!recordButton->property("enabled").toBool());
        QVERIFY(bindingById(backend, universal).value("actionKind").toString() == "opaque");

        // The new-binding draft, opened by N and filled by typing.
        QTest::keyClick(window, Qt::Key_N);
        QTRY_VERIFY(find("newPanel") && find("newPanel")->isVisible());
        QTRY_VERIFY(focused("draftKeys"));
        QVERIFY(find("detailPane") && !find("detailPane")->isVisible());
        typeText(window, "k");
        QTest::keyClick(window, Qt::Key_Return); // name
        QVERIFY(focused("draftName"));
        typeText(window, "Lock screen");
        QTest::keyClick(window, Qt::Key_Return); // command
        QVERIFY(focused("draftCommand"));
        typeText(window, "loginctl lock-session");
        QTest::keyClick(window, Qt::Key_Return); // add -> invalid shortcut
        QVERIFY(find("newPanel")->isVisible());
        QVERIFY(find("draftError")->isVisible());
        QCOMPARE(backend.editError(), QString("needs-modifier"));
        QCOMPARE(backend.bindings().size(), 14);

        // Fix the shortcut in the draft and add it.
        QTest::keyClick(window, Qt::Key_Tab); // wraps? go via mouse-free focus: focus keys field directly
        // Clicking the keys field puts the caret there, as a pointer would.
        clickItem(window, find("draftKeys"));
        QVERIFY(focused("draftKeys"));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeText(window, "super+alt+l");
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(focused("draftName"));
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(focused("draftCommand"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!find("newPanel")->isVisible());
        QCOMPARE(backend.bindings().size(), 15);
        const QString fresh = idFor(backend, "Lock screen");
        QVERIFY(!fresh.isEmpty());
        QCOMPARE(selectedId(), fresh);
        QCOMPARE(title(), QString("Lock screen"));
        QCOMPARE(badge(), QString("Custom"));
        QCOMPARE(fieldText("keysField"), QString("SUPER + ALT + L"));
        QCOMPARE(fieldText("commandField"), QString("loginctl lock-session"));
        QVERIFY(backend.dirty());

        // Save with Ctrl+S: writes the block, preserves the outside, reloads.
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        QTRY_COMPARE(lines(world.calls()), 2);
        QTRY_VERIFY(backend.saveError().isEmpty());
        QVERIFY(!backend.dirty());
        QVERIFY(!button("saveButton")->property("enabled").toBool());
        const QString saved = QString::fromUtf8(readAll(world.bindingsFile()));
        QVERIFY(saved.contains("o.bind(\"SUPER + ALT + L\", \"Lock screen\", hl.dsp.exec_cmd(\"loginctl lock-session\")) -- id:" + fresh + "\n"));
        QVERIFY(saved.contains("-- Keep personal notes above the managed section."));

        // Undo after saving makes the window dirty again; redo cleans it.
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(backend.dirty());
        QCOMPARE(find("dirtyLabel")->isVisible(), true);
        QCOMPARE(backend.bindings().size(), 14);
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(!backend.dirty());
        QCOMPARE(backend.bindings().size(), 15);

        // Quit with unsaved work asks first; Return saves and closes the dialog.
        QVERIFY(search("Lock screen", fresh));
        QCOMPARE(selectedId(), fresh);
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(backend.bindings().size(), 14);
        QVERIFY(backend.dirty());
        QTest::keyClick(window, Qt::Key_Q);
        QTRY_VERIFY(window->findChild<QObject *>("quitDialog")->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!window->findChild<QObject *>("quitDialog")->property("opened").toBool());
        QVERIFY(backend.dirty());
        QTest::keyClick(window, Qt::Key_Q);
        QTRY_VERIFY(window->findChild<QObject *>("quitDialog")->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!window->findChild<QObject *>("quitDialog")->property("opened").toBool());
        QTRY_VERIFY(!backend.dirty());
        QTRY_VERIFY(lines(world.calls()) >= 4);
        const QString discarded = QString::fromUtf8(readAll(world.bindingsFile()));
        QVERIFY(!discarded.contains("Lock screen"));

        // Help overlay toggles with ? and closes with Escape.
        QTest::keyClick(window, Qt::Key_Question);
        QTest::qWait(30);
        auto *help = window->findChild<QObject *>("help");
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());
        QTest::qWait(30);
        clickItem(window, find("helpButton"));
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Question);
        QTRY_VERIFY(!help->property("visible").toBool());

        // The New binding button and the Add button answer the mouse too.
        clickItem(window, find("addButton"));
        QTRY_VERIFY(find("newPanel") && find("newPanel")->isVisible());
        QTRY_VERIFY(focused("draftKeys"));
        typeText(window, "super+alt+m");
        QTest::keyClick(window, Qt::Key_Return);
        QTest::qWait(30);
        typeText(window, "Mouse thing");
        QTest::keyClick(window, Qt::Key_Return);
        QTest::qWait(30);
        typeText(window, "true");
        QTest::keyClick(window, Qt::Key_Tab); // out of the field, keyboard main action adds
        QVERIFY(!focused("draftCommand"));
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!find("newPanel")->isVisible());
        QCOMPARE(backend.bindings().size(), 15);

        // The draft has the same clickable keyboard.
        QTest::keyClick(window, Qt::Key_N);
        QTRY_VERIFY(find("newPanel")->isVisible());
        clickItem(window, keyIn("draftKeyboard", "SUPER"));
        clickItem(window, keyIn("draftKeyboard", "K"));
        QTRY_COMPARE(fieldText("draftKeys"), QString("SUPER + K"));
        QVERIFY(keyIn("draftKeyboard", "SUPER")->property("active").toBool());
        QVERIFY(keyIn("draftKeyboard", "K")->property("active").toBool());

        // Cancel returns to the selected binding without adding anything.
        auto *draftScroll = find("draftScroll");
        auto *draftFlick = draftScroll ? draftScroll->property("contentItem").value<QQuickItem *>() : nullptr;
        QVERIFY(draftFlick);
        draftFlick->setProperty("contentY", std::max(0.0, draftFlick->property("contentHeight").toReal()
                                                             - draftFlick->height()));
        QTest::qWait(40);
        clickItem(window, find("draftCancel"));
        QTRY_VERIFY(!find("newPanel")->isVisible());
        QCOMPARE(backend.bindings().size(), 15);

        // Clearing the unsaved addition with undo leaves a clean window.
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!backend.dirty());

        // Typing in a field is pending work: Save enables at once and clicking
        // it commits the field and writes the file without pressing Return.
        const QString fullId = idFor(backend, "Full screen");
        QVERIFY(search("Full screen", fullId));
        QTest::keyClick(window, Qt::Key_Tab); // search
        QTest::keyClick(window, Qt::Key_Tab); // keysField
        QTest::keyClick(window, Qt::Key_Tab); // nameField
        QVERIFY(focused("nameField"));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeText(window, "Saved by button");
        QTRY_VERIFY(button("saveButton")->property("enabled").toBool());
        QCOMPARE(find("dirtyLabel")->isVisible(), true);
        clickItem(window, find("saveButton"));
        QTRY_VERIFY(!backend.dirty());
        QVERIFY(!button("saveButton")->property("enabled").toBool());
        QCOMPARE(title(), QString("Saved by button"));
        QVERIFY(QString::fromUtf8(readAll(world.bindingsFile())).contains("Saved by button"));
        QTest::keyClick(window, Qt::Key_Escape); // leave the field for window shortcuts

        // A filled draft can be saved with the header Save button too.
        QTest::keyClick(window, Qt::Key_N);
        QTRY_VERIFY(find("newPanel")->isVisible());
        typeText(window, "super+alt+j");
        QTest::keyClick(window, Qt::Key_Return);
        typeText(window, "From draft button");
        QTest::keyClick(window, Qt::Key_Return);
        typeText(window, "true");
        QTRY_VERIFY(button("saveButton")->property("enabled").toBool());
        clickItem(window, find("saveButton"));
        QTRY_VERIFY(!find("newPanel")->isVisible());
        QTRY_VERIFY(!backend.dirty());
        QVERIFY(QString::fromUtf8(readAll(world.bindingsFile())).contains("From draft button"));

        // Folders: create, filter, rename and delete them through the menus and dialogs.
        const auto beforeFolders = backend.bindings().length();
        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("newFolderButton") && find("newFolderButton")->isVisible());
        clickItem(window, find("newFolderButton"));
        QTRY_VERIFY(window->findChild<QObject *>("folderDialog")->property("opened").toBool());
        QTRY_VERIFY(focused("folderNameField"));
        typeText(window, "Work");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!window->findChild<QObject *>("folderDialog")->property("opened").toBool());
        QTRY_COMPARE(backend.folders().size(), 2);
        const QString workFolder = backend.folders().at(1).toMap().value("id").toString();
        QTRY_COMPARE(window->property("folderFilter").toString(), workFolder);
        QTRY_COMPARE(listCount(), 0);

        // Move a binding into the folder from its detail view, then filter by it.
        QTest::qWait(100);
        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("folder_all") && find("folder_all")->isVisible());
        clickItem(window, find("folder_all"));
        QTRY_COMPARE(window->property("folderFilter").toString(), QString("all"));
        QTRY_COMPARE(listCount(), beforeFolders);

        // The draft has its own folder menu.
        QTest::keyClick(window, Qt::Key_N);
        QTRY_VERIFY(find("newPanel")->isVisible());
        QVERIFY(openMenu("draftFolderMenu", "draftFolder_menu"));
        QTRY_VERIFY(find("draftFolder_" + workFolder) && find("draftFolder_" + workFolder)->isVisible());
        clickItem(window, find("draftFolder_" + workFolder));
        QTRY_COMPARE(window->property("draftFolder").toString(), workFolder);
        clickItem(window, find("draftCancel"));
        QTRY_VERIFY(!find("newPanel")->isVisible());

        const QString terminalId = idFor(backend, "Terminal");
        QVERIFY(search("Terminal", terminalId));
        QVERIFY(openMenu("detailFolderMenu", "detailFolder_menu"));
        QTRY_VERIFY(find("detailFolder_" + workFolder) && find("detailFolder_" + workFolder)->isVisible());
        clickItem(window, find("detailFolder_" + workFolder));
        QTRY_COMPARE(bindingById(backend, terminalId).value("folder").toString(), workFolder);
        QTRY_VERIFY(!backend.dirty());
        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("folder_" + workFolder) && find("folder_" + workFolder)->isVisible());
        QTRY_COMPARE(find("folder_" + workFolder)->property("count").toInt(), 1);
        clickItem(window, find("folder_" + workFolder));
        QTRY_COMPARE(window->property("folderFilter").toString(), workFolder);
        QTRY_COMPARE(listCount(), 1);

        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("editFolderButton") && find("editFolderButton")->isVisible());
        clickItem(window, find("editFolderButton"));
        QTRY_VERIFY(window->findChild<QObject *>("folderDialog")->property("opened").toBool());
        QTRY_VERIFY(focused("folderNameField"));
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeText(window, "Office");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!window->findChild<QObject *>("folderDialog")->property("opened").toBool());
        QTRY_COMPARE(backend.folders().at(1).toMap().value("name").toString(), QString("Office"));
        QCOMPARE(window->property("folderFilter").toString(), workFolder);

        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("editFolderButton") && find("editFolderButton")->isVisible());
        clickItem(window, find("editFolderButton"));
        QTRY_VERIFY(window->findChild<QObject *>("folderDialog")->property("opened").toBool());
        clickItem(window, find("folderDeleteButton"));
        QTRY_VERIFY(!window->findChild<QObject *>("folderDialog")->property("opened").toBool());
        QTRY_COMPARE(backend.folders().size(), 1);
        QTRY_COMPARE(listCount(), beforeFolders);
        QTRY_COMPARE(window->property("folderFilter").toString(), QString("default"));
        QTRY_COMPARE(bindingById(backend, terminalId).value("folder").toString(), QString("default"));
        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("folder_default") && find("folder_default")->isVisible());
        QTRY_COMPARE(find("folder_default")->property("count").toInt(), beforeFolders);
        clickItem(window, find("folder_default"));

        // Folder files: saving is offered for a real folder, opening always.
        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("saveFolderButton") && find("saveFolderButton")->isVisible());
        QTRY_VERIFY(find("openFolderButton") && find("openFolderButton")->isVisible());
        QMetaObject::invokeMethod(window->findChild<QObject *>("folder_menu"), "close");
        QTRY_VERIFY(!window->findChild<QObject *>("folder_menu")->property("opened").toBool());
        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("folder_all") && find("folder_all")->isVisible());
        clickItem(window, find("folder_all"));
        QTRY_COMPARE(window->property("folderFilter").toString(), QString("all"));
        QVERIFY(openMenu("folderMenu", "folder_menu"));
        QTRY_VERIFY(find("openFolderButton") && find("openFolderButton")->isVisible());
        QVERIFY(!find("saveFolderButton")->isVisible());
        QMetaObject::invokeMethod(window->findChild<QObject *>("folder_menu"), "close");
        QTRY_VERIFY(!window->findChild<QObject *>("folder_menu")->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_C);
        QTRY_VERIFY(window->property("filterChanged").toBool());

        // Opening a shared folder selects it automatically and drops Changed.
        const QString sharedPath = folderFiles.filePath("shared.json");
        QVERIFY(write(sharedPath, "{\"format\": \"chords-folder\", \"version\": 1, \"name\": \"Shared\", \"bindings\": []}"));
        QVERIFY(QMetaObject::invokeMethod(window, "openFolderFile",
                                         Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(sharedPath)))));
        const QString sharedFolder = backend.folders().last().toMap().value("id").toString();
        QTRY_COMPARE(window->property("folderFilter").toString(), sharedFolder);
        QCOMPARE(window->property("filterChanged").toBool(), false);
        QCOMPARE(listCount(), 0);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(ChordsTests)
#include "chords_tests.moc"
