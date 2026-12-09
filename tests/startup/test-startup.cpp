// Qt
#include <QtTest>
#include <QTemporaryDir>
#include <QScopedPointer>
#include <QFile>
#include <QVariantMap>
#include <QMap>
#include <QSet>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickStyle>
#include <QStandardPaths>

// Application
#include "CController.h"
#include "CRepositoryModel.h"
#include "CRepository.h"
#include "CGraphModel.h"
#include "CGraphLine.h"
#include "CEnums.h"

// Test module
#include "GraphTestGit.h"
#include "GraphTestHelpers.h"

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

        QVERIFY2(GraphTest::createFiveCommitRepository(sRepositoryPath, sError, s_iAsyncTimeoutMs), qPrintable(sError));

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

        QVERIFY2(GraphTest::createFiveCommitRepository(sRepositoryPath, sError, s_iAsyncTimeoutMs), qPrintable(sError));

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

    // Full-chain graph lane test on the EXACT fixture of the removed engine
    // test (1051 commits: 300 base, feature-long 150, feature-sub 50 from the
    // middle of feature-long, 225 middle on main, feature-extra 100, 225
    // final on main, merge of feature-long into main): the real repository
    // opened like the application drives the real GraphView, scrolled from
    // the first row to the last one with 3 CuteGit checkouts in the middle.
    // Every visible delegate and its drawn gutter are checked against the
    // model, the model against git, and the lanes against the reference
    // simulation, at every scroll step
    void graphView_realModel_showsCorrectLanesWhileScrolling()
    {
        QTemporaryDir tParentDir;
        QVERIFY2(tParentDir.isValid(), "Could not create temporary folder");
        QString sRepositoryPath = tParentDir.path() + "/lanes-500";
        QString sFeatureTip;
        QString sExtraTip;
        QString sSubTip;
        QString sMainTip;
        QString sError;

        QVERIFY2(GraphTest::createLanesFixtureRepository(sRepositoryPath, sFeatureTip, sExtraTip,
                                                          sSubTip, sMainTip, sError, s_iAsyncTimeoutMs),
                 qPrintable(sError));

        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);

        QQuickView tGraphWindow(&tEngine, nullptr);
        tGraphWindow.setResizeMode(QQuickView::SizeRootObjectToView);
        tGraphWindow.resize(400, 600);
        tGraphWindow.setSource(QUrl(QStringLiteral("qrc:/qml/views/GraphView.qml")));

        QObject* pView = tGraphWindow.rootObject();

        QVERIFY2(pView != nullptr, "GraphView.qml produced no object");

        tController.openRepository(sRepositoryPath);

        CRepositoryModel* pModel = openRepositoryModel(tController);
        QVERIFY2(pModel != nullptr, "Controller has no openRepositoryModel");
        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 1, s_iAsyncTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(not isBusy(pModel), s_iAsyncTimeoutMs);

        CRepository* pRepository = pModel->repositories().value(0);
        QVERIFY2(pRepository != nullptr, "The repository was not opened");

        CGraphModel* pGraphModel = pRepository->graphModel();

        pRepository->refreshGraph();

        QTRY_VERIFY_WITH_TIMEOUT(pGraphModel->rowCount() > 1, s_iAsyncTimeoutMs);

        // Binds the view only once the first page settles: the ghost row is
        // laid out a second time when its head parent resolves, and delegates
        // created before that relayout keep showing the parentless lane data.
        // Waiting for quiescence creates every delegate once with final data
        // through the production binding, without changing that binding
        QVERIFY2(GraphTest::waitGraphSettled(pGraphModel, s_iAsyncTimeoutMs), "The graph model never settles its first page");

        pView->setProperty("model", QVariant::fromValue(pRepository->graphModelProxy()));
        tGraphWindow.show();

        QString sLogOutput;

        QVERIFY2(runGit(QStringList() << "log" << "--date-order" << "--all" << "--pretty=format:%H %P",
                        sLogOutput, sRepositoryPath), qPrintable(sLogOutput));

        QStringList lGitOrder;
        QMap<QString, QStringList> hGitParents;

        GraphTest::parseGitLogOutput(sLogOutput, lGitOrder, hGitParents);

        QCOMPARE(lGitOrder.count(), 1051);

        QObject* pFirstDelegate = nullptr;

        QTRY_VERIFY_WITH_TIMEOUT(
            ([&]() {
                for (QObject* pDelegate : GraphTest::loadedGraphDelegates(pView))
                {
                    if (pDelegate->property("height").toInt() > 0)
                    {
                        pFirstDelegate = pDelegate;
                        return true;
                    }
                }

                return false;
            })(),
            s_iAsyncTimeoutMs);

        int iRowHeight = pFirstDelegate->property("height").toInt();

        QVERIFY2(iRowHeight > 0, "The graph delegate reports no height");

        QString sCheck = GraphTest::pollVerifyGraphView(pView, pGraphModel, iRowHeight,
                                                           lGitOrder, hGitParents, "initial page",
                                                           s_iAsyncTimeoutMs);

        QVERIFY2(sCheck.isEmpty(), qPrintable(sCheck));

        auto checkoutBranch = [&](const QString& sBranch, const QString& sExpectedTip) {
            QStringList lBefore;

            for (int iRow = 0; iRow < pGraphModel->rowCount(); iRow++)
                lBefore << GraphTest::modelLaneSignature(pGraphModel, iRow);

            pRepository->setCurrentBranch(sBranch);

            QTRY_COMPARE_WITH_TIMEOUT(pRepository->currentBranch(), sBranch, s_iAsyncTimeoutMs);

            QString sHeadAfterCheckout;

            QVERIFY2(runGit(QStringList() << "rev-parse" << "HEAD", sHeadAfterCheckout, sRepositoryPath),
                     qPrintable(sHeadAfterCheckout));
            QCOMPARE(sHeadAfterCheckout.trimmed(), sExpectedTip);

            QStringList lAfter;

            for (int iRow = 0; iRow < pGraphModel->rowCount(); iRow++)
                lAfter << GraphTest::modelLaneSignature(pGraphModel, iRow);

            QCOMPARE(lAfter, lBefore);
        };

        bool bCheckoutLongDone = false;
        bool bCheckoutExtraDone = false;
        bool bCheckoutMainDone = false;
        int iStep = 0;

        while (true)
        {
            sCheck = GraphTest::pollVerifyGraphView(pView, pGraphModel, iRowHeight, lGitOrder, hGitParents,
                                                    QString("scroll step %1").arg(iStep), s_iAsyncTimeoutMs);

            QVERIFY2(sCheck.isEmpty(), qPrintable(sCheck));

            if (not pGraphModel->canFetchMore(QModelIndex()))
                break;

            QVERIFY2(iStep < 40, "scrolling down stalled: too many pages");

            int iBefore = pGraphModel->rowCount();

            pView->setProperty("contentY", (pGraphModel->rowCount() - 1) * iRowHeight);

            QTRY_VERIFY_WITH_TIMEOUT(pGraphModel->rowCount() > iBefore, s_iAsyncTimeoutMs);

            iStep++;

            if (not bCheckoutLongDone && pGraphModel->rowCount() >= 151)
            {
                checkoutBranch("feature-long", sFeatureTip);
                bCheckoutLongDone = true;
            }
            else if (not bCheckoutExtraDone && pGraphModel->rowCount() >= 301)
            {
                checkoutBranch("feature-extra", sExtraTip);
                bCheckoutExtraDone = true;
            }
            else if (not bCheckoutMainDone && pGraphModel->rowCount() >= 451)
            {
                checkoutBranch("main", sMainTip);
                bCheckoutMainDone = true;
            }
        }

        QVERIFY(bCheckoutLongDone);
        QVERIFY(bCheckoutExtraDone);
        QVERIFY(bCheckoutMainDone);

        pView->setProperty("contentY", 10000000);

        sCheck = GraphTest::pollVerifyGraphView(pView, pGraphModel, iRowHeight, lGitOrder, hGitParents,
                                                "bottom page", s_iAsyncTimeoutMs);

        QVERIFY2(sCheck.isEmpty(), qPrintable(sCheck));

        QCOMPARE(pGraphModel->rowCount(), pGraphModel->potentialCount());
        QCOMPARE(pGraphModel->rowCount(), lGitOrder.count() + 1);
        QVERIFY(not pGraphModel->canFetchMore(QModelIndex()));
        QVERIFY(pGraphModel->findLine(sMainTip) != nullptr);
        QVERIFY(pGraphModel->findLine(sFeatureTip) != nullptr);
        QVERIFY(pGraphModel->findLine(sExtraTip) != nullptr);
        QVERIFY(pGraphModel->findLine(sSubTip) != nullptr);

        const CGraphLine* pMergeLine = qobject_cast<const CGraphLine*>(pGraphModel->findLine(sMainTip));

        QVERIFY(pMergeLine != nullptr);
        QCOMPARE(pMergeLine->parents().count(), 2);
        QVERIFY(pMergeLine->parents().contains(sFeatureTip));

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));

        tController.removeRepository(0);

        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 0, s_iAsyncTimeoutMs);
    }

    // Full-chain reset test on a linear 10-commit fixture: the UI slot behind
    // the Reset menu entry moves HEAD back, the ghost lane must stay straight
    void graphView_resetToMixed_rebuildsGhostLaneStraight()
    {
        QTemporaryDir tParentDir;
        QVERIFY2(tParentDir.isValid(), "Could not create temporary folder");
        QString sRepositoryPath = tParentDir.path() + "/lanes-reset";
        QString sError;

        QVERIFY2(GraphTest::createLinearFixtureRepository(sRepositoryPath, 10, sError, s_iAsyncTimeoutMs), qPrintable(sError));

        CController tController("");
        QQmlApplicationEngine tEngine;
        QStringList lWarnings;

        prepareEngine(tController, tEngine, lWarnings);

        QQuickView tGraphWindow(&tEngine, nullptr);
        tGraphWindow.setResizeMode(QQuickView::SizeRootObjectToView);
        tGraphWindow.resize(400, 600);
        tGraphWindow.setSource(QUrl(QStringLiteral("qrc:/qml/views/GraphView.qml")));

        QObject* pView = tGraphWindow.rootObject();

        QVERIFY2(pView != nullptr, "GraphView.qml produced no object");

        tController.openRepository(sRepositoryPath);

        CRepositoryModel* pModel = openRepositoryModel(tController);
        QVERIFY2(pModel != nullptr, "Controller has no openRepositoryModel");
        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 1, s_iAsyncTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(not isBusy(pModel), s_iAsyncTimeoutMs);

        CRepository* pRepository = pModel->repositories().value(0);
        QVERIFY2(pRepository != nullptr, "The repository was not opened");

        CGraphModel* pGraphModel = pRepository->graphModel();

        // Production order: the view is visible while the graph loads, so
        // delegates must follow later relayouts through the binding
        pView->setProperty("model", QVariant::fromValue(pRepository->graphModelProxy()));
        tGraphWindow.show();

        pRepository->refreshGraph();

        QTRY_VERIFY_WITH_TIMEOUT(pGraphModel->rowCount() > 1, s_iAsyncTimeoutMs);
        QVERIFY2(GraphTest::waitGraphSettled(pGraphModel, s_iAsyncTimeoutMs), "The graph model never settles its first page");

        QString sLogOutput;

        QVERIFY2(runGit(QStringList() << "log" << "--date-order" << "--all" << "--pretty=format:%H %P",
                        sLogOutput, sRepositoryPath), qPrintable(sLogOutput));

        QStringList lGitOrder;
        QMap<QString, QStringList> hGitParents;

        GraphTest::parseGitLogOutput(sLogOutput, lGitOrder, hGitParents);
        QCOMPARE(lGitOrder.count(), 10);

        QObject* pFirstDelegate = nullptr;

        QTRY_VERIFY_WITH_TIMEOUT(
            ([&]() {
                for (QObject* pDelegate : GraphTest::loadedGraphDelegates(pView))
                {
                    if (pDelegate->property("height").toInt() > 0)
                    {
                        pFirstDelegate = pDelegate;
                        return true;
                    }
                }

                return false;
            })(),
            s_iAsyncTimeoutMs);

        int iRowHeight = pFirstDelegate->property("height").toInt();

        QVERIFY2(iRowHeight > 0, "The graph delegate reports no height");

        QString sBeforeReset = GraphTest::pollVerifyGraphView(pView, pGraphModel, iRowHeight,
                                                               lGitOrder, hGitParents, "before reset",
                                                               s_iAsyncTimeoutMs);

        QVERIFY2(sBeforeReset.isEmpty(), qPrintable(sBeforeReset));

        QString sUndoneTip;
        QString sTargetTip;

        QVERIFY2(runGit(QStringList() << "rev-parse" << "HEAD", sUndoneTip, sRepositoryPath),
                 qPrintable(sUndoneTip));
        QVERIFY2(runGit(QStringList() << "rev-parse" << "HEAD~1", sTargetTip, sRepositoryPath),
                 qPrintable(sTargetTip));

        sUndoneTip = sUndoneTip.trimmed();
        sTargetTip = sTargetTip.trimmed();

        QVERIFY2(not sUndoneTip.isEmpty() && not sTargetTip.isEmpty(), "Missing branch tips");
        QVERIFY(sUndoneTip != sTargetTip);

        // The exact slot behind the Reset menu entry: a mixed reset keeps the
        // undone commit content in the working tree and moves HEAD back
        pRepository->commitReset(sTargetTip);

        QTRY_VERIFY_WITH_TIMEOUT(
            ([&]() {
                QString sHead;

                if (not runGit(QStringList() << "rev-parse" << "HEAD", sHead, sRepositoryPath))
                    return false;

                return sHead.trimmed() == sTargetTip;
            })(),
            s_iAsyncTimeoutMs);

        // Production reloads the graph when the tab is reshown (GraphTab
        // loadData): the hosted view has no tab, so the test reloads explicitly
        pRepository->refreshGraph();

        QTRY_VERIFY_WITH_TIMEOUT(pGraphModel->rowCount() == 10, s_iAsyncTimeoutMs);
        QVERIFY2(GraphTest::waitGraphSettled(pGraphModel, s_iAsyncTimeoutMs), "The graph model never settles after reset");

        QVERIFY2(runGit(QStringList() << "log" << "--date-order" << "--all" << "--pretty=format:%H %P",
                        sLogOutput, sRepositoryPath), qPrintable(sLogOutput));

        GraphTest::parseGitLogOutput(sLogOutput, lGitOrder, hGitParents);
        QCOMPARE(lGitOrder.count(), 9);
        QCOMPARE(lGitOrder.first(), sTargetTip);
        QVERIFY(not lGitOrder.contains(sUndoneTip));

        QString sAfterReset = GraphTest::pollVerifyGraphView(pView, pGraphModel, iRowHeight,
                                                             lGitOrder, hGitParents, "after reset",
                                                             s_iAsyncTimeoutMs);

        QVERIFY2(sAfterReset.isEmpty(), qPrintable(sAfterReset));

        QObject* pGhostDelegate = GraphTest::findGhostDelegate(pView);

        QVERIFY2(pGhostDelegate != nullptr, "The ghost row has no delegate after reset");
        QCOMPARE(pGhostDelegate->property("graphCommitLane").toInt(), 0);

        // The full chain above already validated the model against the git
        // oracle: this pins the expected straight ghost shape for both views
        QString sExpectedGhost = GraphTest::modelLaneSignature(pGraphModel, 0);

        QCOMPARE(GraphTest::delegateLaneSignature(pGhostDelegate), sExpectedGhost);

        QObject* pGhostGutter = GraphTest::findDelegateGutter(pGhostDelegate);

        QVERIFY2(pGhostGutter != nullptr, "The ghost row has no drawn gutter after reset");
        QCOMPARE(GraphTest::laneSignature(pGhostGutter->property("commitLane").toInt(),
                               pGhostGutter->property("verticals").toList(),
                               pGhostGutter->property("connections").toList()),
                 sExpectedGhost);

        QCOMPARE(pGraphModel->rowCount(), 10);
        QCOMPARE(pGraphModel->rowCount(), pGraphModel->potentialCount());
        QVERIFY(not pGraphModel->canFetchMore(QModelIndex()));

        QVERIFY2(not hasLoadError(lWarnings), qPrintable(formatWarnings(lWarnings)));

        tController.removeRepository(0);

        QTRY_VERIFY_WITH_TIMEOUT(pModel->rowCount() == 0, s_iAsyncTimeoutMs);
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
        return GraphTest::cloneFixture(m_sFixtureRepo, sClonePath, s_iAsyncTimeoutMs);
    }

    bool initGitRepo(const QString& sPath)
    {
        return GraphTest::initGitRepo(sPath, s_iAsyncTimeoutMs);
    }

    bool runGit(const QStringList& lArguments, QString& sOutput, const QString& sRepositoryPath)
    {
        return GraphTest::runGit(lArguments, sOutput, sRepositoryPath, s_iAsyncTimeoutMs);
    }

    bool runGitWithDate(const QStringList& lArguments, const QString& sDate,
                        QString& sOutput, const QString& sRepositoryPath)
    {
        return GraphTest::runGitWithDate(lArguments, sDate, sOutput, sRepositoryPath, s_iAsyncTimeoutMs);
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
