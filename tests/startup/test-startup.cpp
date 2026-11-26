// Qt
#include <QtTest>
#include <QTemporaryDir>
#include <QScopedPointer>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QVariantMap>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QStandardPaths>

// Application
#include "CController.h"
#include "CRepositoryModel.h"
#include "CRepository.h"
#include "CGraphModel.h"
#include "CEnums.h"

/*!
    \class tst_Startup
    Startup test: boots the real CController and loads the real main window
    (App.qml) headless, exactly like production does, then opens a repository
    cloned from the fixture. Any QML component that fails to load, any missing
    module, or any broken binding in the full view chain fails the test.
*/

static const int s_iAsyncTimeoutMs = 20000;

class tst_Startup : public QObject
{
    Q_OBJECT

public:

    tst_Startup()
        : m_sFixtureRepo(qgetenv("DIFF_FIXTURE_REPO"))
    {
    }

private slots:

    void initTestCase()
    {
        // Isolate the controller from any real configuration on disk:
        // CController persists open repositories and reloads them on
        // construction, so stale entries would break the rowCount() == 1
        // expectation below. Must run before any CController is created.
        QStandardPaths::setTestModeEnabled(true);

        QVERIFY2(not m_sFixtureRepo.isEmpty(), "DIFF_FIXTURE_REPO is not set");
        QVERIFY2(QFile::exists(m_sFixtureRepo + "/.git/HEAD"), "Fixture repository has no .git");
    }

    void startup_loadsMainWindow()
    {
        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);

        tEngine.load(QUrl(QStringLiteral("qrc:/qml/App.qml")));

        QVERIFY2(not tEngine.rootObjects().isEmpty(), "App.qml produced no root object");
        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    void startup_opensRepositoryView()
    {
        QTemporaryDir tParentDir;
        QVERIFY2(tParentDir.isValid(), "Could not create temporary folder");
        QString sClonePath = tParentDir.path() + "/repo";

        QCOMPARE(cloneFixture(sClonePath), 0);

        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        // Registers the CuteGit QML module and the Material style before any
        // QML file is parsed: creating a component first poisons the engine
        // with a "module CuteGit is not installed" import error
        prepareEngine(tController, tEngine, lWarnings);

        QQmlComponent tRepositoryView(&tEngine, QUrl(QStringLiteral("qrc:/qml/views/RepositoryView.qml")));

        // The application chrome loads without an open repository
        tEngine.load(QUrl(QStringLiteral("qrc:/qml/App.qml")));

        QVERIFY2(not tEngine.rootObjects().isEmpty(), "App.qml produced no root object");

        // The per-repository view loads with a real controller and a real repository.
        // It is instantiated directly because a Repeater inside a StackLayout does not
        // create delegates headless on Qt 6.2 (verified with a minimal QML case).
        tController.openRepository(sClonePath);

        CRepositoryModel* pModel =
            qobject_cast<CRepositoryModel*>(tController.property("openRepositoryModel").value<QObject*>());
        QVERIFY2(pModel != nullptr, "Controller has no openRepositoryModel");
        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 1, s_iAsyncTimeoutMs);

        QVERIFY2(tRepositoryView.isReady(), "RepositoryView.qml is not ready");

        QScopedPointer<QObject> pView(tRepositoryView.create());
        QVERIFY2(not pView.isNull(), "RepositoryView.qml produced no object");

        pView->setProperty("controller", QVariant::fromValue(&tController));
        pView->setProperty("repository", QVariant::fromValue(pModel->repositories().value(0)));

        QTRY_VERIFY_WITH_TIMEOUT(pView->findChild<QObject*>("repositoryStatus") != nullptr,
                                 s_iAsyncTimeoutMs);

        // Let one status poll cycle settle the asynchronous bindings
        QTest::qWait(3500);

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));

        // The file diff pane instantiates both working tree diff views directly:
        // tab panels load lazily, so the repository view alone cannot prove it
        QQmlComponent tDiffPane(&tEngine, QUrl(QStringLiteral("qrc:/qml/pages/FileDiffPane.qml")));
        QVERIFY2(tDiffPane.isReady(), "FileDiffPane.qml is not ready");

        QScopedPointer<QObject> pPane(tDiffPane.create());
        QVERIFY2(not pPane.isNull(), "FileDiffPane.qml produced no object");

        pPane->setProperty("repository", QVariant::fromValue(pModel->repositories().value(0)));

        QTRY_VERIFY_WITH_TIMEOUT(pPane->findChild<QObject*>("unstagedDiffView") != nullptr,
                                 s_iAsyncTimeoutMs);
        QVERIFY2(pPane->findChild<QObject*>("stagedDiffView") != nullptr,
                 "The staged diff view inside the file diff pane was never instantiated");
        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    void commitDetails_valuesAreSelectable()
    {
        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);

        QQmlComponent tRepositoryStub(&tEngine);
        tRepositoryStub.setData(
            "import QtQuick 2.12\n"
            "QtObject {\n"
            "    property string commitDetailsId: \"0123456789abcdef\"\n"
            "    property string commitDetailsAuthor: \"Author\"\n"
            "    property variant commitDetailsDate: new Date(2026, 0, 2)\n"
            "    property int commitDetailsAddedCount: 3\n"
            "    property int commitDetailsRemovedCount: 4\n"
            "    property string commitDetailsMessage: \"Message\"\n"
            "    property string workingTreeCommitId: \"working-tree\"\n"
            "}\n",
            QUrl(QStringLiteral("qrc:/commitDetailsRepositoryStub.qml")));
        QVERIFY2(tRepositoryStub.isReady(), qPrintable(tRepositoryStub.errorString()));
        QScopedPointer<QObject> pRepository(tRepositoryStub.create());
        QVERIFY2(not pRepository.isNull(), "Repository stub produced no object");

        QQmlComponent tPane(&tEngine, QUrl(QStringLiteral("qrc:/qml/pages/CommitDetailsPane.qml")));
        QVERIFY2(tPane.isReady(), qPrintable(tPane.errorString()));

        QVariantMap mInitialProperties;
        mInitialProperties.insert("repository", QVariant::fromValue(pRepository.data()));
        QScopedPointer<QObject> pPane(tPane.createWithInitialProperties(mInitialProperties));
        QVERIFY2(not pPane.isNull(), "CommitDetailsPane.qml produced no object");

        const QStringList lValueNames = QStringList()
            << "commitIdValue"
            << "commitAuthorValue"
            << "commitDateValue"
            << "addedLinesValue"
            << "removedLinesValue"
            << "commitMessageValue";
        for (const QString& sValueName : lValueNames)
        {
            QObject* pValue = pPane->findChild<QObject*>(sValueName);
            QVERIFY2(pValue != nullptr,
                     qPrintable(QString("Missing commit details field: %1").arg(sValueName)));
            QVERIFY2(pValue->inherits("QQuickTextEdit"),
                     qPrintable(QString("Commit details field is not a selectable text: %1").arg(sValueName)));
            QVERIFY2(pValue->property("readOnly").toBool(),
                     qPrintable(QString("Commit details field is editable: %1").arg(sValueName)));
            QVERIFY2(pValue->property("selectByMouse").toBool(),
                     qPrintable(QString("Commit details field cannot be selected: %1").arg(sValueName)));
        }

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    // With the graph shown, its head selected and the commit details tab
    // active, a commit created outside the application must become the commit
    // shown in the details pane after refresh. No new row is clicked: the
    // already selected head is the one that moved.
    void commitDetails_externalHeadCommit_refreshShowsNewDetails()
    {
        QTemporaryDir tParentDir;
        QVERIFY2(tParentDir.isValid(), "Could not create temporary folder");
        QString sRepositoryPath = tParentDir.path() + "/repo";
        QString sError;

        QVERIFY2(createFiveCommitRepository(sRepositoryPath, sError), qPrintable(sError));

        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);
        tController.openRepository(sRepositoryPath);

        CRepositoryModel* pModel = openRepositoryModel(tController);
        QVERIFY2(pModel != nullptr, "Controller has no openRepositoryModel");
        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 1, s_iAsyncTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(not isBusy(pModel), s_iAsyncTimeoutMs);

        CRepository* pRepository = pModel->repositories().value(0);
        QVERIFY2(pRepository != nullptr, "The repository was not opened");

        QQmlComponent tPane(&tEngine, QUrl(QStringLiteral("qrc:/qml/pages/CommitDetailsPane.qml")));
        QVERIFY2(tPane.isReady(), qPrintable(tPane.errorString()));

        QVariantMap mInitialProperties;
        mInitialProperties.insert("repository", QVariant::fromValue(pRepository));
        QScopedPointer<QObject> pPane(tPane.createWithInitialProperties(mInitialProperties));
        QVERIFY2(not pPane.isNull(), "CommitDetailsPane.qml produced no object");
        QVERIFY2(pPane->findChild<QObject*>("commitIdValue") != nullptr,
                 "The details pane has no commit identifier field");
        QVERIFY2(pPane->findChild<QObject*>("commitMessageValue") != nullptr,
                 "The details pane has no commit message field");

        // The graph tab reloads its log. Row zero is the working tree line,
        // never a commit: the head selected by a click is row one.
        pRepository->refreshGraph();

        QTRY_VERIFY_WITH_TIMEOUT(pRepository->graphModel()->rowCount() >= 6, s_iAsyncTimeoutMs);

        CGraphModel* pGraphModel = pRepository->graphModel();
        QStringList lCommitIds;
        QStringList lCommitAuthors;
        QStringList lCommitMessages;

        for (int iRow = 0; iRow < pGraphModel->rowCount(); ++iRow)
        {
            const QModelIndex tIndex = pGraphModel->index(iRow, 0);
            const QString sCommitId = pGraphModel->data(tIndex, CGraphModel::eCommitIdRole).toString();

            if (sCommitId.isEmpty() || sCommitId == pRepository->workingTreeCommitId())
                continue;

            lCommitIds << sCommitId;
            lCommitAuthors << pGraphModel->data(tIndex, CGraphModel::eAuthorRole).toString();
            lCommitMessages << pGraphModel->data(tIndex, CGraphModel::eMessageRole).toString();
        }

        QCOMPARE(lCommitIds.size(), 5);

        QString sOldHead = pGraphModel->data(pGraphModel->index(1, 0), CGraphModel::eCommitIdRole).toString();

        QVERIFY2(not sOldHead.isEmpty(), "The graph has no head commit");
        QVERIFY(sOldHead != pRepository->workingTreeCommitId());

        // A click on the head row selects its details, then the details tab
        // loads the values before the external commit happens
        pRepository->commitDiffPrevious(sOldHead);
        pRepository->refreshCommitDetails();

        QCOMPARE(pRepository->commitDetailsId(), sOldHead);
        QTRY_VERIFY_WITH_TIMEOUT(paneText(pPane.data(), "commitMessageValue").contains("Base commit 5 on main"),
                                 s_iAsyncTimeoutMs);

        QString sNewMessage = "External commit for details refresh test";
        QString sOutput;

        QVERIFY2(runGit(QStringList() << "commit" << "--allow-empty" << "-qm" << sNewMessage,
                        sOutput, sRepositoryPath), qPrintable(sOutput));

        QString sNewHead;

        QVERIFY2(runGit(QStringList() << "rev-parse" << "HEAD", sNewHead, sRepositoryPath), qPrintable(sNewHead));
        sNewHead = sNewHead.trimmed();
        QVERIFY2(not sNewHead.isEmpty() && sNewHead != sOldHead,
                 "The external commit did not move the head");

        // F5 marks every log domain stale. With the graph and the details tab
        // active both views reload, and no row is clicked after the refresh.
        pRepository->refresh();
        pRepository->refreshGraph();

        QTRY_VERIFY_WITH_TIMEOUT(pGraphModel->findLine(sNewHead) != nullptr, s_iAsyncTimeoutMs);

        // The details tab reloads on the same signal as the graph. Poll that
        // reload rather than waiting for an arbitrary delay.
        QTRY_VERIFY_WITH_TIMEOUT(
            ([&]() {
                pRepository->refreshCommitDetails();
                return paneText(pPane.data(), "commitIdValue") == sNewHead;
            })(),
            s_iAsyncTimeoutMs);

        QCOMPARE(pRepository->commitDetailsId(), sNewHead);
        QCOMPARE(paneText(pPane.data(), "commitMessageValue").trimmed(), sNewMessage);

        QStringList lAllCommitIds = lCommitIds;
        QStringList lAllCommitAuthors = lCommitAuthors;
        QStringList lAllCommitMessages = lCommitMessages;
        lAllCommitIds << sNewHead;
        lAllCommitAuthors << "Test User";
        lAllCommitMessages << sNewMessage;

        // Every initially loaded commit keeps its details when another commit
        // advances HEAD outside the application. The previously shown head is
        // part of that set: only a commit that is HEAD at selection time may
        // follow the new head.
        for (int iIndex = 0; iIndex < lCommitIds.size(); ++iIndex)
        {
            const QString sSelectedId = lCommitIds.at(iIndex);
            const QString sSelectedAuthor = lCommitAuthors.at(iIndex);
            const QString sSelectedMessage = lCommitMessages.at(iIndex);
            const QString sExternalMessage =
                QString("External commit %1 for details refresh test").arg(iIndex + 2);

            pRepository->commitDiffPrevious(sSelectedId);
            verifyPaneCommit(pRepository, pPane.data(), sSelectedId, sSelectedAuthor, sSelectedMessage);

            createExternalCommit(pRepository, pGraphModel, sRepositoryPath, sExternalMessage, sNewHead);

            verifyPaneCommit(pRepository, pPane.data(), sSelectedId, sSelectedAuthor, sSelectedMessage);

            lAllCommitIds << sNewHead;
            lAllCommitAuthors << "Test User";
            lAllCommitMessages << sExternalMessage;
        }

        // Every commit of the reloaded history, original and external, shows
        // its own details when selected in turn.
        for (int iIndex = 0; iIndex < lAllCommitIds.size(); ++iIndex)
        {
            pRepository->commitDiffPrevious(lAllCommitIds.at(iIndex));
            verifyPaneCommit(pRepository, pPane.data(), lAllCommitIds.at(iIndex),
                             lAllCommitAuthors.at(iIndex), lAllCommitMessages.at(iIndex));
        }

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    // Same refresh scenario as the head regression, but the selected commit is
    // the parent of HEAD: an external commit must not move the details pane.
    void commitDetails_externalHeadCommit_otherCommitSelection_refreshKeepsDetails()
    {
        QTemporaryDir tParentDir;
        QVERIFY2(tParentDir.isValid(), "Could not create temporary folder");
        QString sRepositoryPath = tParentDir.path() + "/repo";
        QString sError;

        QVERIFY2(createFiveCommitRepository(sRepositoryPath, sError), qPrintable(sError));

        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);
        tController.openRepository(sRepositoryPath);

        CRepositoryModel* pModel = openRepositoryModel(tController);
        QVERIFY2(pModel != nullptr, "Controller has no openRepositoryModel");
        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 1, s_iAsyncTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(not isBusy(pModel), s_iAsyncTimeoutMs);

        CRepository* pRepository = pModel->repositories().value(0);
        QVERIFY2(pRepository != nullptr, "The repository was not opened");

        QQmlComponent tPane(&tEngine, QUrl(QStringLiteral("qrc:/qml/pages/CommitDetailsPane.qml")));
        QVERIFY2(tPane.isReady(), qPrintable(tPane.errorString()));

        QVariantMap mInitialProperties;
        mInitialProperties.insert("repository", QVariant::fromValue(pRepository));
        QScopedPointer<QObject> pPane(tPane.createWithInitialProperties(mInitialProperties));
        QVERIFY2(not pPane.isNull(), "CommitDetailsPane.qml produced no object");

        pRepository->refreshGraph();

        QTRY_VERIFY_WITH_TIMEOUT(pRepository->graphModel()->rowCount() >= 6, s_iAsyncTimeoutMs);

        CGraphModel* pGraphModel = pRepository->graphModel();
        const QModelIndex tParentIndex = pGraphModel->index(2, 0);
        const QString sSelectedId = pGraphModel->data(tParentIndex, CGraphModel::eCommitIdRole).toString();
        const QString sSelectedAuthor = pGraphModel->data(tParentIndex, CGraphModel::eAuthorRole).toString();
        const QString sSelectedMessage = pGraphModel->data(tParentIndex, CGraphModel::eMessageRole).toString();
        const QString sHeadId = pGraphModel->data(pGraphModel->index(1, 0), CGraphModel::eCommitIdRole).toString();

        QVERIFY2(not sSelectedId.isEmpty(), "The graph has no parent commit");
        QVERIFY(sSelectedId != pRepository->workingTreeCommitId());
        QVERIFY(sSelectedId != sHeadId);

        // A click on the parent row selects its details before the external commit
        pRepository->commitDiffPrevious(sSelectedId);
        verifyPaneCommit(pRepository, pPane.data(), sSelectedId, sSelectedAuthor, sSelectedMessage);

        QString sNewHead;

        createExternalCommit(pRepository, pGraphModel, sRepositoryPath,
                             "External commit for other commit selection test", sNewHead);

        QVERIFY(sNewHead != sSelectedId);

        // No row is clicked after the refresh: the parent stays shown
        verifyPaneCommit(pRepository, pPane.data(), sSelectedId, sSelectedAuthor, sSelectedMessage);

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    void startup_closingLastRepositoryTab_leavesEmptyWorkArea()
    {
        QTemporaryDir tParentDir;
        QVERIFY2(tParentDir.isValid(), "Could not create temporary folder");
        QString sClonePath = tParentDir.path() + "/repo";

        QCOMPARE(cloneFixture(sClonePath), 0);

        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);
        tEngine.load(QUrl(QStringLiteral("qrc:/qml/App.qml")));

        QVERIFY2(not tEngine.rootObjects().isEmpty(), "App.qml produced no root object");

        QObject* pRoot = tEngine.rootObjects().first();

        tController.openRepository(sClonePath);

        CRepositoryModel* pModel = openRepositoryModel(tController);
        QVERIFY2(pModel != nullptr, "Controller has no openRepositoryModel");
        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 1, s_iAsyncTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(tController.currentRepository() != nullptr, s_iAsyncTimeoutMs);
        QCOMPARE(tController.currentRepositoryIndex(), 0);

        // The close button calls this controller slot with the tab index.
        // Repeater delegates are not instantiated in the headless Qt 6.2
        // engine, so the slot is invoked directly.
        tController.removeRepository(0);

        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 0, s_iAsyncTimeoutMs);
        QVERIFY2(tController.currentRepository() == nullptr,
                 "Closing the last tab left a dangling current repository");
        QCOMPARE(tController.currentRepositoryIndex(), -1);

        QObject* pTabBar = pRoot->findChild<QObject*>("mainTabBar");
        QVERIFY2(pTabBar != nullptr, "The main tab bar disappeared");
        QTRY_VERIFY_WITH_TIMEOUT(pTabBar->property("currentIndex").toInt() == -1,
                                 s_iAsyncTimeoutMs);

        QObject* pEmptyLabel = pRoot->findChild<QObject*>("emptyRepositoryLabel");
        QVERIFY2(pEmptyLabel != nullptr, "The empty repository label disappeared");
        QTRY_VERIFY_WITH_TIMEOUT(pEmptyLabel->property("visible").toBool(), s_iAsyncTimeoutMs);

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    void startup_closingSelectedRepositoryTab_selectsRemainingTab()
    {
        QTemporaryDir tParentDir;
        QVERIFY2(tParentDir.isValid(), "Could not create temporary folder");
        QString sPathA = tParentDir.path() + "/repoA";
        QString sPathB = tParentDir.path() + "/repoB";
        QVERIFY2(initGitRepo(sPathA), "Could not init repoA");
        QVERIFY2(initGitRepo(sPathB), "Could not init repoB");

        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);
        tEngine.load(QUrl(QStringLiteral("qrc:/qml/App.qml")));

        QVERIFY2(not tEngine.rootObjects().isEmpty(), "App.qml produced no root object");

        QObject* pRoot = tEngine.rootObjects().first();

        tController.openRepository(sPathA);
        tController.openRepository(sPathB);

        CRepositoryModel* pModel = openRepositoryModel(tController);
        QVERIFY2(pModel != nullptr, "Controller has no openRepositoryModel");
        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 2, s_iAsyncTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(tController.currentRepositoryIndex() == 1, s_iAsyncTimeoutMs);
        QVERIFY2(tController.currentRepository() != nullptr, "No repository is selected");

        QObject* pTabBar = pRoot->findChild<QObject*>("mainTabBar");
        QObject* pSwipeView = pRoot->findChild<QObject*>("mainSwipeView");
        QVERIFY2(pTabBar != nullptr, "The main tab bar disappeared");
        QVERIFY2(pSwipeView != nullptr, "The main swipe view disappeared");
        QTRY_VERIFY_WITH_TIMEOUT(pTabBar->property("currentIndex").toInt() == 1,
                                 s_iAsyncTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(pSwipeView->property("currentIndex").toInt() == 1,
                                 s_iAsyncTimeoutMs);

        // The close button calls this controller slot with the tab index.
        tController.removeRepository(1);

        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 1, s_iAsyncTimeoutMs);
        QVERIFY2(tController.currentRepository() != nullptr,
                 "Closing the selected tab left no repository selected");
        QCOMPARE(tController.currentRepositoryIndex(), 0);
        QVERIFY2(tController.currentRepository()->repositoryPath().endsWith("repoA"),
                 qPrintable(tController.currentRepository()->repositoryPath()));
        QTRY_VERIFY_WITH_TIMEOUT(pTabBar->property("currentIndex").toInt() == 0,
                                 s_iAsyncTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(pSwipeView->property("currentIndex").toInt() == 0,
                                 s_iAsyncTimeoutMs);

        QObject* pEmptyLabel = pRoot->findChild<QObject*>("emptyRepositoryLabel");
        QVERIFY2(pEmptyLabel != nullptr, "The empty repository label disappeared");
        QVERIFY2(not pEmptyLabel->property("visible").toBool(),
                 "The work area is empty while a repository remains open");

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    void settingsPopup_resolvesLanguageIndex()
    {
        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);

        // A visual parent: a standalone popup has no parent, while
        // SettingsPopup.width binds to parent.width like in App.qml
        QQmlComponent tHost(&tEngine);
        tHost.setData("import QtQuick 2.12\nItem { width: 1024; height: 768 }",
                      QUrl(QStringLiteral("qrc:/host.qml")));
        QVERIFY2(tHost.isReady(), "Host item is not ready");
        QScopedPointer<QObject> pHost(tHost.create());
        QVERIFY2(not pHost.isNull(), "Host item produced no object");

        QQmlComponent tPopup(&tEngine, QUrl(QStringLiteral("qrc:/qml/popups/SettingsPopup.qml")));
        QVERIFY2(tPopup.isReady(), "SettingsPopup.qml is not ready");

        QVariantMap mInitialProperties;
        mInitialProperties.insert("parent", QVariant::fromValue(qobject_cast<QQuickItem*>(pHost.data())));
        mInitialProperties.insert("controller", QVariant::fromValue(&tController));
        QScopedPointer<QObject> pPopup(tPopup.createWithInitialProperties(mInitialProperties));
        QVERIFY2(not pPopup.isNull(), "SettingsPopup.qml produced no object");

        // Exercises the language lookup exactly like onOpened does: reaching
        // into QStringListModel.stringList from QML threw a TypeError there
        QVariant vIndex;
        QVERIFY2(QMetaObject::invokeMethod(pPopup.data(), "languageIndexForCode",
                 Q_RETURN_ARG(QVariant, vIndex), Q_ARG(QVariant, QString("fr"))),
                 "languageIndexForCode could not be invoked");
        QCOMPARE(vIndex.toInt(), 1);

        QVERIFY2(QMetaObject::invokeMethod(pPopup.data(), "languageIndexForCode",
                 Q_RETURN_ARG(QVariant, vIndex), Q_ARG(QVariant, QString("xx"))),
                 "languageIndexForCode could not be invoked");
        QCOMPARE(vIndex.toInt(), 0);

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    void dockPanel_activatesFirstVisibleTab()
    {
        // The Right panel of the Horizontal layout holds conditional tabs
        // (CommitDiff, FileDiff, ...) followed by the always visible Blame:
        // at startup the conditions are unsettled so Blame shows first, then
        // the panel must follow the layout order once Graph becomes active
        QVariantMap mPanel = rightPanelMap();
        QVERIFY2(not mPanel.isEmpty(), "Horizontal layout has no panel holding CommitDiff");

        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);

        QQmlComponent tHost(&tEngine);
        tHost.setData("import QtQuick 2.12\nItem { width: 1024; height: 768 }",
                      QUrl(QStringLiteral("qrc:/host.qml")));
        QVERIFY2(tHost.isReady(), "Host item is not ready");
        QScopedPointer<QObject> pHost(tHost.create());
        QVERIFY2(not pHost.isNull(), "Host item produced no object");

        QQmlComponent tStub(&tEngine);
        tStub.setData("import QtQuick 2.12\nItem { property var activeTabIds: []\n function refreshActiveTabs() {} }",
                      QUrl(QStringLiteral("qrc:/viewroot.qml")));
        QVERIFY2(tStub.isReady(), "View root stub is not ready");
        QScopedPointer<QObject> pStub(tStub.create());
        QVERIFY2(not pStub.isNull(), "View root stub produced no object");

        QQmlComponent tPanel(&tEngine, QUrl(QStringLiteral("qrc:/qml/components/DockPanel.qml")));
        QVERIFY2(tPanel.isReady(), "DockPanel.qml is not ready");

        QVariantMap mInitialProperties;
        mInitialProperties.insert("parent", QVariant::fromValue(qobject_cast<QQuickItem*>(pHost.data())));
        mInitialProperties.insert("panelDefinition", mPanel);
        mInitialProperties.insert("viewRoot", QVariant::fromValue(pStub.data()));
        QScopedPointer<QObject> pPanel(tPanel.createWithInitialProperties(mInitialProperties));
        QVERIFY2(not pPanel.isNull(), "DockPanel.qml produced no object");

        // Startup transient: no condition met, Blame leads the visible tabs
        QTRY_COMPARE_WITH_TIMEOUT(panelTabId(pPanel.data()), QString("Blame"), s_iAsyncTimeoutMs);

        // Graph becomes active: the first layout tab wins, not the transient one
        pStub->setProperty("activeTabIds", QVariant::fromValue(QStringList() << "Graph"));
        QTRY_COMPARE_WITH_TIMEOUT(panelTabId(pPanel.data()), QString("CommitDiff"), s_iAsyncTimeoutMs);

        // An explicit activation survives condition changes
        QVERIFY2(invokeActivate(pPanel.data(), "Blame"), "Blame could not be activated");
        QTRY_COMPARE_WITH_TIMEOUT(panelTabId(pPanel.data()), QString("Blame"), s_iAsyncTimeoutMs);
        pStub->setProperty("activeTabIds", QVariant::fromValue(QStringList() << "Files"));
        QTRY_COMPARE_WITH_TIMEOUT(panelTabId(pPanel.data()), QString("Blame"), s_iAsyncTimeoutMs);

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));
    }

    void repositoryLimit_unloadsOldestTabs()
    {
        QTemporaryDir tParentDir;
        QVERIFY2(tParentDir.isValid(), "Could not create temporary folder");

        QString sPathA = tParentDir.path() + "/repoA";
        QString sPathB = tParentDir.path() + "/repoB";
        QString sPathC = tParentDir.path() + "/repoC";
        QVERIFY2(initGitRepo(sPathA), "Could not init repoA");
        QVERIFY2(initGitRepo(sPathB), "Could not init repoB");
        QVERIFY2(initGitRepo(sPathC), "Could not init repoC");

        {
            CController tController("");
            QCOMPARE(tController.maxLoadedRepositories(), 3);

            tController.setMaxLoadedRepositories(2);
            QCOMPARE(tController.maxLoadedRepositories(), 2);

            tController.openRepository(sPathA);
            tController.openRepository(sPathB);
            tController.openRepository(sPathC);

            CRepositoryModel* pModel = openRepositoryModel(tController);
            QVERIFY2(pModel != nullptr, "Controller has no openRepositoryModel");
            QCOMPARE(pModel->rowCount(), 3);

            // Drain the scans issued by the interactive opens
            QTRY_VERIFY_WITH_TIMEOUT(!isBusy(pModel), s_iAsyncTimeoutMs);

            // Visit every tab: only the two most recent visits stay loaded
            tController.setCurrentRepositoryIndex(0);
            tController.setCurrentRepositoryIndex(1);
            tController.setCurrentRepositoryIndex(2);

            QTRY_VERIFY_WITH_TIMEOUT(!pModel->repositories().value(0)->isLoaded(), s_iAsyncTimeoutMs);
            QVERIFY(pModel->repositories().value(1)->isLoaded());
            QVERIFY(pModel->repositories().value(2)->isLoaded());

            // Revisiting the unloaded tab reloads it and unloads the oldest visit
            tController.setCurrentRepositoryIndex(0);

            QTRY_VERIFY_WITH_TIMEOUT(pModel->repositories().value(0)->isLoaded(), s_iAsyncTimeoutMs);
            QTRY_VERIFY_WITH_TIMEOUT(!pModel->repositories().value(1)->isLoaded(), s_iAsyncTimeoutMs);
            QVERIFY(pModel->repositories().value(2)->isLoaded());

            tController.saveConfiguration();

            // The limit persisted through the configuration file, unloaded
            // repositories reload lazily like at application startup
            {
                CController tReloaded("");
                QCOMPARE(tReloaded.maxLoadedRepositories(), 2);

                CRepositoryModel* pReloadedModel = openRepositoryModel(tReloaded);
                QVERIFY2(pReloadedModel != nullptr, "Reloaded controller has no openRepositoryModel");
                QCOMPARE(pReloadedModel->rowCount(), 3);

                for (CRepository* pRepository : pReloadedModel->repositories())
                    QVERIFY(!pRepository->isLoaded());
            }

            // Lowering the limit unloads down to the current repository
            tController.setMaxLoadedRepositories(1);
            QTRY_VERIFY_WITH_TIMEOUT(!pModel->repositories().value(2)->isLoaded(), s_iAsyncTimeoutMs);
            QVERIFY(pModel->repositories().value(0)->isLoaded());
            QVERIFY(!pModel->repositories().value(1)->isLoaded());

            // Cleanup for the other test functions: no open repository left behind
            tController.setMaxLoadedRepositories(3);
            tController.removeRepository(2);
            tController.removeRepository(1);
            tController.removeRepository(0);
        }

        {
            // The cleanup persisted: a fresh controller starts empty again
            CController tClean("");
            QCOMPARE(tClean.maxLoadedRepositories(), 3);
            CRepositoryModel* pCleanModel = openRepositoryModel(tClean);
            QVERIFY2(pCleanModel != nullptr, "Clean controller has no openRepositoryModel");
            QCOMPARE(pCleanModel->rowCount(), 0);
        }
    }

    void cleanupTestCase()
    {
    }

private:

    QString m_sFixtureRepo;

    void prepareEngine(CController& tController, QQmlApplicationEngine& tEngine,
                       QStringList& lWarnings)
    {
        qmlRegisterUncreatableType<CEnums>("CuteGit", 1, 0, "CEnums", "Cannot create a CEnums instance.");
        tEngine.rootContext()->setContextProperty("controller", &tController);
        QQuickStyle::setStyle("Material");

        connect(&tEngine, &QQmlEngine::warnings, this,
                [&lWarnings](const QList<QQmlError>& lErrors)
                {
                    for (const QQmlError& tError : lErrors)
                        lWarnings << tError.toString();
                });
    }

    bool hasLoadError(const QStringList& lWarnings)
    {
        for (const QString& sWarning : lWarnings)
        {
            if (sWarning.contains("Failed to load", Qt::CaseInsensitive)
                || sWarning.contains("is not installed", Qt::CaseInsensitive)
                || sWarning.contains("ReferenceError", Qt::CaseSensitive)
                || sWarning.contains("TypeError", Qt::CaseSensitive))
                return true;
        }

        return false;
    }

    QString formatWarnings(const QStringList& lWarnings)
    {
        return QString("QML warnings:\n%1").arg(lWarnings.join("\n"));
    }

    int cloneFixture(const QString& sClonePath)
    {
        QProcess tGit;
        tGit.start("git", QStringList() << "clone" << "--quiet" << m_sFixtureRepo << sClonePath);
        tGit.waitForFinished(s_iAsyncTimeoutMs);
        return tGit.exitCode();
    }

    bool initGitRepo(const QString& sPath)
    {
        QProcess tGit;
        tGit.start("git", QStringList() << "init" << "--quiet" << sPath);
        return tGit.waitForFinished(s_iAsyncTimeoutMs) && tGit.exitCode() == 0;
    }

    bool runGit(const QStringList& lArguments, QString& sOutput, const QString& sRepositoryPath)
    {
        QProcess tGit;
        QStringList lCompleteArguments;

        if (not sRepositoryPath.isEmpty())
            lCompleteArguments << "-C" << sRepositoryPath;

        lCompleteArguments << lArguments;
        tGit.start("git", lCompleteArguments);

        if (not tGit.waitForFinished(s_iAsyncTimeoutMs))
            return false;

        sOutput = QString::fromUtf8(tGit.readAllStandardOutput()).trimmed();

        if (tGit.exitCode() != 0)
            sOutput += QString::fromUtf8(tGit.readAllStandardError());

        return tGit.exitCode() == 0;
    }

    void createExternalCommit(CRepository* pRepository, CGraphModel* pGraphModel,
                              const QString& sRepositoryPath, const QString& sMessage,
                              QString& sCommitId)
    {
        QString sOutput;

        QVERIFY2(runGit(QStringList() << "commit" << "--allow-empty" << "-qm" << sMessage,
                        sOutput, sRepositoryPath), qPrintable(sOutput));
        QVERIFY2(runGit(QStringList() << "rev-parse" << "HEAD", sCommitId, sRepositoryPath),
                 qPrintable(sCommitId));

        sCommitId = sCommitId.trimmed();
        QVERIFY2(not sCommitId.isEmpty(), "The external commit did not report an identifier");

        pRepository->refresh();
        pRepository->refreshGraph();

        QTRY_VERIFY_WITH_TIMEOUT(pGraphModel->findLine(sCommitId) != nullptr, s_iAsyncTimeoutMs);
    }

    bool createFiveCommitRepository(const QString& sPath, QString& sError)
    {
        QDir().mkpath(sPath + "/source");

        QString sOutput;

        if (not runGit(QStringList() << "init" << "--quiet" << "-b" << "main", sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        if (not runGit(QStringList() << "config" << "user.name" << "Test User", sOutput, sPath)
            || not runGit(QStringList() << "config" << "user.email" << "test.user@example.com", sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        for (int iIndex = 1; iIndex <= 5; ++iIndex)
        {
            QFile tFile(sPath + "/source/module.txt");

            if (not tFile.open(QIODevice::WriteOnly | QIODevice::Append))
            {
                sError = tFile.errorString();
                return false;
            }

            QTextStream tStream(&tFile);
            tStream << "Base line " << iIndex << "\n";
            tFile.close();

            if (not runGit(QStringList() << "add" << "source/module.txt", sOutput, sPath)
                || not runGit(QStringList() << "commit" << "--quiet" << "-m"
                              << QString("Base commit %1 on main").arg(iIndex), sOutput, sPath))
            {
                sError = sOutput;
                return false;
            }
        }

        return true;
    }

    QString paneText(QObject* pPane, const QString& sObjectName)
    {
        QObject* pValue = pPane->findChild<QObject*>(sObjectName);

        return pValue != nullptr ? pValue->property("text").toString() : QString();
    }

    void verifyPaneCommit(CRepository* pRepository, QObject* pPane,
                          const QString& sExpectedId, const QString& sExpectedAuthor,
                          const QString& sExpectedMessage)
    {
        QTRY_VERIFY_WITH_TIMEOUT(
            ([&]() {
                pRepository->refreshCommitDetails();
                return paneText(pPane, "commitIdValue") == sExpectedId
                    && paneText(pPane, "commitAuthorValue").trimmed() == sExpectedAuthor.trimmed()
                    && paneText(pPane, "commitMessageValue").trimmed() == sExpectedMessage.trimmed();
            })(),
            s_iAsyncTimeoutMs);

        QCOMPARE(pRepository->commitDetailsId(), sExpectedId);
        QCOMPARE(pRepository->commitDetailsAuthor(), sExpectedAuthor);
        QCOMPARE(pRepository->commitDetailsMessage().trimmed(), sExpectedMessage.trimmed());
    }

    CRepositoryModel* openRepositoryModel(CController& tController)
    {
        return qobject_cast<CRepositoryModel*>(tController.property("openRepositoryModel").value<QObject*>());
    }

    bool isBusy(CRepositoryModel* pModel)
    {
        for (CRepository* pRepository : pModel->repositories())
        {
            if (pRepository != nullptr && pRepository->commands() != nullptr && pRepository->commands()->isBusy())
                return true;
        }

        return false;
    }

    QString panelTabId(QObject* pPanel)
    {
        return pPanel->property("currentTabId").toString();
    }

    bool invokeActivate(QObject* pPanel, const QString& sTabId)
    {
        QVariant vResult;
        if (not QMetaObject::invokeMethod(pPanel, "activateTab",
            Q_RETURN_ARG(QVariant, vResult), Q_ARG(QVariant, sTabId)))
            return false;
        return vResult.toBool();
    }

    QVariantMap rightPanelMap()
    {
        for (const SLayoutDefinition& tLayout : CLayout::defaultLayouts())
        {
            if (tLayout.sName != QString("Horizontal"))
                continue;
            QVariantList lPanels = CLayout::toVariantPanels(tLayout);
            for (const QVariant& vPanel : lPanels)
            {
                QVariantMap mPanel = vPanel.toMap();
                for (const QVariant& vTab : mPanel.value(CLayout::sKeyTabs).toList())
                {
                    if (vTab.toMap().value(CLayout::sKeyTabIdentifier).toString() == QString("CommitDiff"))
                        return mPanel;
                }
            }
        }
        return QVariantMap();
    }
};

QTEST_MAIN(tst_Startup)

#include "test-startup.moc"
