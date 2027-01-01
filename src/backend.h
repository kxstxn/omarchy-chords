#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList bindings READ bindings NOTIFY bindingsChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(bool canResetAll READ canResetAll NOTIFY bindingsChanged)
    Q_PROPERTY(bool canRevertLastSave READ canRevertLastSave NOTIFY revertChanged)
    Q_PROPERTY(int changeCount READ changeCount NOTIFY bindingsChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString scanWarning READ scanWarning NOTIFY scanWarningChanged)
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveErrorChanged)
    Q_PROPERTY(QString reloadError READ reloadError NOTIFY reloadErrorChanged)
    Q_PROPERTY(QString editError READ editError NOTIFY editErrorChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QString folderError READ folderError NOTIFY folderErrorChanged)
    Q_PROPERTY(QString bindingsFile READ bindingsFile CONSTANT)
    Q_PROPERTY(QString bindingsFileDisplay READ bindingsFileDisplay CONSTANT)

public:
    // Empty arguments pick the real ones. Tests pass a temp home, a fixture
    // Omarchy tree, the system Lua and a fake hyprctl.
    explicit Backend(const QString &home = {}, const QString &omarchyPath = {}, const QString &lua = {},
                     const QString &hyprctl = {}, QObject *parent = nullptr);
    ~Backend() override;

    QVariantList bindings() const { return m_view; }
    bool scanning() const { return m_scanning; }
    bool dirty() const { return !sameSet(m_target, m_savedTarget); }
    bool saving() const { return m_saving; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool canResetAll() const { return !sameSet(m_target, m_base); }
    bool canRevertLastSave() const { return m_hasPrevious && !m_saving; }
    int changeCount() const { return m_changeCount; }
    QString error() const { return m_error; }
    QString scanWarning() const { return m_scanWarning; }
    QString saveError() const { return m_saveError; }
    QString reloadError() const { return m_reloadError; }
    QString editError() const { return m_editError; }
    QVariantList folders() const;
    QString folderError() const { return m_folderError; }
    QString bindingsFile() const { return m_bindingsFile; }
    QString bindingsFileDisplay() const;

    Q_INVOKABLE void reload();
    Q_INVOKABLE void save();
    Q_INVOKABLE void revertLastSave();

    // Editing works on an in-memory copy until save() writes it out.
    Q_INVOKABLE bool changeKeys(const QString &id, const QString &keys);
    Q_INVOKABLE bool changeDescription(const QString &id, const QString &description);
    Q_INVOKABLE bool changeCommand(const QString &id, const QString &command);
    Q_INVOKABLE QString addBinding(const QString &keys, const QString &description, const QString &command);
    Q_INVOKABLE bool removeBinding(const QString &id);
    Q_INVOKABLE bool restoreBinding(const QString &id);
    Q_INVOKABLE void resetAll();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // Helpers for the form, so it can explain a refusal before committing it.
    Q_INVOKABLE QString validateKeys(const QString &keys) const;
    Q_INVOKABLE QString normalizeKeys(const QString &keys) const;
    Q_INVOKABLE QVariantList conflicts(const QString &keys, const QString &excludeId) const;
    Q_INVOKABLE QString localizedDescription(const QString &description) const;
    Q_INVOKABLE void clearEditError();
    Q_INVOKABLE void clearSaveError();
    Q_INVOKABLE void clearFolderError();
    Q_INVOKABLE void retryReload();

    // Collections are app-side organization; they never change bindings.lua.
    Q_INVOKABLE QString addFolder(const QString &name);
    Q_INVOKABLE bool renameFolder(const QString &id, const QString &name);
    Q_INVOKABLE bool removeFolder(const QString &id);
    Q_INVOKABLE bool setBindingFolder(const QString &bindingId, const QString &folderId);
    // Folder files let people share a folder's shortcuts with someone else.
    Q_INVOKABLE bool exportFolder(const QString &folderId, const QUrl &file);
    Q_INVOKABLE QString importFolder(const QUrl &file);
    Q_INVOKABLE QString suggestedFolderFile(const QString &folderId) const;

public slots:
    void setLanguage(const QString &language);

signals:
    void bindingsChanged();
    void scanningChanged();
    void dirtyChanged();
    void savingChanged();
    void historyChanged();
    void revertChanged();
    void errorChanged();
    void scanWarningChanged();
    void saveErrorChanged();
    void reloadErrorChanged();
    void editErrorChanged();
    void foldersChanged();
    void folderErrorChanged();
    void localizedChanged();

private:
    struct Binding {
        QString id;
        QString keys;
        QString description;
        QString actionKind; // exec, lua or opaque
        QString action;     // shell command, Lua expression, or empty for opaque
        QVariantMap options;
    };
    struct Folder {
        QString id;
        QString name;
    };
    struct FolderFileBinding {
        Binding binding;
        bool removed = false;
        bool hasBase = false;
        Binding base;
    };
    struct Op {
        bool bind = false;
        bool managed = false;
        int line = 0;
        QString keys;
        QString description;
        QString actionKind;
        QString action;
        QString expression;
        QVariantMap options;
    };

    void startScan();
    void finishScan(const QByteArray &output, const QString &failure);
    void applyScan(const QJsonObject &root, bool blockUsable);
    QStringList managedIdsByLine() const;
    void rebuildView();
    QVariantMap viewRecord(const Binding &binding, const QString &state) const;
    const Binding *baseBinding(const QString &id) const;
    int targetIndex(const QString &id) const;
    void pushUndo();
    void afterEdit();
    void setEditError(const QString &message);
    void refreshDirty();
    void saveNow(const QString &block, const QString &path);
    void runReload();
    void runRevert();
    void setError(const QString &message);
    void setScanWarning(const QString &message);
    void setSaveError(const QString &message);
    void setReloadError(const QString &message);
    void setFolderError(const QString &message);
    void loadFolders();
    bool readFolderFile(const QString &path, QString *name, QList<FolderFileBinding> *entries, QString *error) const;
    QString uniqueFolderName(const QString &name) const;
    bool writeFoldersFile(const QList<Folder> &folders, const QHash<QString, QString> &assignments,
                          const QHash<QString, QString> &fingerprints);
    void reconcileFolders();
    void refreshFolderFingerprints();
    bool persistFolders();
    QString bindingFingerprint(const Binding &binding) const;
    QString currentIdentityFingerprint(const QString &id) const;
    QString bindingFolder(const QString &id) const;
    QString folderNameForId(const QString &id) const;
    int folderIndex(const QString &id) const;
    bool folderNameTaken(const QString &name, const QString &exceptId) const;
    void afterFolderChange();
    void loadCatalog();
    QString generateBlock(QString *problem) const;
    QByteArray renderFile(const QByteArray &existing, const QString &block, bool *ok, QString *problem) const;
    void resetTransientErrors();

    static QString canonicalKeys(const QString &keys);
    static QString normalizeDisplayKey(const QString &keys);
    static bool parseChord(const QString &input, QString *canonical, QString *errorCode);
    static bool sameBinding(const Binding &left, const Binding &right);
    static bool sameSet(const QList<Binding> &left, const QList<Binding> &right);
    static QString luaString(const QString &text);
    static QString luaOptions(const QVariantMap &options);
    static QString actionExpression(const Binding &binding);
    static int priority(const QString &description);

    QString m_home;
    QString m_omarchyPath;
    QString m_lua;
    QString m_hyprctl;
    QString m_bindingsFile;
    QString m_foldersFile;
    QString m_scanScript;

    QList<Binding> m_base;
    QList<Binding> m_target;
    QList<Binding> m_savedTarget;
    QVariantList m_view;
    int m_changeCount = 0;
    QHash<QString, Binding> m_baseById;

    QList<QList<Binding>> m_undo;
    QList<QList<Binding>> m_redo;

    QList<Folder> m_folders;
    QHash<QString, QString> m_bindingFolders;
    QHash<QString, QString> m_bindingFingerprints;
    int m_nextFolder = 1;
    bool m_foldersDirty = false;

    bool m_scanning = true;
    bool m_saving = false;
    QString m_error;
    QString m_scanWarning;
    QString m_saveError;
    QString m_reloadError;
    QString m_editError;
    QString m_folderError;
    bool m_blockMalformed = false;
    int m_nextCustom = 1;

    QProcess *m_scanProcess = nullptr;
    int m_scanGeneration = 0;

    QProcess m_hyprProcess;
    QTimer m_hyprTimeout;
    int m_hyprPhase = 0; // 0 idle, 1 reload, 2 configerrors
    bool m_reloadPending = false;

    bool m_hasPrevious = false;
    bool m_previousExisted = false;
    QByteArray m_previousContents;

    QString m_language = QStringLiteral("en");
    QHash<QString, QString> m_catalog;

    friend class ChordsTests;
};
