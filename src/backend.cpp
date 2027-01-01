#include "backend.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

namespace {

const QString kBlockStart = QStringLiteral("-- >>> chords >>>");
const QString kBlockEnd = QStringLiteral("-- <<< chords <<<");

bool isModifier(const QString &token, QString *canonical) {
    const QString lower = token.trimmed().toLower();
    if (lower == "super" || lower == "meta" || lower == "win" || lower == "windows" || lower == "mod4"
        || lower == "cmd" || lower == "command") {
        *canonical = QStringLiteral("SUPER");
        return true;
    }
    if (lower == "ctrl" || lower == "control" || lower == "ctl") {
        *canonical = QStringLiteral("CTRL");
        return true;
    }
    if (lower == "alt" || lower == "mod1" || lower == "option") {
        *canonical = QStringLiteral("ALT");
        return true;
    }
    if (lower == "shift") {
        *canonical = QStringLiteral("SHIFT");
        return true;
    }
    return false;
}

QString normalizeKeyToken(const QString &raw) {
    QString token = raw.trimmed();
    if (token.isEmpty())
        return {};
    const QString lower = token.toLower();

    static const QHash<QString, QString> punctuation{
        {QStringLiteral("-"), QStringLiteral("minus")},          {QStringLiteral("_"), QStringLiteral("minus")},
        {QStringLiteral("="), QStringLiteral("equal")},          {QStringLiteral("+"), QStringLiteral("equal")},
        {QStringLiteral("["), QStringLiteral("bracketleft")},    {QStringLiteral("{"), QStringLiteral("bracketleft")},
        {QStringLiteral("]"), QStringLiteral("bracketright")},   {QStringLiteral("}"), QStringLiteral("bracketright")},
        {QStringLiteral("\\"), QStringLiteral("backslash")},     {QStringLiteral("|"), QStringLiteral("backslash")},
        {QStringLiteral(";"), QStringLiteral("semicolon")},      {QStringLiteral(":"), QStringLiteral("semicolon")},
        {QStringLiteral("'"), QStringLiteral("apostrophe")},     {QStringLiteral("\""), QStringLiteral("apostrophe")},
        {QStringLiteral("`"), QStringLiteral("grave")},          {QStringLiteral("~"), QStringLiteral("grave")},
        {QStringLiteral(","), QStringLiteral("comma")},          {QStringLiteral("<"), QStringLiteral("comma")},
        {QStringLiteral("."), QStringLiteral("period")},         {QStringLiteral(">"), QStringLiteral("period")},
        {QStringLiteral("/"), QStringLiteral("slash")},          {QStringLiteral("?"), QStringLiteral("slash")},
        {QStringLiteral("!"), QStringLiteral("1")},              {QStringLiteral("@"), QStringLiteral("2")},
        {QStringLiteral("#"), QStringLiteral("3")},              {QStringLiteral("$"), QStringLiteral("4")},
        {QStringLiteral("%"), QStringLiteral("5")},              {QStringLiteral("^"), QStringLiteral("6")},
        {QStringLiteral("&"), QStringLiteral("7")},              {QStringLiteral("*"), QStringLiteral("8")},
        {QStringLiteral("("), QStringLiteral("9")},              {QStringLiteral(")"), QStringLiteral("0")},
    };
    if (punctuation.contains(token))
        return punctuation.value(token);

    static const QHash<QString, QString> named{
        {QStringLiteral("return"), QStringLiteral("RETURN")},       {QStringLiteral("enter"), QStringLiteral("RETURN")},
        {QStringLiteral("escape"), QStringLiteral("ESCAPE")},       {QStringLiteral("esc"), QStringLiteral("ESCAPE")},
        {QStringLiteral("tab"), QStringLiteral("TAB")},             {QStringLiteral("backtab"), QStringLiteral("TAB")},
        {QStringLiteral("space"), QStringLiteral("SPACE")},         {QStringLiteral("spacebar"), QStringLiteral("SPACE")},
        {QStringLiteral("backspace"), QStringLiteral("BACKSPACE")}, {QStringLiteral("bksp"), QStringLiteral("BACKSPACE")},
        {QStringLiteral("delete"), QStringLiteral("DELETE")},       {QStringLiteral("del"), QStringLiteral("DELETE")},
        {QStringLiteral("insert"), QStringLiteral("INSERT")},       {QStringLiteral("ins"), QStringLiteral("INSERT")},
        {QStringLiteral("home"), QStringLiteral("HOME")},           {QStringLiteral("end"), QStringLiteral("END")},
        {QStringLiteral("pageup"), QStringLiteral("PAGEUP")},       {QStringLiteral("prior"), QStringLiteral("PAGEUP")},
        {QStringLiteral("pagedown"), QStringLiteral("PAGEDOWN")},   {QStringLiteral("next"), QStringLiteral("PAGEDOWN")},
        {QStringLiteral("left"), QStringLiteral("LEFT")},           {QStringLiteral("right"), QStringLiteral("RIGHT")},
        {QStringLiteral("up"), QStringLiteral("UP")},               {QStringLiteral("down"), QStringLiteral("DOWN")},
        {QStringLiteral("print"), QStringLiteral("PRINT")},         {QStringLiteral("printscreen"), QStringLiteral("PRINT")},
        {QStringLiteral("pause"), QStringLiteral("PAUSE")},         {QStringLiteral("capslock"), QStringLiteral("CAPSLOCK")},
        {QStringLiteral("numlock"), QStringLiteral("NUMLOCK")},     {QStringLiteral("scrolllock"), QStringLiteral("SCROLL_LOCK")},
        {QStringLiteral("menu"), QStringLiteral("MENU")},           {QStringLiteral("minus"), QStringLiteral("minus")},
        {QStringLiteral("equal"), QStringLiteral("equal")},         {QStringLiteral("bracketleft"), QStringLiteral("bracketleft")},
        {QStringLiteral("bracketright"), QStringLiteral("bracketright")},
        {QStringLiteral("backslash"), QStringLiteral("backslash")}, {QStringLiteral("semicolon"), QStringLiteral("semicolon")},
        {QStringLiteral("apostrophe"), QStringLiteral("apostrophe")},
        {QStringLiteral("grave"), QStringLiteral("grave")},         {QStringLiteral("comma"), QStringLiteral("comma")},
        {QStringLiteral("period"), QStringLiteral("period")},       {QStringLiteral("slash"), QStringLiteral("slash")},
    };
    if (named.contains(lower))
        return named.value(lower);

    static const QHash<QString, QString> xf86{
        {QStringLiteral("xf86audioraisevolume"), QStringLiteral("XF86AudioRaiseVolume")},
        {QStringLiteral("xf86audiolowervolume"), QStringLiteral("XF86AudioLowerVolume")},
        {QStringLiteral("xf86audiomute"), QStringLiteral("XF86AudioMute")},
        {QStringLiteral("xf86audiomicmute"), QStringLiteral("XF86AudioMicMute")},
        {QStringLiteral("xf86audioplay"), QStringLiteral("XF86AudioPlay")},
        {QStringLiteral("xf86audiopause"), QStringLiteral("XF86AudioPause")},
        {QStringLiteral("xf86audionext"), QStringLiteral("XF86AudioNext")},
        {QStringLiteral("xf86audioprev"), QStringLiteral("XF86AudioPrev")},
        {QStringLiteral("xf86audiostop"), QStringLiteral("XF86AudioStop")},
        {QStringLiteral("xf86audiorecord"), QStringLiteral("XF86AudioRecord")},
        {QStringLiteral("xf86audiorewind"), QStringLiteral("XF86AudioRewind")},
        {QStringLiteral("xf86audioforward"), QStringLiteral("XF86AudioForward")},
        {QStringLiteral("xf86audiomedia"), QStringLiteral("XF86AudioMedia")},
        {QStringLiteral("xf86monbrightnessup"), QStringLiteral("XF86MonBrightnessUp")},
        {QStringLiteral("xf86monbrightnessdown"), QStringLiteral("XF86MonBrightnessDown")},
        {QStringLiteral("xf86kbdbrightnessup"), QStringLiteral("XF86KbdBrightnessUp")},
        {QStringLiteral("xf86kbdbrightnessdown"), QStringLiteral("XF86KbdBrightnessDown")},
        {QStringLiteral("xf86kbdlightonoff"), QStringLiteral("XF86KbdLightOnOff")},
        {QStringLiteral("xf86touchpadtoggle"), QStringLiteral("XF86TouchpadToggle")},
        {QStringLiteral("xf86touchpadon"), QStringLiteral("XF86TouchpadOn")},
        {QStringLiteral("xf86touchpadoff"), QStringLiteral("XF86TouchpadOff")},
        {QStringLiteral("xf86display"), QStringLiteral("XF86Display")},
        {QStringLiteral("xf86eject"), QStringLiteral("XF86Eject")},
        {QStringLiteral("xf86poweroff"), QStringLiteral("XF86PowerOff")},
        {QStringLiteral("xf86calculator"), QStringLiteral("XF86Calculator")},
        {QStringLiteral("xf86sleep"), QStringLiteral("XF86Sleep")},
        {QStringLiteral("xf86wakeup"), QStringLiteral("XF86WakeUp")},
        {QStringLiteral("xf86back"), QStringLiteral("XF86Back")},
        {QStringLiteral("xf86forward"), QStringLiteral("XF86Forward")},
        {QStringLiteral("xf86homepage"), QStringLiteral("XF86HomePage")},
        {QStringLiteral("xf86mail"), QStringLiteral("XF86Mail")},
        {QStringLiteral("xf86search"), QStringLiteral("XF86Search")},
        {QStringLiteral("xf86favorites"), QStringLiteral("XF86Favorites")},
        {QStringLiteral("xf86reload"), QStringLiteral("XF86Reload")},
        {QStringLiteral("xf86stop"), QStringLiteral("XF86Stop")},
        {QStringLiteral("xf86www"), QStringLiteral("XF86WWW")},
        {QStringLiteral("xf86mycomputer"), QStringLiteral("XF86MyComputer")},
        {QStringLiteral("xf86launch1"), QStringLiteral("XF86Launch1")},
        {QStringLiteral("xf86launch2"), QStringLiteral("XF86Launch2")},
        {QStringLiteral("xf86launch3"), QStringLiteral("XF86Launch3")},
        {QStringLiteral("xf86launch4"), QStringLiteral("XF86Launch4")},
        {QStringLiteral("xf86launch5"), QStringLiteral("XF86Launch5")},
        {QStringLiteral("xf86launch6"), QStringLiteral("XF86Launch6")},
    };
    if (xf86.contains(lower))
        return xf86.value(lower);

    if (lower.startsWith(QStringLiteral("xf86")) && token.size() > 4)
        return QStringLiteral("XF86") + token.mid(4);

    if (token.size() == 1) {
        const QChar c = token.at(0);
        if (c.isDigit())
            return token;
        if (c.isLetter() && c.unicode() < 128)
            return token.toUpper();
    }

    static const QRegularExpression functionKey(QStringLiteral("^[fF]([1-9]|[12][0-9]|3[0-5])$"));
    const auto function = functionKey.match(token);
    if (function.hasMatch())
        return QStringLiteral("F") + function.captured(1);

    // Kernel-style names keep their exact spelling: code:20, mouse:272,
    // switch:on:Lid Switch, mouse_down.
    if (lower.startsWith(QStringLiteral("code:")) || lower.startsWith(QStringLiteral("mouse:"))
        || lower.startsWith(QStringLiteral("switch:")) || lower.startsWith(QStringLiteral("mouse_")))
        return token;

    return token;
}

QString optionValue(const QVariant &value) {
    switch (value.typeId()) {
    case QMetaType::Bool:
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    case QMetaType::Int:
    case QMetaType::LongLong:
        return QString::number(value.toLongLong());
    case QMetaType::Double:
    case QMetaType::Float: {
        const double number = value.toDouble();
        return number == static_cast<qint64>(number) ? QString::number(static_cast<qint64>(number))
                                                     : QString::number(number, 'g', 15);
    }
    case QMetaType::QString:
        return QString();
    default:
        return {};
    }
}

QString luaQuote(const QString &text) {
    QString out;
    out.reserve(text.size() + 2);
    out += QLatin1Char('"');
    for (const QChar ch : text) {
        switch (ch.unicode()) {
        case '\\':
            out += QStringLiteral("\\\\");
            break;
        case '"':
            out += QStringLiteral("\\\"");
            break;
        case '\n':
            out += QStringLiteral("\\n");
            break;
        case '\r':
            out += QStringLiteral("\\r");
            break;
        case '\t':
            out += QStringLiteral("\\t");
            break;
        default:
            if (ch.unicode() < 0x20)
                out += QStringLiteral("\\%1").arg(static_cast<uint>(ch.unicode()), 3, 10, QLatin1Char('0'));
            else
                out += ch;
        }
    }
    out += QLatin1Char('"');
    return out;
}

int blockPairState(const QString &text, int *startLine, int *endLine) {
    // Returns 0 for no block, 1 for one well-formed pair, -1 for damaged markers.
    int starts = 0, ends = 0;
    int lineStart = 0, lineNumber = 0;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line == kBlockStart) {
            ++starts;
            if (starts == 1)
                *startLine = lineNumber;
        } else if (line == kBlockEnd) {
            ++ends;
            if (ends == 1)
                *endLine = lineNumber;
        }
        lineStart += raw.size() + 1;
        ++lineNumber;
    }
    Q_UNUSED(lineStart);
    if (starts == 0 && ends == 0)
        return 0;
    if (starts == 1 && ends == 1 && *startLine < *endLine)
        return 1;
    return -1;
}

bool validLuaIdentifier(const QString &key) {
    static const QRegularExpression identifier(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    return identifier.match(key).hasMatch();
}

} // namespace

Backend::Backend(const QString &home, const QString &omarchyPath, const QString &lua, const QString &hyprctl,
                 QObject *parent)
    : QObject(parent) {
    const bool sandboxed = !home.isEmpty();
    m_home = QDir::cleanPath(sandboxed ? home : QDir::homePath());
    m_omarchyPath = !omarchyPath.isEmpty() ? QDir::cleanPath(omarchyPath)
                    : !qEnvironmentVariableIsEmpty("OMARCHY_PATH")
                        ? QDir::cleanPath(qEnvironmentVariable("OMARCHY_PATH"))
                        : QStringLiteral("/usr/share/omarchy");
    m_lua = !lua.isEmpty() ? lua : QStandardPaths::findExecutable("lua");
    if (!hyprctl.isEmpty())
        m_hyprctl = hyprctl;
    else if (!qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
        m_hyprctl = QStandardPaths::findExecutable("hyprctl");
    m_bindingsFile = m_home + QStringLiteral("/.config/hypr/bindings.lua");
    m_foldersFile = m_home + QStringLiteral("/.config/chords/folders.json");
    loadFolders();

    QFile script(QStringLiteral(":/scanner.lua"));
    if (script.open(QIODevice::ReadOnly))
        m_scanScript = QString::fromUtf8(script.readAll());

    m_hyprTimeout.setSingleShot(true);
    m_hyprTimeout.setInterval(6000);
    connect(&m_hyprTimeout, &QTimer::timeout, this, [this] {
        if (m_hyprPhase == 0)
            return;
        m_hyprProcess.kill();
        m_hyprPhase = 0;
        setReloadError(tr("Hyprland did not answer while reloading."));
        if (m_reloadPending) {
            m_reloadPending = false;
            runReload();
        }
    });
    connect(&m_hyprProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || m_hyprPhase == 0)
            return;
        m_hyprTimeout.stop();
        m_hyprPhase = 0;
        setReloadError(tr("Could not run hyprctl to apply the new bindings."));
        m_reloadPending = false;
    });
    connect(&m_hyprProcess, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus status) {
                m_hyprTimeout.stop();
                if (m_hyprPhase == 1) {
                    if (status != QProcess::NormalExit || exitCode != 0) {
                        const QString detail = QString::fromLocal8Bit(m_hyprProcess.readAllStandardError()
                                                                      + m_hyprProcess.readAllStandardOutput())
                                                   .trimmed();
                        m_hyprPhase = 0;
                        setReloadError(detail.isEmpty() ? tr("Hyprland rejected the new configuration.") : detail);
                        if (m_reloadPending) {
                            m_reloadPending = false;
                            runReload();
                        }
                        return;
                    }
                    m_hyprProcess.readAllStandardOutput();
                    m_hyprProcess.readAllStandardError();
                    m_hyprPhase = 2;
                    m_hyprProcess.start(m_hyprctl, {QStringLiteral("configerrors")});
                    m_hyprTimeout.start();
                } else if (m_hyprPhase == 2) {
                    const QString errors = QString::fromLocal8Bit(m_hyprProcess.readAllStandardOutput()
                                                                  + m_hyprProcess.readAllStandardError())
                                              .trimmed();
                    m_hyprPhase = 0;
                    setReloadError(errors);
                    if (m_reloadPending) {
                        m_reloadPending = false;
                        runReload();
                    }
                }
            });

    QMetaObject::invokeMethod(this, &Backend::reload, Qt::QueuedConnection);
}

Backend::~Backend() {
    if (m_scanProcess) {
        m_scanProcess->disconnect(this);
        m_scanProcess->kill();
        m_scanProcess->waitForFinished(500);
    }
    if (m_hyprProcess.state() != QProcess::NotRunning) {
        m_hyprProcess.kill();
        m_hyprProcess.waitForFinished(500);
    }
}

// ---------------------------------------------------------------------------
// Chords and keys

bool Backend::parseChord(const QString &input, QString *canonical, QString *errorCode) {
    const QString trimmed = input.trimmed();
    auto fail = [&](const char *code) {
        if (errorCode)
            *errorCode = QString::fromLatin1(code);
        return false;
    };
    if (trimmed.isEmpty())
        return fail("empty");

    bool super = false, ctrl = false, alt = false, shift = false;
    QString key;
    const QStringList tokens = trimmed.split(QLatin1Char('+'), Qt::KeepEmptyParts);
    for (const QString &raw : tokens) {
        const QString token = raw.trimmed();
        if (token.isEmpty())
            return fail("bad-key");
        QString modifier;
        if (isModifier(token, &modifier)) {
            if (modifier == QStringLiteral("SUPER"))
                super = true;
            else if (modifier == QStringLiteral("CTRL"))
                ctrl = true;
            else if (modifier == QStringLiteral("ALT"))
                alt = true;
            else
                shift = true;
            continue;
        }
        if (!key.isEmpty())
            return fail("bad-key");
        key = normalizeKeyToken(token);
        if (key.isEmpty())
            return fail("bad-key");
    }
    if (key.isEmpty())
        return fail("needs-key");

    QStringList parts;
    if (super)
        parts << QStringLiteral("SUPER");
    if (ctrl)
        parts << QStringLiteral("CTRL");
    if (alt)
        parts << QStringLiteral("ALT");
    if (shift)
        parts << QStringLiteral("SHIFT");
    parts << key;
    if (canonical)
        *canonical = parts.join(QStringLiteral(" + "));
    return true;
}

QString Backend::canonicalKeys(const QString &keys) {
    QString canonical;
    return parseChord(keys, &canonical, nullptr) ? canonical : keys.trimmed();
}

// Hyprland remembers the key chord exactly as it was written and compares
// hl.unbind keys after only removing whitespace and lowercasing. Modifier
// order matters there, unlike in Chords' canonical display order.
QString Backend::normalizeDisplayKey(const QString &keys) {
    QString normalized;
    normalized.reserve(keys.size());
    for (const QChar ch : keys)
        if (!ch.isSpace())
            normalized.append(ch.toLower());
    return normalized;
}

// ---------------------------------------------------------------------------
// Folders

QString Backend::bindingFingerprint(const Binding &binding) const {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    auto add = [&](const QString &part) {
        hash.addData(part.toUtf8());
        hash.addData(QByteArrayView("\0", 1));
    };
    add(canonicalKeys(binding.keys));
    add(binding.description);
    add(binding.actionKind);
    add(binding.action);
    QStringList optionKeys = binding.options.keys();
    std::sort(optionKeys.begin(), optionKeys.end());
    for (const QString &key : optionKeys) {
        const QVariant value = binding.options.value(key);
        add(key);
        add(QString::number(value.typeId()));
        add(value.toString());
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString Backend::currentIdentityFingerprint(const QString &id) const {
    if (const Binding *base = baseBinding(id))
        return bindingFingerprint(*base);
    const int index = targetIndex(id);
    if (index >= 0)
        return bindingFingerprint(m_target.at(index));
    return {};
}

int Backend::folderIndex(const QString &id) const {
    for (int i = 0; i < m_folders.size(); ++i)
        if (m_folders.at(i).id == id)
            return i;
    return -1;
}

QString Backend::folderNameForId(const QString &id) const {
    if (id == QStringLiteral("default") || id.isEmpty())
        return QStringLiteral("Default");
    const int index = folderIndex(id);
    return index >= 0 ? m_folders.at(index).name : QStringLiteral("Default");
}

QString Backend::bindingFolder(const QString &id) const {
    const QString folder = m_bindingFolders.value(id);
    if (!folder.isEmpty() && folderIndex(folder) >= 0)
        return folder;
    return QStringLiteral("default");
}

bool Backend::folderNameTaken(const QString &name, const QString &exceptId) const {
    if (name.compare(QStringLiteral("Default"), Qt::CaseInsensitive) == 0)
        return true;
    for (const Folder &folder : m_folders)
        if (folder.id != exceptId && folder.name.compare(name, Qt::CaseInsensitive) == 0)
            return true;
    return false;
}

QVariantList Backend::folders() const {
    QHash<QString, int> counts;
    QSet<QString> active;
    for (const Binding &binding : m_target) {
        active.insert(binding.id);
        ++counts[bindingFolder(binding.id)];
    }
    for (const Binding &binding : m_base)
        if (!active.contains(binding.id))
            ++counts[bindingFolder(binding.id)];

    QVariantList result;
    QVariantMap builtin;
    builtin.insert(QStringLiteral("id"), QStringLiteral("default"));
    builtin.insert(QStringLiteral("name"), QStringLiteral("Default"));
    builtin.insert(QStringLiteral("builtin"), true);
    builtin.insert(QStringLiteral("count"), counts.value(QStringLiteral("default")));
    result.append(builtin);
    for (const Folder &folder : m_folders) {
        QVariantMap record;
        record.insert(QStringLiteral("id"), folder.id);
        record.insert(QStringLiteral("name"), folder.name);
        record.insert(QStringLiteral("builtin"), false);
        record.insert(QStringLiteral("count"), counts.value(folder.id));
        result.append(record);
    }
    return result;
}

void Backend::loadFolders() {
    m_folders.clear();
    m_bindingFolders.clear();
    m_bindingFingerprints.clear();
    m_nextFolder = 1;
    m_foldersDirty = false;
    if (!QFileInfo::exists(m_foldersFile))
        return;
    QFile file(m_foldersFile);
    if (!file.open(QIODevice::ReadOnly)) {
        setFolderError(tr("Could not read folders: %1").arg(file.errorString()));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isObject()) {
        setFolderError(tr("Could not read folders: %1")
                           .arg(parseError.error == QJsonParseError::NoError ? tr("not a JSON object")
                                                                             : parseError.errorString()));
        return;
    }
    const QJsonObject root = document.object();
    for (const QJsonValue &value : root.value(QStringLiteral("folders")).toArray()) {
        const QJsonObject object = value.toObject();
        const QString id = object.value(QStringLiteral("id")).toString().trimmed();
        const QString name = object.value(QStringLiteral("name")).toString().trimmed();
        if (id.isEmpty() || id == QStringLiteral("default") || folderIndex(id) >= 0 || name.isEmpty()
            || folderNameTaken(name, {}))
            continue;
        m_folders.append({id, name});
        if (id.startsWith(QLatin1Char('f'))) {
            bool ok = false;
            const int number = id.mid(1).toInt(&ok);
            if (ok && number >= m_nextFolder)
                m_nextFolder = number + 1;
        }
    }
    const QJsonObject assignments = root.value(QStringLiteral("assignments")).toObject();
    for (auto it = assignments.constBegin(); it != assignments.constEnd(); ++it) {
        if (it.key().isEmpty() || !it.value().isObject())
            continue;
        const QJsonObject entry = it.value().toObject();
        const QString folder = entry.value(QStringLiteral("folder")).toString();
        if (folderIndex(folder) < 0)
            continue;
        m_bindingFolders.insert(it.key(), folder);
        m_bindingFingerprints.insert(it.key(), entry.value(QStringLiteral("fingerprint")).toString());
    }
}

bool Backend::writeFoldersFile(const QList<Folder> &folders, const QHash<QString, QString> &assignments,
                               const QHash<QString, QString> &fingerprints) {
    QJsonArray folderArray;
    QSet<QString> folderIds;
    for (const Folder &folder : folders) {
        QJsonObject object;
        object.insert(QStringLiteral("id"), folder.id);
        object.insert(QStringLiteral("name"), folder.name);
        folderArray.append(object);
        folderIds.insert(folder.id);
    }
    QJsonObject assignmentObject;
    for (auto it = assignments.constBegin(); it != assignments.constEnd(); ++it) {
        if (it.key().isEmpty() || !folderIds.contains(it.value()))
            continue;
        QJsonObject entry;
        entry.insert(QStringLiteral("folder"), it.value());
        entry.insert(QStringLiteral("fingerprint"), fingerprints.value(it.key()));
        assignmentObject.insert(it.key(), entry);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("folders"), folderArray);
    root.insert(QStringLiteral("assignments"), assignmentObject);
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    const QString directory = QFileInfo(m_foldersFile).absolutePath();
    if (!QDir().mkpath(directory)) {
        setFolderError(tr("Could not save folders: %1").arg(directory));
        return false;
    }
    QSaveFile file(m_foldersFile);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        setFolderError(tr("Could not save folders: %1").arg(file.errorString()));
        return false;
    }
    return true;
}

bool Backend::persistFolders() {
    if (!writeFoldersFile(m_folders, m_bindingFolders, m_bindingFingerprints))
        return false;
    m_foldersDirty = false;
    setFolderError({});
    return true;
}

void Backend::reconcileFolders() {
    if (m_bindingFolders.isEmpty() && m_bindingFingerprints.isEmpty())
        return;
    QHash<QString, QString> nextFolders;
    QHash<QString, QString> nextFingerprints;
    QSet<QString> claimed;
    for (auto it = m_bindingFolders.constBegin(); it != m_bindingFolders.constEnd(); ++it) {
        const QString id = it.key();
        const QString fingerprint = currentIdentityFingerprint(id);
        if (!fingerprint.isEmpty() && fingerprint == m_bindingFingerprints.value(id)) {
            nextFolders.insert(id, it.value());
            nextFingerprints.insert(id, fingerprint);
            claimed.insert(id);
        }
    }
    // A changed Omarchy default can shift the positional bN ids. Follow the
    // binding by its content so its folder does not jump to another shortcut.
    for (auto it = m_bindingFolders.constBegin(); it != m_bindingFolders.constEnd(); ++it) {
        const QString id = it.key();
        if (claimed.contains(id))
            continue;
        const QString fingerprint = m_bindingFingerprints.value(id);
        if (fingerprint.isEmpty())
            continue;
        for (const Binding &binding : m_base) {
            if (claimed.contains(binding.id) || bindingFingerprint(binding) != fingerprint)
                continue;
            nextFolders.insert(binding.id, it.value());
            nextFingerprints.insert(binding.id, fingerprint);
            claimed.insert(binding.id);
            break;
        }
    }
    if (nextFolders != m_bindingFolders || nextFingerprints != m_bindingFingerprints) {
        m_bindingFolders = nextFolders;
        m_bindingFingerprints = nextFingerprints;
        m_foldersDirty = true;
    }
}

void Backend::refreshFolderFingerprints() {
    if (m_bindingFolders.isEmpty())
        return;
    bool changed = false;
    for (auto it = m_bindingFolders.constBegin(); it != m_bindingFolders.constEnd(); ++it) {
        const QString id = it.key();
        const QString fingerprint = currentIdentityFingerprint(id);
        if (fingerprint.isEmpty() || m_bindingFingerprints.value(id) == fingerprint)
            continue;
        m_bindingFingerprints.insert(id, fingerprint);
        changed = true;
    }
    if (changed)
        m_foldersDirty = true;
}

void Backend::afterFolderChange() {
    rebuildView();
    emit bindingsChanged();
}

QString Backend::addFolder(const QString &name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        setEditError(QStringLiteral("needs-folder-name"));
        return {};
    }
    if (folderNameTaken(trimmed, {})) {
        setEditError(QStringLiteral("folder-exists"));
        return {};
    }
    QString id;
    do {
        id = QStringLiteral("f%1").arg(m_nextFolder++);
    } while (folderIndex(id) >= 0);
    QList<Folder> folders = m_folders;
    folders.append({id, trimmed});
    if (!writeFoldersFile(folders, m_bindingFolders, m_bindingFingerprints))
        return {};
    m_folders = folders;
    m_foldersDirty = false;
    clearEditError();
    setFolderError({});
    afterFolderChange();
    return id;
}

bool Backend::renameFolder(const QString &id, const QString &name) {
    if (id == QStringLiteral("default"))
        return false;
    const int index = folderIndex(id);
    if (index < 0)
        return false;
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        setEditError(QStringLiteral("needs-folder-name"));
        return false;
    }
    if (folderNameTaken(trimmed, id)) {
        setEditError(QStringLiteral("folder-exists"));
        return false;
    }
    if (m_folders.at(index).name == trimmed) {
        clearEditError();
        return true;
    }
    QList<Folder> folders = m_folders;
    folders[index].name = trimmed;
    if (!writeFoldersFile(folders, m_bindingFolders, m_bindingFingerprints))
        return false;
    m_folders = folders;
    m_foldersDirty = false;
    clearEditError();
    setFolderError({});
    afterFolderChange();
    return true;
}

bool Backend::removeFolder(const QString &id) {
    if (id == QStringLiteral("default"))
        return false;
    const int index = folderIndex(id);
    if (index < 0)
        return false;
    QList<Folder> folders = m_folders;
    folders.removeAt(index);
    QHash<QString, QString> assignments = m_bindingFolders;
    QHash<QString, QString> fingerprints = m_bindingFingerprints;
    for (auto it = assignments.begin(); it != assignments.end();) {
        if (it.value() == id) {
            fingerprints.remove(it.key());
            it = assignments.erase(it);
        } else {
            ++it;
        }
    }
    if (!writeFoldersFile(folders, assignments, fingerprints))
        return false;
    m_folders = folders;
    m_bindingFolders = assignments;
    m_bindingFingerprints = fingerprints;
    m_foldersDirty = false;
    clearEditError();
    setFolderError({});
    afterFolderChange();
    return true;
}

bool Backend::setBindingFolder(const QString &bindingId, const QString &folderId) {
    if (bindingId.isEmpty() || (targetIndex(bindingId) < 0 && !baseBinding(bindingId)))
        return false;
    const QString normalizedFolder = folderId.isEmpty() ? QStringLiteral("default") : folderId;
    if (folderIndex(normalizedFolder) < 0 && normalizedFolder != QStringLiteral("default"))
        return false;
    if (bindingFolder(bindingId) == normalizedFolder)
        return true;
    if (folderId.isEmpty() || folderId == QStringLiteral("default")) {
        if (!m_bindingFolders.contains(bindingId))
            return true;
        QHash<QString, QString> assignments = m_bindingFolders;
        QHash<QString, QString> fingerprints = m_bindingFingerprints;
        assignments.remove(bindingId);
        fingerprints.remove(bindingId);
        if (!writeFoldersFile(m_folders, assignments, fingerprints))
            return false;
        m_bindingFolders = assignments;
        m_bindingFingerprints = fingerprints;
        m_foldersDirty = false;
        setFolderError({});
        afterFolderChange();
        return true;
    }
    QHash<QString, QString> assignments = m_bindingFolders;
    QHash<QString, QString> fingerprints = m_bindingFingerprints;
    assignments.insert(bindingId, folderId);
    fingerprints.insert(bindingId, currentIdentityFingerprint(bindingId));
    if (!writeFoldersFile(m_folders, assignments, fingerprints))
        return false;
    m_bindingFolders = assignments;
    m_bindingFingerprints = fingerprints;
    m_foldersDirty = false;
    setFolderError({});
    afterFolderChange();
    return true;
}

QString Backend::uniqueFolderName(const QString &name) const {
    if (!folderNameTaken(name, {}))
        return name;
    for (int number = 2;; ++number) {
        const QString candidate = QStringLiteral("%1 (%2)").arg(name).arg(number);
        if (!folderNameTaken(candidate, {}))
            return candidate;
    }
}

QString Backend::suggestedFolderFile(const QString &folderId) const {
    if (folderId == QStringLiteral("all")
        || (folderId != QStringLiteral("default") && folderIndex(folderId) < 0))
        return {};
    QString name = folderNameForId(folderId);
    static const QRegularExpression unsafe(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    name.replace(unsafe, QStringLiteral("-"));
    name = name.trimmed();
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
        name.chop(1);
    if (name.isEmpty())
        name = QStringLiteral("folder");
    QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (directory.isEmpty() || !QFileInfo(directory).isDir())
        directory = QDir::homePath();
    return QUrl::fromLocalFile(QDir(directory).filePath(name + QStringLiteral(".json"))).toString();
}

bool Backend::exportFolder(const QString &folderId, const QUrl &file) {
    if (folderId == QStringLiteral("all")
        || (folderId != QStringLiteral("default") && folderIndex(folderId) < 0)) {
        setFolderError(tr("That folder no longer exists."));
        return false;
    }
    if (!file.isLocalFile() || file.toLocalFile().isEmpty()) {
        setFolderError(tr("Choose a local file."));
        return false;
    }

    auto field = [](bool base, const char *name) {
        const QString suffix = QString::fromLatin1(name);
        if (!base)
            return suffix;
        return QStringLiteral("base") + suffix.left(1).toUpper() + suffix.mid(1);
    };
    auto addBinding = [&](QJsonObject *object, const Binding &binding, bool base) {
        object->insert(field(base, "keys"), canonicalKeys(binding.keys));
        object->insert(field(base, "description"), binding.description);
        object->insert(field(base, "actionKind"), binding.actionKind);
        object->insert(field(base, "action"), binding.actionKind == QStringLiteral("opaque") ? QString()
                                                                                             : binding.action);
        object->insert(field(base, "options"), QJsonObject::fromVariantMap(binding.options));
    };

    QJsonArray bindings;
    QSet<QString> activeIds;
    for (const Binding &binding : m_target) {
        activeIds.insert(binding.id);
        if (bindingFolder(binding.id) != folderId)
            continue;
        QJsonObject object;
        addBinding(&object, binding, false);
        object.insert(QStringLiteral("removed"), false);
        if (const Binding *base = baseBinding(binding.id)) {
            addBinding(&object, *base, true);
        }
        bindings.append(object);
    }
    for (const Binding &base : m_base) {
        if (activeIds.contains(base.id) || bindingFolder(base.id) != folderId)
            continue;
        QJsonObject object;
        addBinding(&object, base, false);
        object.insert(QStringLiteral("removed"), true);
        addBinding(&object, base, true);
        bindings.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("chords-folder"));
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("name"), folderNameForId(folderId));
    root.insert(QStringLiteral("bindings"), bindings);
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);

    const QString path = file.toLocalFile();
    QSaveFile output(path);
    output.setDirectWriteFallback(false);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !output.open(QIODevice::WriteOnly)
        || output.write(data) != data.size() || !output.commit()) {
        setFolderError(tr("Could not save folder: %1")
                           .arg(output.errorString().isEmpty() ? path : output.errorString()));
        return false;
    }
    setFolderError({});
    return true;
}

bool Backend::readFolderFile(const QString &path, QString *name, QList<FolderFileBinding> *entries,
                             QString *error) const {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = tr("Could not open folder: %1").arg(file.errorString());
        return false;
    }
    constexpr qint64 maxSize = 4 * 1024 * 1024;
    const QByteArray data = file.read(maxSize + 1);
    if (data.size() > maxSize) {
        *error = tr("The folder file is damaged.");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        *error = tr("The folder file is damaged.");
        return false;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QStringLiteral("chords-folder")) {
        *error = tr("That is not a Chords folder file.");
        return false;
    }
    const QJsonValue versionValue = root.value(QStringLiteral("version"));
    if (!versionValue.isDouble()) {
        *error = tr("The folder file is damaged.");
        return false;
    }
    const int version = versionValue.toInt(-1);
    if (version > 1) {
        *error = tr("The folder file was made by a newer version of Chords.");
        return false;
    }
    if (version != 1) {
        *error = tr("The folder file is damaged.");
        return false;
    }
    *name = root.value(QStringLiteral("name")).toString().trimmed();
    if (name->isEmpty()) {
        *error = tr("The folder file has no name.");
        return false;
    }
    const QJsonValue listValue = root.value(QStringLiteral("bindings"));
    if (!listValue.isArray()) {
        *error = tr("The folder file is damaged.");
        return false;
    }
    const QJsonArray list = listValue.toArray();
    if (list.size() > 10000) {
        *error = tr("The folder file is damaged.");
        return false;
    }

    auto readString = [](const QJsonObject &object, const QString &field, bool optional, QString *value) {
        const QJsonValue raw = object.value(field);
        if (raw.isUndefined()) {
            if (optional) {
                value->clear();
                return true;
            }
            return false;
        }
        if (!raw.isString())
            return false;
        *value = raw.toString();
        return true;
    };
    auto readOptions = [](const QJsonValue &raw, QVariantMap *options) {
        options->clear();
        if (raw.isUndefined())
            return true;
        if (!raw.isObject())
            return false;
        const QJsonObject object = raw.toObject();
        for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
            if (it.key().isEmpty())
                return false;
            const QJsonValue value = it.value();
            if (value.isBool())
                options->insert(it.key(), value.toBool());
            else if (value.isDouble())
                options->insert(it.key(), value.toDouble());
            else if (value.isString())
                options->insert(it.key(), value.toString());
            else
                return false;
        }
        return true;
    };

    entries->clear();
    for (const QJsonValue &value : list) {
        if (!value.isObject()) {
            *error = tr("The folder file contains a shortcut Chords cannot read.");
            return false;
        }
        const QJsonObject object = value.toObject();
        auto parseBinding = [&](bool base, Binding *binding) {
            const auto field = [base](const char *name) {
                const QString suffix = QString::fromLatin1(name);
                if (!base)
                    return suffix;
                return QStringLiteral("base") + suffix.left(1).toUpper() + suffix.mid(1);
            };
            QString rawKeys, rawDescription, rawKind, rawAction;
            if (!readString(object, field("keys"), false, &rawKeys)
                || !readString(object, field("description"), false, &rawDescription)
                || !readString(object, field("actionKind"), false, &rawKind)
                || !readString(object, field("action"), true, &rawAction))
                return false;
            if (!readOptions(object.value(field("options")), &binding->options))
                return false;
            QString canonical;
            if (!parseChord(rawKeys, &canonical, nullptr) || !validateKeys(canonical).isEmpty())
                return false;
            const QString description = rawDescription.trimmed();
            if (description.isEmpty())
                return false;
            const QString action = rawAction.trimmed();
            if (rawKind == QStringLiteral("exec") || rawKind == QStringLiteral("lua")) {
                if (action.isEmpty())
                    return false;
                if (rawKind == QStringLiteral("lua")
                    && (action.contains(QLatin1Char('\n')) || action.contains(QLatin1Char('\r'))))
                    return false;
            } else if (rawKind == QStringLiteral("opaque")) {
                if (!action.isEmpty())
                    return false;
            } else {
                return false;
            }
            binding->keys = canonical;
            binding->description = description;
            binding->actionKind = rawKind;
            binding->action = rawKind == QStringLiteral("opaque") ? QString() : action;
            return true;
        };

        FolderFileBinding entry;
        const QJsonValue removedValue = object.value(QStringLiteral("removed"));
        if (!removedValue.isUndefined() && !removedValue.isBool()) {
            *error = tr("The folder file contains a shortcut Chords cannot read.");
            return false;
        }
        entry.removed = removedValue.toBool(false);
        if (!parseBinding(false, &entry.binding)) {
            *error = tr("The folder file contains a shortcut Chords cannot read.");
            return false;
        }
        const bool hasBase = object.contains(QStringLiteral("baseKeys"))
                             || object.contains(QStringLiteral("baseDescription"))
                             || object.contains(QStringLiteral("baseActionKind"))
                             || object.contains(QStringLiteral("baseAction"))
                             || object.contains(QStringLiteral("baseOptions"));
        if (hasBase) {
            if (!parseBinding(true, &entry.base)) {
                *error = tr("The folder file contains a shortcut Chords cannot read.");
                return false;
            }
            entry.hasBase = true;
        }
        entries->append(entry);
    }
    return true;
}

QString Backend::importFolder(const QUrl &file) {
    if (m_scanning) {
        setFolderError(tr("Wait for Chords to finish reading your keybindings."));
        return {};
    }
    if (!file.isLocalFile() || file.toLocalFile().isEmpty()) {
        setFolderError(tr("Choose a local file."));
        return {};
    }
    const QString path = file.toLocalFile();
    QString name;
    QList<FolderFileBinding> entries;
    QString error;
    if (!readFolderFile(path, &name, &entries, &error)) {
        setFolderError(error);
        return {};
    }

    struct Plan {
        bool removed = false;
        bool skip = false;
        QString id;
        Binding binding;
        bool takesChord = false;
    };
    QSet<QString> claimed;
    QSet<QString> taken;
    for (const Binding &binding : m_base)
        taken.insert(binding.id);
    for (const Binding &binding : m_target)
        taken.insert(binding.id);
    int nextCustom = m_nextCustom;
    auto allocateCustom = [&]() {
        QString id;
        do {
            id = QStringLiteral("c%1").arg(nextCustom++);
        } while (taken.contains(id) || claimed.contains(id));
        taken.insert(id);
        return id;
    };
    auto baseMatch = [&](const FolderFileBinding &entry) -> const Binding * {
        if (!entry.hasBase)
            return nullptr;
        const Binding &wanted = entry.base;
        for (const Binding &local : m_base)
            if (sameBinding(local, wanted))
                return &local;
        for (const Binding &local : m_base)
            if (canonicalKeys(local.keys) == canonicalKeys(wanted.keys) && local.description == wanted.description
                && local.actionKind == wanted.actionKind && local.action == wanted.action)
                return &local;
        for (const Binding &local : m_base)
            if (canonicalKeys(local.keys) == canonicalKeys(wanted.keys) && local.description == wanted.description
                && local.actionKind == wanted.actionKind)
                return &local;
        if (!wanted.action.isEmpty()) {
            for (const Binding &local : m_base)
                if (local.description == wanted.description && local.actionKind == wanted.actionKind
                    && local.action == wanted.action)
                    return &local;
        }
        return nullptr;
    };

    QList<Plan> plans;
    QSet<QString> desiredIds;
    for (const FolderFileBinding &entry : entries) {
        Plan plan;
        plan.removed = entry.removed;
        if (entry.removed) {
            const Binding *base = baseMatch(entry);
            if (!base || claimed.contains(base->id)) {
                plan.skip = true;
            } else {
                plan.id = base->id;
                claimed.insert(plan.id);
            }
            plans.append(plan);
            continue;
        }

        QString candidate;
        const Binding *base = baseMatch(entry);
        if (base) {
            candidate = base->id;
        } else {
            for (const Binding &local : m_target) {
                if (claimed.contains(local.id) || !sameBinding(local, entry.binding))
                    continue;
                candidate = local.id;
                break;
            }
            if (candidate.isEmpty() && entry.binding.actionKind != QStringLiteral("opaque")) {
                for (const Binding &local : m_target) {
                    if (claimed.contains(local.id) || local.description != entry.binding.description
                        || local.actionKind != entry.binding.actionKind || local.action != entry.binding.action
                        || local.options != entry.binding.options)
                        continue;
                    candidate = local.id;
                    break;
                }
            }
        }
        if (candidate.isEmpty() || claimed.contains(candidate)) {
            if (entry.binding.actionKind == QStringLiteral("opaque")) {
                plan.skip = true;
                plans.append(plan);
                continue;
            }
            candidate = allocateCustom();
        }
        Binding desired = entry.binding;
        desired.id = candidate;
        if (desired.actionKind == QStringLiteral("opaque")) {
            const Binding *localBase = baseBinding(candidate);
            const bool matchesBase = localBase && localBase->actionKind == QStringLiteral("opaque")
                                     && sameBinding(*localBase, desired);
            bool matchesTarget = false;
            const int existing = targetIndex(candidate);
            if (existing >= 0 && m_target.at(existing).actionKind == QStringLiteral("opaque")
                && sameBinding(m_target.at(existing), desired))
                matchesTarget = true;
            if (!matchesBase && !matchesTarget) {
                plan.skip = true;
                plans.append(plan);
                continue;
            }
        }
        plan.id = candidate;
        plan.binding = desired;
        const int existing = targetIndex(candidate);
        if (existing < 0) {
            plan.takesChord = true;
        } else if (!sameBinding(m_target.at(existing), desired)) {
            if (canonicalKeys(m_target.at(existing).keys) != canonicalKeys(desired.keys))
                plan.takesChord = true;
        }
        claimed.insert(candidate);
        desiredIds.insert(candidate);
        plans.append(plan);
    }

    QList<Binding> working = m_target;
    for (const Plan &plan : plans) {
        if (plan.skip || plan.removed || !plan.takesChord)
            continue;
        const QString chord = canonicalKeys(plan.binding.keys);
        for (int i = working.size() - 1; i >= 0; --i) {
            if (working.at(i).id != plan.id && !desiredIds.contains(working.at(i).id)
                && canonicalKeys(working.at(i).keys) == chord)
                working.removeAt(i);
        }
    }
    for (const Plan &plan : plans) {
        if (plan.skip || plan.removed)
            continue;
        int index = -1;
        for (int i = 0; i < working.size(); ++i)
            if (working.at(i).id == plan.id) {
                index = i;
                break;
            }
        if (index >= 0)
            working[index] = plan.binding;
        else
            working.append(plan.binding);
    }
    for (const Plan &plan : plans) {
        if (plan.skip || !plan.removed || desiredIds.contains(plan.id))
            continue;
        for (int i = working.size() - 1; i >= 0; --i)
            if (working.at(i).id == plan.id)
                working.removeAt(i);
    }

    QString folderName = uniqueFolderName(name);
    int nextFolder = m_nextFolder;
    QString folderId;
    do {
        folderId = QStringLiteral("f%1").arg(nextFolder++);
    } while (folderIndex(folderId) >= 0);
    QList<Folder> folders = m_folders;
    folders.append({folderId, folderName});
    QHash<QString, QString> assignments = m_bindingFolders;
    QHash<QString, QString> fingerprints = m_bindingFingerprints;
    for (const Plan &plan : plans) {
        if (plan.skip || plan.id.isEmpty())
            continue;
        assignments.insert(plan.id, folderId);
        QString fingerprint;
        if (const Binding *base = baseBinding(plan.id)) {
            fingerprint = bindingFingerprint(*base);
        } else {
            for (const Binding &binding : working)
                if (binding.id == plan.id) {
                    fingerprint = bindingFingerprint(binding);
                    break;
                }
        }
        if (fingerprint.isEmpty())
            fingerprints.remove(plan.id);
        else
            fingerprints.insert(plan.id, fingerprint);
    }
    if (!writeFoldersFile(folders, assignments, fingerprints))
        return {};

    const bool targetChanged = !sameSet(working, m_target);
    m_folders = folders;
    m_nextFolder = nextFolder;
    m_bindingFolders = assignments;
    m_bindingFingerprints = fingerprints;
    m_foldersDirty = false;
    if (targetChanged) {
        pushUndo();
        m_target = working;
        m_nextCustom = nextCustom;
    }
    clearEditError();
    setFolderError({});
    afterEdit();
    return folderId;
}

QString Backend::validateKeys(const QString &keys) const {
    QString canonical, error;
    if (!parseChord(keys, &canonical, &error))
        return error;
    const QStringList parts = canonical.split(QStringLiteral(" + "));
    const bool hasModifier = parts.size() > 1;
    if (hasModifier)
        return {};
    const QString key = parts.first();
    static const QRegularExpression functionKey(QStringLiteral("^F([1-9]|[12][0-9]|3[0-5])$"));
    const bool safeAlone = functionKey.match(key).hasMatch() || key == QStringLiteral("PRINT") || key == QStringLiteral("PAUSE")
                           || key.startsWith(QStringLiteral("XF86")) || key.startsWith(QStringLiteral("mouse"))
                           || key.startsWith(QStringLiteral("switch:")) || key.startsWith(QStringLiteral("code:"));
    return safeAlone ? QString() : QStringLiteral("needs-modifier");
}

QString Backend::normalizeKeys(const QString &keys) const { return canonicalKeys(keys); }

// ---------------------------------------------------------------------------
// View model and actions

const Backend::Binding *Backend::baseBinding(const QString &id) const {
    const auto it = m_baseById.constFind(id);
    return it == m_baseById.constEnd() ? nullptr : &it.value();
}

int Backend::targetIndex(const QString &id) const {
    for (int i = 0; i < m_target.size(); ++i)
        if (m_target.at(i).id == id)
            return i;
    return -1;
}

bool Backend::sameBinding(const Binding &left, const Binding &right) {
    return canonicalKeys(left.keys) == canonicalKeys(right.keys) && left.description == right.description
           && left.actionKind == right.actionKind && left.action == right.action && left.options == right.options;
}

bool Backend::sameSet(const QList<Binding> &left, const QList<Binding> &right) {
    if (left.size() != right.size())
        return false;
    for (const Binding &binding : left) {
        bool found = false;
        for (const Binding &other : right) {
            if (other.id == binding.id && sameBinding(binding, other)) {
                found = true;
                break;
            }
        }
        if (!found)
            return false;
    }
    return true;
}

int Backend::priority(const QString &description) {
    static const QStringList order{
        QStringLiteral("Keybindings"),       QStringLiteral("Omarchy menu"),
        QStringLiteral("Terminal"),          QStringLiteral("Browser"),
        QStringLiteral("File manager"),      QStringLiteral("System menu"),
        QStringLiteral("Theme menu"),        QStringLiteral("Full screen"),
        QStringLiteral("Full width"),        QStringLiteral("Close window"),
        QStringLiteral("Close all windows"), QStringLiteral("Lock system"),
        QStringLiteral("Toggle window floating/tiling"),
        QStringLiteral("Toggle window split"), QStringLiteral("Pop window out (float & pin)"),
        QStringLiteral("Universal copy"),    QStringLiteral("Universal paste"),
        QStringLiteral("Universal cut"),     QStringLiteral("Clipboard manager"),
        QStringLiteral("Emojis"),            QStringLiteral("Color picker"),
        QStringLiteral("Screenshot"),        QStringLiteral("Screenrecording"),
        QStringLiteral("Tmux"),              QStringLiteral("Herdr"),
    };
    const int index = order.indexOf(description);
    return index >= 0 ? index : 1000;
}

QVariantMap Backend::viewRecord(const Binding &binding, const QString &state) const {
    QVariantMap record;
    record.insert(QStringLiteral("id"), binding.id);
    record.insert(QStringLiteral("keys"), binding.keys);
    record.insert(QStringLiteral("description"), binding.description);
    record.insert(QStringLiteral("shownDescription"), localizedDescription(binding.description));
    record.insert(QStringLiteral("actionKind"), binding.actionKind);
    record.insert(QStringLiteral("action"), binding.action);
    record.insert(QStringLiteral("options"), binding.options);
    record.insert(QStringLiteral("state"), state);
    const QString folder = bindingFolder(binding.id);
    record.insert(QStringLiteral("folder"), folder);
    record.insert(QStringLiteral("folderName"), folderNameForId(folder));
    if (const Binding *base = baseBinding(binding.id)) {
        record.insert(QStringLiteral("baseKeys"), base->keys);
        record.insert(QStringLiteral("baseDescription"), base->description);
        record.insert(QStringLiteral("baseActionKind"), base->actionKind);
    } else {
        record.insert(QStringLiteral("baseKeys"), QString());
        record.insert(QStringLiteral("baseDescription"), QString());
        record.insert(QStringLiteral("baseActionKind"), QString());
    }
    return record;
}

void Backend::rebuildView() {
    QList<QVariantMap> records;
    QSet<QString> activeIds;
    for (const Binding &binding : m_target) {
        activeIds.insert(binding.id);
        const Binding *base = baseBinding(binding.id);
        const QString state = !base ? QStringLiteral("custom")
                                    : (sameBinding(*base, binding) ? QStringLiteral("default") : QStringLiteral("modified"));
        records.append(viewRecord(binding, state));
    }
    for (const Binding &base : m_base) {
        if (!activeIds.contains(base.id))
            records.append(viewRecord(base, QStringLiteral("removed")));
    }
    std::sort(records.begin(), records.end(), [this](const QVariantMap &left, const QVariantMap &right) {
        const QString leftDesc = left.value(QStringLiteral("description")).toString();
        const QString rightDesc = right.value(QStringLiteral("description")).toString();
        const int leftRank = priority(leftDesc), rightRank = priority(rightDesc);
        if (leftRank != rightRank)
            return leftRank < rightRank;
        const QString leftShown = localizedDescription(leftDesc).toLower();
        const QString rightShown = localizedDescription(rightDesc).toLower();
        if (leftShown != rightShown)
            return leftShown < rightShown;
        const QString leftKeys = left.value(QStringLiteral("keys")).toString();
        const QString rightKeys = right.value(QStringLiteral("keys")).toString();
        if (leftKeys != rightKeys)
            return leftKeys < rightKeys;
        return left.value(QStringLiteral("id")).toString() < right.value(QStringLiteral("id")).toString();
    });
    m_view.clear();
    m_changeCount = 0;
    for (const QVariantMap &record : records) {
        m_view.append(record);
        if (record.value(QStringLiteral("state")).toString() != QStringLiteral("default"))
            ++m_changeCount;
    }
    m_baseById.clear();
    for (const Binding &binding : m_base)
        m_baseById.insert(binding.id, binding);
    emit foldersChanged();
}

QVariantList Backend::conflicts(const QString &keys, const QString &excludeId) const {
    QVariantList result;
    const QString wanted = canonicalKeys(keys);
    if (wanted.isEmpty())
        return result;
    for (const Binding &binding : m_target) {
        if (binding.id == excludeId)
            continue;
        if (canonicalKeys(binding.keys) == wanted) {
            const Binding *base = baseBinding(binding.id);
            const QString state = !base ? QStringLiteral("custom")
                                        : (sameBinding(*base, binding) ? QStringLiteral("default")
                                                                       : QStringLiteral("modified"));
            result.append(viewRecord(binding, state));
        }
    }
    return result;
}

void Backend::pushUndo() {
    m_undo.append(m_target);
    m_redo.clear();
    emit historyChanged();
    if (m_hasPrevious) {
        // Once the user edits again, undoing the last save is no longer safe.
        m_hasPrevious = false;
        emit revertChanged();
    }
}

void Backend::afterEdit() {
    refreshFolderFingerprints();
    rebuildView();
    emit bindingsChanged();
    emit dirtyChanged();
}

void Backend::clearEditError() {
    if (!m_editError.isEmpty()) {
        m_editError.clear();
        emit editErrorChanged();
    }
}

void Backend::setEditError(const QString &message) {
    if (m_editError == message)
        return;
    m_editError = message;
    emit editErrorChanged();
}

bool Backend::changeKeys(const QString &id, const QString &keys) {
    const int index = targetIndex(id);
    if (index < 0)
        return false;
    QString canonical, errorCode;
    if (!parseChord(keys, &canonical, &errorCode)) {
        setEditError(errorCode);
        return false;
    }
    const QString validation = validateKeys(canonical);
    if (!validation.isEmpty()) {
        setEditError(validation);
        return false;
    }
    const Binding &binding = m_target.at(index);
    if (binding.actionKind == QStringLiteral("opaque")) {
        setEditError(QStringLiteral("builtin-action"));
        return false;
    }
    if (canonicalKeys(binding.keys) == canonical) {
        clearEditError();
        return true;
    }
    pushUndo();
    // A chord has one action in the editor, so taking it over replaces every
    // binding that was there. The displaced defaults remain listed as removed.
    for (int i = m_target.size() - 1; i >= 0; --i)
        if (m_target.at(i).id != id && canonicalKeys(m_target.at(i).keys) == canonical)
            m_target.removeAt(i);
    const int moved = targetIndex(id);
    m_target[moved].keys = canonical;
    clearEditError();
    afterEdit();
    return true;
}

bool Backend::changeDescription(const QString &id, const QString &description) {
    const int index = targetIndex(id);
    if (index < 0)
        return false;
    const QString trimmed = description.trimmed();
    if (trimmed.isEmpty()) {
        setEditError(QStringLiteral("needs-name"));
        return false;
    }
    if (m_target.at(index).actionKind == QStringLiteral("opaque")) {
        setEditError(QStringLiteral("builtin-action"));
        return false;
    }
    if (m_target.at(index).description == trimmed) {
        clearEditError();
        return true;
    }
    pushUndo();
    m_target[index].description = trimmed;
    clearEditError();
    afterEdit();
    return true;
}

bool Backend::changeCommand(const QString &id, const QString &command) {
    const int index = targetIndex(id);
    if (index < 0)
        return false;
    const Binding &binding = m_target.at(index);
    if (binding.actionKind != QStringLiteral("exec"))
        return false;
    const QString trimmed = command.trimmed();
    if (trimmed.isEmpty()) {
        setEditError(QStringLiteral("needs-command"));
        return false;
    }
    if (binding.action == trimmed) {
        clearEditError();
        return true;
    }
    pushUndo();
    m_target[index].action = trimmed;
    clearEditError();
    afterEdit();
    return true;
}

QString Backend::addBinding(const QString &keys, const QString &description, const QString &command) {
    QString canonical, errorCode;
    if (!parseChord(keys, &canonical, &errorCode)) {
        setEditError(errorCode);
        return {};
    }
    const QString validation = validateKeys(canonical);
    if (!validation.isEmpty()) {
        setEditError(validation);
        return {};
    }
    const QString name = description.trimmed();
    if (name.isEmpty()) {
        setEditError(QStringLiteral("needs-name"));
        return {};
    }
    const QString cmd = command.trimmed();
    if (cmd.isEmpty()) {
        setEditError(QStringLiteral("needs-command"));
        return {};
    }
    pushUndo();
    for (int i = m_target.size() - 1; i >= 0; --i)
        if (canonicalKeys(m_target.at(i).keys) == canonical)
            m_target.removeAt(i);

    QSet<QString> taken;
    for (const Binding &binding : m_target)
        taken.insert(binding.id);
    for (const Binding &binding : m_base)
        taken.insert(binding.id);
    QString id;
    do {
        id = QStringLiteral("c%1").arg(m_nextCustom++);
    } while (taken.contains(id));
    Binding binding;
    binding.id = id;
    binding.keys = canonical;
    binding.description = name;
    binding.actionKind = QStringLiteral("exec");
    binding.action = cmd;
    m_target.append(binding);
    clearEditError();
    afterEdit();
    return id;
}

bool Backend::removeBinding(const QString &id) {
    const int index = targetIndex(id);
    if (index < 0)
        return false;
    pushUndo();
    m_target.removeAt(index);
    clearEditError();
    afterEdit();
    return true;
}

bool Backend::restoreBinding(const QString &id) {
    const Binding *base = baseBinding(id);
    if (!base) {
        // A custom binding has no default to return to; restoring deletes it.
        if (targetIndex(id) < 0)
            return false;
        return removeBinding(id);
    }
    const Binding original = *base;
    const QString chord = canonicalKeys(original.keys);
    const int existing = targetIndex(id);
    if (existing >= 0 && sameBinding(m_target.at(existing), original))
        return true;

    pushUndo();
    // Removing the override puts the default back on its original chord. Other
    // defaults that lived on that chord stay; anything else occupying it goes.
    for (int i = m_target.size() - 1; i >= 0; --i) {
        const Binding &binding = m_target.at(i);
        if (binding.id == id)
            continue;
        if (canonicalKeys(binding.keys) != chord)
            continue;
        const Binding *otherBase = baseBinding(binding.id);
        const bool companion = otherBase && canonicalKeys(otherBase->keys) == chord
                               && sameBinding(*otherBase, binding);
        if (!companion)
            m_target.removeAt(i);
    }
    const int now = targetIndex(id);
    if (now >= 0)
        m_target.removeAt(now);
    int insertAt = m_target.size();
    for (int i = 0; i < m_target.size(); ++i) {
        if (canonicalKeys(m_target.at(i).keys) == chord) {
            insertAt = i + 1;
            break;
        }
    }
    m_target.insert(insertAt, original);
    clearEditError();
    afterEdit();
    return true;
}

void Backend::resetAll() {
    if (sameSet(m_target, m_base))
        return;
    pushUndo();
    m_target = m_base;
    clearEditError();
    afterEdit();
}

void Backend::undo() {
    if (m_undo.isEmpty())
        return;
    m_redo.append(m_target);
    m_target = m_undo.takeLast();
    clearEditError();
    emit historyChanged();
    afterEdit();
}

void Backend::redo() {
    if (m_redo.isEmpty())
        return;
    m_undo.append(m_target);
    m_target = m_redo.takeLast();
    clearEditError();
    emit historyChanged();
    afterEdit();
}

// ---------------------------------------------------------------------------
// Scanning

void Backend::resetTransientErrors() {
    setError({});
    setScanWarning({});
}

QString Backend::bindingsFileDisplay() const {
    const QString home = QDir::homePath();
    if (m_bindingsFile.startsWith(home + QLatin1Char('/')))
        return QStringLiteral("~") + m_bindingsFile.mid(home.size());
    return m_bindingsFile;
}

void Backend::reload() {
    if (m_scanning && m_scanProcess && m_scanProcess->state() != QProcess::NotRunning) {
        // A second reload supersedes the first.
    } else if (!m_scanning) {
        m_scanning = true;
        emit scanningChanged();
    }
    startScan();
}

void Backend::startScan() {
    if (m_scanProcess) {
        m_scanProcess->disconnect(this);
        m_scanProcess->kill();
        m_scanProcess->deleteLater();
        m_scanProcess = nullptr;
    }
    const int generation = ++m_scanGeneration;
    if (m_lua.isEmpty() || m_scanScript.isEmpty()) {
        finishScan({}, tr("The Lua interpreter is needed to read your Hyprland configuration."));
        return;
    }
    if (!m_scanning) {
        m_scanning = true;
        emit scanningChanged();
    }

    QByteArray existing;
    QFile bindings(m_bindingsFile);
    if (bindings.open(QIODevice::ReadOnly))
        existing = bindings.readAll();
    const QString text = QString::fromUtf8(existing);
    int start = -1, end = -1;
    const int state = blockPairState(text, &start, &end);
    m_blockMalformed = state < 0;

    auto *process = new QProcess(this);
    m_scanProcess = process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("HOME"), m_home);
    environment.insert(QStringLiteral("OMARCHY_PATH"), m_omarchyPath);
    environment.insert(QStringLiteral("CHORDS_BLOCK_FILE"), QFileInfo(m_bindingsFile).absoluteFilePath());
    environment.insert(QStringLiteral("CHORDS_BLOCK_START"), QString::number(state == 1 ? start + 1 : 0));
    environment.insert(QStringLiteral("CHORDS_BLOCK_END"), QString::number(state == 1 ? end + 1 : 0));
    process->setProcessEnvironment(environment);
    connect(process, &QProcess::errorOccurred, this, [this, process, generation](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || generation != m_scanGeneration || process != m_scanProcess)
            return;
        m_scanProcess = nullptr;
        process->deleteLater();
        finishScan({}, tr("Could not start Lua to read your Hyprland configuration."));
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, process, generation](int, QProcess::ExitStatus) {
                if (generation != m_scanGeneration || process != m_scanProcess)
                    return;
                const QByteArray output = process->readAllStandardOutput();
                const QString errors = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
                m_scanProcess = nullptr;
                process->deleteLater();
                finishScan(output, errors);
            });
    process->start(m_lua, {QStringLiteral("-E"), QStringLiteral("-")});
    process->write(m_scanScript.toUtf8());
    process->closeWriteChannel();
}

void Backend::finishScan(const QByteArray &output, const QString &failure) {
    if (m_scanning) {
        m_scanning = false;
        emit scanningChanged();
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
    if (!document.isObject()) {
        const QString detail = failure.isEmpty() ? tr("Lua returned no binding data.") : failure;
        setError(tr("Could not read keybindings: %1").arg(detail));
        return;
    }
    applyScan(document.object(), true);
}

void Backend::applyScan(const QJsonObject &root, bool) {
    setError({});
    QList<Op> ops;
    const QJsonArray rawOps = root.value(QStringLiteral("ops")).toArray();
    ops.reserve(rawOps.size());
    for (const QJsonValue &value : rawOps) {
        const QJsonObject object = value.toObject();
        Op op;
        op.bind = object.value(QStringLiteral("op")).toString() == QStringLiteral("bind");
        op.managed = object.value(QStringLiteral("managed")).toBool();
        op.line = object.value(QStringLiteral("line")).toInt();
        op.keys = object.value(QStringLiteral("keys")).toString();
        op.description = object.value(QStringLiteral("description")).toString();
        op.actionKind = object.value(QStringLiteral("kind")).toString();
        op.action = op.actionKind == QStringLiteral("exec") ? object.value(QStringLiteral("arg")).toString()
                     : op.actionKind == QStringLiteral("lua") ? object.value(QStringLiteral("expr")).toString()
                                                              : QString();
        op.expression = object.value(QStringLiteral("expr")).toString();
        op.options = object.value(QStringLiteral("options")).toObject().toVariantMap();
        ops.append(op);
    }

    auto bindingFromOp = [](const Op &op) {
        Binding binding;
        binding.keys = op.keys;
        binding.description = op.description;
        binding.actionKind = op.actionKind.isEmpty() ? QStringLiteral("opaque") : op.actionKind;
        binding.action = op.action;
        binding.options = op.options;
        return binding;
    };

    // Baseline: everything outside Chords' block. It is what the file would do
    // if the block were deleted, and it is never rewritten.
    QList<Binding> base;
    for (const Op &op : ops) {
        if (op.managed)
            continue;
        if (op.bind) {
            base.append(bindingFromOp(op));
        } else {
            const QString key = normalizeDisplayKey(op.keys);
            for (int i = base.size() - 1; i >= 0; --i)
                if (normalizeDisplayKey(base.at(i).keys) == key)
                    base.removeAt(i);
        }
    }
    for (int i = 0; i < base.size(); ++i)
        base[i].id = QStringLiteral("b%1").arg(i);

    const QStringList lineIds = managedIdsByLine();
    QList<Binding> target = base;
    for (const Op &op : ops) {
        if (!op.managed)
            continue;
        if (!op.bind) {
            const QString key = normalizeDisplayKey(op.keys);
            for (int i = target.size() - 1; i >= 0; --i)
                if (normalizeDisplayKey(target.at(i).keys) == key)
                    target.removeAt(i);
            continue;
        }
        Binding binding = bindingFromOp(op);
        QString id = op.line > 0 && op.line - 1 < lineIds.size() ? lineIds.at(op.line - 1) : QString();
        auto idTaken = [&](const QString &candidate) {
            for (const Binding &other : target)
                if (other.id == candidate)
                    return true;
            return false;
        };
        if (id.isEmpty() || idTaken(id)) {
            // Hand-written block entries have no id comment: match a base
            // binding that is no longer active, so a moved default still is
            // that default, not a new custom binding.
            id.clear();
            for (const Binding &candidate : base) {
                if (idTaken(candidate.id))
                    continue;
                if (candidate.description == binding.description && candidate.actionKind == binding.actionKind
                    && candidate.action == binding.action && candidate.options == binding.options) {
                    id = candidate.id;
                    break;
                }
            }
        }
        if (id.isEmpty() || idTaken(id)) {
            QSet<QString> taken;
            for (const Binding &other : target)
                taken.insert(other.id);
            for (const Binding &other : base)
                taken.insert(other.id);
            do {
                id = QStringLiteral("c%1").arg(m_nextCustom++);
            } while (taken.contains(id));
        }
        binding.id = id;
        target.append(binding);
    }

    m_base = base;
    m_baseById.clear();
    for (const Binding &binding : m_base) {
        m_baseById.insert(binding.id, binding);
        if (binding.id.startsWith(QLatin1Char('c')))
            m_nextCustom = std::max(m_nextCustom, binding.id.mid(1).toInt() + 1);
    }
    for (const Binding &binding : target) {
        if (binding.id.startsWith(QLatin1Char('c')))
            m_nextCustom = std::max(m_nextCustom, binding.id.mid(1).toInt() + 1);
    }
    m_target = target;
    m_savedTarget = target;
    reconcileFolders();
    if (m_foldersDirty)
        persistFolders();
    m_undo.clear();
    m_redo.clear();
    clearEditError();
    m_blockMalformed = false;
    // startScan sets this before the process runs; a fresh scan of a file with
    // damaged markers keeps the flag true so Save can refuse to guess.
    QFile check(m_bindingsFile);
    if (check.open(QIODevice::ReadOnly)) {
        int start = -1, end = -1;
        m_blockMalformed = blockPairState(QString::fromUtf8(check.readAll()), &start, &end) < 0;
    }

    const QJsonValue scanError = root.value(QStringLiteral("error"));
    if (scanError.isString() && !scanError.toString().isEmpty())
        setScanWarning(tr("Some of your Hyprland configuration could not be read: %1").arg(scanError.toString()));
    else
        setScanWarning({});

    rebuildView();
    emit historyChanged();
    emit dirtyChanged();
    emit bindingsChanged();
}

QStringList Backend::managedIdsByLine() const {
    QStringList ids;
    QFile file(m_bindingsFile);
    if (!file.open(QIODevice::ReadOnly))
        return ids;
    const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    static const QRegularExpression idPattern(QStringLiteral("--\\s*id:([A-Za-z0-9_-]+)\\s*$"));
    for (const QString &line : lines) {
        const auto match = idPattern.match(line);
        ids << (match.hasMatch() ? match.captured(1) : QString());
    }
    return ids;
}

// ---------------------------------------------------------------------------
// Saving

QString Backend::luaString(const QString &text) { return luaQuote(text); }

QString Backend::luaOptions(const QVariantMap &options) {
    QStringList keys = options.keys();
    std::sort(keys.begin(), keys.end());
    QStringList parts;
    for (const QString &key : keys) {
        const QVariant value = options.value(key);
        const QString quoted = optionValue(value);
        if (value.typeId() == QMetaType::QString)
            parts << QStringLiteral("%1 = %2").arg(validLuaIdentifier(key) ? key : QLatin1Char('[') + luaQuote(key) + QLatin1Char(']'),
                                                    luaQuote(value.toString()));
        else if (!quoted.isEmpty())
            parts << QStringLiteral("%1 = %2").arg(validLuaIdentifier(key) ? key : QLatin1Char('[') + luaQuote(key) + QLatin1Char(']'), quoted);
    }
    return parts.isEmpty() ? QString() : QStringLiteral("{ ") + parts.join(QStringLiteral(", ")) + QStringLiteral(" }");
}

QString Backend::actionExpression(const Binding &binding) {
    if (binding.actionKind == QStringLiteral("exec"))
        return QStringLiteral("hl.dsp.exec_cmd(") + luaQuote(binding.action) + QStringLiteral(")");
    if (binding.actionKind == QStringLiteral("lua"))
        return binding.action;
    return QString();
}

QString Backend::generateBlock(QString *problem) const {
    // The block is a diff against the baseline: only chords whose final set of
    // bindings differs from what the defaults and hand-written lines provide
    // get an unbind and their full new set back.
    QHash<QString, QList<Binding>> targetByChord, baseByChord;
    QStringList targetOrder;
    for (const Binding &binding : m_target) {
        const QString chord = canonicalKeys(binding.keys);
        if (!targetByChord.contains(chord))
            targetOrder << chord;
        targetByChord[chord].append(binding);
    }
    for (const Binding &binding : m_base)
        baseByChord[canonicalKeys(binding.keys)].append(binding);

    // Every unbind comes before any bind: moving a shortcut to a chord that
    // sorts earlier must not leave its old chord in place while the new bind
    // is read, or the binding would look like a second custom shortcut.
    QMap<QString, QStringList> unbindsByChord, bindsByChord;
    QSet<QString> chords;
    for (const QString &chord : targetOrder)
        chords.insert(chord);
    for (auto it = baseByChord.constBegin(); it != baseByChord.constEnd(); ++it)
        chords.insert(it.key());

    for (const QString &chord : chords) {
        const QList<Binding> wanted = targetByChord.value(chord);
        const QList<Binding> base = baseByChord.value(chord);
        if (wanted.size() == base.size()) {
            bool same = true;
            for (const Binding &binding : wanted) {
                bool matched = false;
                for (const Binding &original : base) {
                    if (original.id == binding.id && sameBinding(original, binding)) {
                        matched = true;
                        break;
                    }
                }
                if (!matched) {
                    same = false;
                    break;
                }
            }
            if (same)
                continue;
        }
        // An opaque Lua function cannot be written back as text, so a chord
        // that still uses one cannot be rewritten without losing it.
        for (const Binding &binding : wanted) {
            if (binding.actionKind == QStringLiteral("opaque")) {
                if (problem)
                    *problem = tr("%1 is bound to an action Chords cannot write back (%2). Restore or remove it before changing other bindings on that shortcut.")
                                   .arg(chord, binding.description);
                return {};
            }
        }
        QStringList unbinds;
        for (const Binding &binding : base) {
            if (!unbinds.contains(binding.keys))
                unbinds << binding.keys;
        }
        if (unbinds.isEmpty())
            unbinds << chord;
        for (const QString &keys : unbinds)
            unbindsByChord[chord] << QStringLiteral("hl.unbind(%1)").arg(luaQuote(keys));
        for (const Binding &binding : wanted) {
            const QString expression = actionExpression(binding);
            if (expression.isEmpty())
                continue;
            const QString options = luaOptions(binding.options);
            QString call = QStringLiteral("o.bind(%1, %2, %3").arg(luaQuote(chord), luaQuote(binding.description), expression);
            if (!options.isEmpty())
                call += QStringLiteral(", ") + options;
            call += QStringLiteral(") -- id:") + binding.id;
            bindsByChord[chord] << call;
        }
    }
    if (unbindsByChord.isEmpty() && bindsByChord.isEmpty())
        return {};

    QString block;
    block += kBlockStart + QLatin1Char('\n');
    block += QStringLiteral("-- Managed by Chords: use the app to change these shortcuts. Lines outside this block are left alone.\n");
    for (auto it = unbindsByChord.constBegin(); it != unbindsByChord.constEnd(); ++it) {
        for (const QString &line : it.value())
            block += line + QLatin1Char('\n');
    }
    for (auto it = bindsByChord.constBegin(); it != bindsByChord.constEnd(); ++it) {
        for (const QString &line : it.value())
            block += line + QLatin1Char('\n');
    }
    block += kBlockEnd + QLatin1Char('\n');
    return block;
}

QByteArray Backend::renderFile(const QByteArray &existing, const QString &block, bool *ok, QString *problem) const {
    *ok = true;
    const QString text = QString::fromUtf8(existing);
    QVector<int> starts; // offset of each line's first character
    starts.append(0);
    for (int i = 0; i < text.size(); ++i)
        if (text.at(i) == QLatin1Char('\n'))
            starts.append(i + 1);
    const QStringList lines = text.split(QLatin1Char('\n'));
    int start = -1, end = -1;
    int startCount = 0, endCount = 0;
    for (int i = 0; i < lines.size(); ++i) {
        const QString trimmed = lines.at(i).trimmed();
        if (trimmed == kBlockStart) {
            ++startCount;
            if (startCount == 1)
                start = i;
        } else if (trimmed == kBlockEnd) {
            ++endCount;
            if (endCount == 1)
                end = i;
        }
    }
    auto trimNewlines = [](QString *value) {
        while (value->endsWith(QLatin1Char('\n')) || value->endsWith(QLatin1Char('\r')))
            value->chop(1);
    };
    if (startCount == 0 && endCount == 0) {
        // No managed block yet: put it at the end of the file.
        QString base = text;
        trimNewlines(&base);
        if (block.isEmpty())
            return (base.isEmpty() ? QString() : base + QLatin1Char('\n')).toUtf8();
        return ((base.isEmpty() ? QString() : base + QStringLiteral("\n\n")) + block).toUtf8();
    }
    if (startCount != 1 || endCount != 1 || start >= end) {
        *ok = false;
        *problem = tr("The Chords markers in %1 are damaged. Repair or remove the block between the markers, then try again.")
                       .arg(QFileInfo(m_bindingsFile).fileName());
        return {};
    }
    // Rewrite only the lines between the markers; everything before and after
    // them stays exactly as the user wrote it.
    const int leftEnd = starts.value(start, 0);
    const int rightStart = end + 1 < starts.size() ? starts.at(end + 1) : text.size();
    QString prefix = text.left(leftEnd);
    const QString suffix = text.mid(rightStart);
    trimNewlines(&prefix);
    QString result;
    if (block.isEmpty()) {
        if (!prefix.isEmpty())
            result = prefix + QLatin1Char('\n');
    } else {
        if (!prefix.isEmpty())
            result = prefix + QStringLiteral("\n\n");
        result += block;
    }
    result += suffix;
    return result.toUtf8();
}

void Backend::save() {
    if (m_scanning || m_saving)
        return;
    if (m_blockMalformed) {
        setSaveError(tr("The Chords markers in %1 are damaged. Repair or remove the block between the markers, then try again.")
                         .arg(QFileInfo(m_bindingsFile).fileName()));
        return;
    }
    const QString path = m_bindingsFile;
    const bool existed = QFileInfo::exists(path);
    QByteArray previous;
    if (existed) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            setSaveError(tr("Could not read %1: %2").arg(path, file.errorString()));
            return;
        }
        previous = file.readAll();
    }
    QString problem;
    const QString block = generateBlock(&problem);
    if (!problem.isEmpty()) {
        setSaveError(problem);
        return;
    }
    if (block.isEmpty()) {
        int startLine = -1, endLine = -1;
        if (blockPairState(QString::fromUtf8(previous), &startLine, &endLine) == 0) {
            // Nothing to write: leave the file byte for byte as it was.
            setSaveError({});
            m_savedTarget = m_target;
            emit dirtyChanged();
            return;
        }
    }
    bool ok = false;
    const QByteArray rendered = renderFile(previous, block, &ok, &problem);
    if (!ok) {
        setSaveError(problem);
        return;
    }
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        setSaveError(tr("Could not create the folder for %1.").arg(path));
        return;
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(rendered) != rendered.size() || !file.commit()) {
        setSaveError(tr("Could not save %1: %2").arg(path, file.errorString()));
        return;
    }

    setSaveError({});
    if (m_foldersDirty)
        persistFolders();
    m_previousContents = previous;
    m_previousExisted = existed;
    m_hasPrevious = true;
    m_savedTarget = m_target;
    emit revertChanged();
    emit dirtyChanged();
    runReload();
}

void Backend::revertLastSave() {
    if (!m_hasPrevious || m_saving)
        return;
    const QString path = m_bindingsFile;
    if (m_previousExisted) {
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly) || file.write(m_previousContents) != m_previousContents.size()
            || !file.commit()) {
            setSaveError(tr("Could not restore %1: %2").arg(path, file.errorString()));
            return;
        }
    } else {
        QFile::remove(path);
    }
    m_hasPrevious = false;
    emit revertChanged();
    setReloadError({});
    setSaveError({});
    reload();
    runReload();
}

void Backend::retryReload() {
    setReloadError({});
    runReload();
}

void Backend::clearSaveError() { setSaveError({}); }
void Backend::clearFolderError() { setFolderError({}); }

void Backend::runReload() {
    if (m_hyprctl.isEmpty())
        return;
    if (m_hyprPhase != 0) {
        m_reloadPending = true;
        return;
    }
    setReloadError({});
    m_hyprPhase = 1;
    m_hyprProcess.start(m_hyprctl, {QStringLiteral("reload")});
    m_hyprTimeout.start();
}

// ---------------------------------------------------------------------------
// Translated default descriptions

void Backend::setLanguage(const QString &language) {
    const QString wanted = language.trimmed().isEmpty() ? QStringLiteral("en") : language.trimmed();
    if (wanted == m_language && !m_catalog.isEmpty())
        return;
    m_language = wanted;
    m_catalog.clear();
    if (wanted != QStringLiteral("en")) {
        QStringList candidates{wanted};
        const int dash = wanted.indexOf(QLatin1Char('-'));
        if (dash > 0)
            candidates << wanted.left(dash);
        for (const QString &candidate : candidates) {
            QFile file(m_omarchyPath + QStringLiteral("/default/i18n/") + candidate
                       + QStringLiteral("/keybindings.json"));
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
            for (auto it = object.constBegin(); it != object.constEnd(); ++it)
                if (it.value().isString())
                    m_catalog.insert(it.key(), it.value().toString());
            if (!m_catalog.isEmpty())
                break;
        }
    }
    rebuildView();
    emit localizedChanged();
    emit bindingsChanged();
}

QString Backend::localizedDescription(const QString &description) const {
    if (m_language == QStringLiteral("en") || m_catalog.isEmpty())
        return description;
    if (m_catalog.contains(description))
        return m_catalog.value(description);
    static const QRegularExpression number(QStringLiteral("[0-9]+"));
    QRegularExpressionMatchIterator it = number.globalMatch(description);
    QStringList numbers;
    while (it.hasNext())
        numbers << it.next().captured();
    if (numbers.isEmpty())
        return description;
    QString pattern = description;
    for (int i = 0; i < numbers.size(); ++i)
        pattern.replace(numbers.at(i), QStringLiteral("%%1").arg(i + 1));
    if (!m_catalog.contains(pattern))
        return description;
    QString shown = m_catalog.value(pattern);
    for (int i = 0; i < numbers.size(); ++i)
        shown.replace(QStringLiteral("%%1").arg(i + 1), numbers.at(i));
    return shown;
}

// ---------------------------------------------------------------------------
// Property setters

void Backend::setError(const QString &message) {
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

void Backend::setScanWarning(const QString &message) {
    if (m_scanWarning == message)
        return;
    m_scanWarning = message;
    emit scanWarningChanged();
}

void Backend::setSaveError(const QString &message) {
    if (m_saveError == message)
        return;
    m_saveError = message;
    emit saveErrorChanged();
}

void Backend::setReloadError(const QString &message) {
    if (m_reloadError == message)
        return;
    m_reloadError = message;
    emit reloadErrorChanged();
}

void Backend::setFolderError(const QString &message) {
    if (m_folderError == message)
        return;
    m_folderError = message;
    emit folderErrorChanged();
}
