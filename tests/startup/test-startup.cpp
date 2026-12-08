// Qt
#include <QtTest>
#include <QTemporaryDir>
#include <QScopedPointer>
#include <QProcess>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QVariantMap>
#include <QMap>
#include <QSet>
#include <QSignalSpy>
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

        QVERIFY2(createLanesFixtureRepository(sRepositoryPath, sFeatureTip, sExtraTip,
                                             sSubTip, sMainTip, sError), qPrintable(sError));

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
        {
            QSignalSpy tRowsInserted(pGraphModel, &QAbstractItemModel::rowsInserted);
            QSignalSpy tDataChanged(pGraphModel, &QAbstractItemModel::dataChanged);
            QElapsedTimer tSettleTimer;

            tSettleTimer.start();

            int iRows = -1;
            int iData = -1;
            int iQuietWindows = 0;

            while (tSettleTimer.elapsed() < s_iAsyncTimeoutMs)
            {
                if (tRowsInserted.count() == iRows && tDataChanged.count() == iData)
                {
                    if (++iQuietWindows >= 4)
                        break;
                }
                else
                {
                    iRows = tRowsInserted.count();
                    iData = tDataChanged.count();
                    iQuietWindows = 0;
                }

                QTest::qWait(250);
            }

            QVERIFY2(iQuietWindows >= 4, "The graph model never settles its first page");
        }

        pView->setProperty("model", QVariant::fromValue(pRepository->graphModelProxy()));
        tGraphWindow.show();

        QString sLogOutput;

        QVERIFY2(runGit(QStringList() << "log" << "--date-order" << "--all" << "--pretty=format:%H %P",
                        sLogOutput, sRepositoryPath), qPrintable(sLogOutput));

        QStringList lGitOrder;
        QMap<QString, QStringList> hGitParents;

        for (const QString& sLine : sLogOutput.split("\n", Qt::SkipEmptyParts))
        {
            QStringList lTokens = sLine.split(" ", Qt::SkipEmptyParts);

            if (lTokens.isEmpty())
                continue;

            QString sCommitId = lTokens.takeFirst();

            lGitOrder << sCommitId;
            hGitParents.insert(sCommitId, lTokens);
        }

        QCOMPARE(lGitOrder.count(), 1051);

        QObject* pFirstDelegate = nullptr;

        QTRY_VERIFY_WITH_TIMEOUT(
            ([&]() {
                for (QObject* pDelegate : loadedGraphDelegates(pView))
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

        auto verifyStep = [&](const QString& sStep) {
            return verifyLoadedGraphView(pView, pGraphModel, iRowHeight,
                                         lGitOrder, hGitParents, sStep);
        };

        QString sCheck;
        QElapsedTimer tTimer;

        tTimer.start();

        do
        {
            sCheck = verifyStep("initial page");

            if (sCheck.isEmpty())
                break;

            QTest::qWait(50);
        }
        while (tTimer.elapsed() < s_iAsyncTimeoutMs);

        QVERIFY2(sCheck.isEmpty(), qPrintable(sCheck));

        auto checkoutBranch = [&](const QString& sBranch, const QString& sExpectedTip) {
            QStringList lBefore;

            for (int iRow = 0; iRow < pGraphModel->rowCount(); iRow++)
                lBefore << modelLaneSignature(pGraphModel, iRow);

            pRepository->setCurrentBranch(sBranch);

            QTRY_COMPARE_WITH_TIMEOUT(pRepository->currentBranch(), sBranch, s_iAsyncTimeoutMs);

            QString sHeadAfterCheckout;

            QVERIFY2(runGit(QStringList() << "rev-parse" << "HEAD", sHeadAfterCheckout, sRepositoryPath),
                     qPrintable(sHeadAfterCheckout));
            QCOMPARE(sHeadAfterCheckout.trimmed(), sExpectedTip);

            QStringList lAfter;

            for (int iRow = 0; iRow < pGraphModel->rowCount(); iRow++)
                lAfter << modelLaneSignature(pGraphModel, iRow);

            QCOMPARE(lAfter, lBefore);
        };

        bool bCheckoutLongDone = false;
        bool bCheckoutExtraDone = false;
        bool bCheckoutMainDone = false;
        int iStep = 0;

        auto pollStep = [&](const QString& sStep) {
            QElapsedTimer tStepTimer;

            tStepTimer.start();

            do
            {
                sCheck = verifyStep(sStep);

                if (sCheck.isEmpty())
                    break;

                QTest::qWait(50);
            }
            while (tStepTimer.elapsed() < s_iAsyncTimeoutMs);
        };

        while (true)
        {
            pollStep(QString("scroll step %1").arg(iStep));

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

        pollStep("bottom page");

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

    // Runs git with fixed author and committer dates, for deterministic history order
    bool runGitWithDate(const QStringList& lArguments, const QString& sDate,
                        QString& sOutput, const QString& sRepositoryPath)
    {
        QProcess tGit;
        QStringList lCompleteArguments;

        if (not sRepositoryPath.isEmpty())
            lCompleteArguments << "-C" << sRepositoryPath;

        lCompleteArguments << lArguments;
        tGit.start("git", lCompleteArguments);

        QProcessEnvironment tEnvironment = QProcessEnvironment::systemEnvironment();
        tEnvironment.insert("GIT_AUTHOR_DATE", sDate);
        tEnvironment.insert("GIT_COMMITTER_DATE", sDate);
        tGit.setProcessEnvironment(tEnvironment);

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

    // Builds the EXACT fixture of the removed engine lane test: 1051 commits
    // with deterministic pseudo-random dates (120 to 300 seconds apart).
    // 300 base commits on main, feature-long with 150, feature-sub with 50
    // from the middle of feature-long, 225 middle commits on main,
    // feature-extra with 100, 225 final commits on main, then a no-ff merge
    // of feature-long into main. Reports the four branch tips
    bool createLanesFixtureRepository(const QString& sPath, QString& sFeatureTip, QString& sExtraTip,
                                      QString& sSubTip, QString& sMainTip, QString& sError)
    {
        QString sOutput;

        if (not runGit(QStringList() << "init" << "--quiet" << "-b" << "main" << sPath, sOutput, QString()))
        {
            sError = sOutput;
            return false;
        }

        if (not runGit(QStringList() << "config" << "user.name" << "probe", sOutput, sPath)
            || not runGit(QStringList() << "config" << "user.email" << "probe@local", sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        const int iBaseCommits = 300;
        const int iFeatureCommits = 150;
        const int iSubCommits = 50;
        const int iMainMiddleCommits = 225;
        const int iExtraCommits = 100;
        const int iMainFinalCommits = 225;
        int iDateSeed = 1700000000;
        unsigned int uDateStepState = 987654321u;

        auto nextDate = [&]() {
            QString sDate = QString("@%1 +0100").arg(iDateSeed);
            iDateSeed += 120 + (int)((uDateStepState = uDateStepState * 1103515245u + 12345u) / 65536u % 181u);
            return sDate;
        };

        for (int iCommit = 0; iCommit < iBaseCommits; iCommit++)
        {
            if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                                   << QString("base-commit-%1").arg(iCommit),
                                   nextDate(), sOutput, sPath))
            {
                sError = sOutput;
                return false;
            }
        }

        if (not runGit(QStringList() << "branch" << "feature-long", sOutput, sPath)
            || not runGit(QStringList() << "checkout" << "--quiet" << "feature-long", sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        for (int iCommit = 0; iCommit < iFeatureCommits; iCommit++)
        {
            if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                                   << QString("feature-commit-%1").arg(iCommit),
                                   nextDate(), sOutput, sPath))
            {
                sError = sOutput;
                return false;
            }
        }

        if (not runGit(QStringList() << "rev-parse" << "HEAD", sFeatureTip, sPath))
        {
            sError = sFeatureTip;
            return false;
        }

        sFeatureTip = sFeatureTip.trimmed();

        QString sFeatureMiddle;

        if (not runGit(QStringList() << "rev-parse" << QString("feature-long~%1").arg(iFeatureCommits / 2),
                       sFeatureMiddle, sPath))
        {
            sError = sFeatureMiddle;
            return false;
        }

        if (not runGit(QStringList() << "branch" << "feature-sub" << sFeatureMiddle.trimmed(), sOutput, sPath)
            || not runGit(QStringList() << "checkout" << "--quiet" << "feature-sub", sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        for (int iCommit = 0; iCommit < iSubCommits; iCommit++)
        {
            if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                                   << QString("sub-commit-%1").arg(iCommit),
                                   nextDate(), sOutput, sPath))
            {
                sError = sOutput;
                return false;
            }
        }

        if (not runGit(QStringList() << "rev-parse" << "HEAD", sSubTip, sPath))
        {
            sError = sSubTip;
            return false;
        }

        sSubTip = sSubTip.trimmed();

        if (not runGit(QStringList() << "checkout" << "--quiet" << "main", sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        for (int iCommit = 0; iCommit < iMainMiddleCommits; iCommit++)
        {
            if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                                   << QString("main-middle-commit-%1").arg(iCommit),
                                   nextDate(), sOutput, sPath))
            {
                sError = sOutput;
                return false;
            }
        }

        if (not runGit(QStringList() << "branch" << "feature-extra", sOutput, sPath)
            || not runGit(QStringList() << "checkout" << "--quiet" << "feature-extra", sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        for (int iCommit = 0; iCommit < iExtraCommits; iCommit++)
        {
            if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                                   << QString("extra-commit-%1").arg(iCommit),
                                   nextDate(), sOutput, sPath))
            {
                sError = sOutput;
                return false;
            }
        }

        if (not runGit(QStringList() << "rev-parse" << "HEAD", sExtraTip, sPath))
        {
            sError = sExtraTip;
            return false;
        }

        sExtraTip = sExtraTip.trimmed();

        if (not runGit(QStringList() << "checkout" << "--quiet" << "main", sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        for (int iCommit = 0; iCommit < iMainFinalCommits; iCommit++)
        {
            if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                                   << QString("main-final-commit-%1").arg(iCommit),
                                   nextDate(), sOutput, sPath))
            {
                sError = sOutput;
                return false;
            }
        }

        if (not runGitWithDate(QStringList() << "merge" << "--no-ff" << "--quiet" << "-m"
                               << "merge-feature-long-into-main" << "feature-long",
                               nextDate(), sOutput, sPath))
        {
            sError = sOutput;
            return false;
        }

        if (not runGit(QStringList() << "rev-parse" << "HEAD", sMainTip, sPath))
        {
            sError = sMainTip;
            return false;
        }

        sMainTip = sMainTip.trimmed();

        if (sFeatureTip.isEmpty() || sExtraTip.isEmpty() || sSubTip.isEmpty() || sMainTip.isEmpty())
        {
            sError = "A branch tip commit identifier is missing";
            return false;
        }

        QString sCount;

        if (not runGit(QStringList() << "rev-list" << "--all" << "--count", sCount, sPath)
            || sCount.trimmed().toInt() != iBaseCommits + iFeatureCommits + iSubCommits
               + iMainMiddleCommits + iExtraCommits + iMainFinalCommits + 1)
        {
            sError = "Unexpected total commit count: " + sCount;
            return false;
        }

        QString sMainCount;

        if (not runGit(QStringList() << "rev-list" << "main" << "--count", sMainCount, sPath)
            || sMainCount.trimmed().toInt() != iBaseCommits + iMainMiddleCommits + iMainFinalCommits
               + iFeatureCommits + 1)
        {
            sError = "Unexpected main commit count: " + sMainCount;
            return false;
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

    // Lane signature of one row: lane plus sorted verticals and connections.
    // The same format is built from the model, from the delegate, from the
    // gutter and from the reference simulation, so a single string comparison
    // checks the whole chain
    static QString laneSignature(int iLane, const QVariantList& lVerticals, const QVariantList& lConnections)
    {
        QStringList lVerticalTexts;

        for (const QVariant& vVertical : lVerticals)
        {
            QVariantList lVertical = vVertical.toList();

            if (lVertical.count() != 3)
                return QString("malformed-vertical");

            lVerticalTexts << QString("%1,%2,%3").arg(lVertical[0].toInt())
                .arg(lVertical[1].toBool() ? 1 : 0).arg(lVertical[2].toBool() ? 1 : 0);
        }

        QStringList lConnectionTexts;

        for (const QVariant& vConnection : lConnections)
        {
            QVariantList lConnection = vConnection.toList();

            if (lConnection.count() != 3)
                return QString("malformed-connection");

            lConnectionTexts << QString("%1>%2").arg(lConnection[0].toInt()).arg(lConnection[1].toInt());
        }

        lVerticalTexts.sort();
        lConnectionTexts.sort();

        return QString("%1|%2|%3").arg(iLane).arg(lVerticalTexts.join(";")).arg(lConnectionTexts.join(";"));
    }

    // Lane signature of a loaded model row
    static QString modelLaneSignature(CGraphModel* pModel, int iRow)
    {
        QModelIndex tIndex = pModel->index(iRow, 0);

        return laneSignature(pModel->data(tIndex, CGraphModel::eGraphCommitLaneRole).toInt(),
                             pModel->data(tIndex, CGraphModel::eGraphVerticalsRole).toList(),
                             pModel->data(tIndex, CGraphModel::eGraphConnectionsRole).toList());
    }

    // Lane signature of an instantiated delegate, through the QML bindings
    static QString delegateLaneSignature(QObject* pDelegate)
    {
        return laneSignature(pDelegate->property("graphCommitLane").toInt(),
                             pDelegate->property("graphVerticals").toList(),
                             pDelegate->property("graphConnections").toList());
    }

    // Drawn gutter inside a delegate, found by its unique property set
    static QObject* findDelegateGutter(QObject* pDelegate)
    {
        if (pDelegate == nullptr)
            return nullptr;

        for (QObject* pChild : pDelegate->findChildren<QObject*>())
        {
            if (pChild->property("commitLane").isValid() && pChild->property("laneWidth").isValid())
                return pChild;
        }

        return nullptr;
    }

    // True when a row draws a lane segment open toward the checked side
    static bool rowCarriesLane(CGraphModel* pModel, int iRow, int iLane, bool bFromAbove)
    {
        QVariantList lVerticals = pModel->data(pModel->index(iRow, 0),
                                               CGraphModel::eGraphVerticalsRole).toList();

        for (const QVariant& vVertical : lVerticals)
        {
            QVariantList lVertical = vVertical.toList();

            if (lVertical.count() != 3 || lVertical[0].toInt() != iLane)
                continue;

            bool bOpen = bFromAbove ? not lVertical[2].toBool() : not lVertical[1].toBool();

            if (bOpen)
                return true;
        }

        return false;
    }

    // Empty when every lane of the loaded rows is continuous, else the first cut
    static QString checkGraphLanesContinuous(CGraphModel* pModel)
    {
        int iRows = pModel->rowCount();
        QSet<QString> sSeenIds;

        for (int iRow = 0; iRow < iRows; iRow++)
        {
            QString sCommitId = pModel->data(pModel->index(iRow, 0),
                                             CGraphModel::eCommitIdRole).toString();

            if (sCommitId.isEmpty())
                return QString("row %1 has no commit id").arg(iRow);

            if (sSeenIds.contains(sCommitId))
                return QString("row %1 duplicates commit %2").arg(iRow).arg(sCommitId);

            sSeenIds << sCommitId;
        }

        for (int iRow = 0; iRow < iRows; iRow++)
        {
            QModelIndex tIndex = pModel->index(iRow, 0);
            QVariantList lVerticals = pModel->data(tIndex, CGraphModel::eGraphVerticalsRole).toList();
            QVariantList lConnections = pModel->data(tIndex, CGraphModel::eGraphConnectionsRole).toList();

            for (const QVariant& vVertical : lVerticals)
            {
                QVariantList lVertical = vVertical.toList();

                if (lVertical.count() != 3)
                    return QString("row %1 has a malformed lane segment").arg(iRow);

                int iLane = lVertical[0].toInt();
                bool bTop = lVertical[1].toBool();
                bool bBottom = lVertical[2].toBool();

                if (not bBottom)
                {
                    if (iRow + 1 >= iRows)
                    {
                        if (pModel->canFetchMore(QModelIndex()))
                            continue;

                        return QString("row %1 leaves lane %2 hanging past the last row")
                            .arg(iRow).arg(iLane);
                    }

                    if (not rowCarriesLane(pModel, iRow + 1, iLane, false))
                        return QString("row %1 cuts lane %2: missing below").arg(iRow).arg(iLane);
                }

                if (not bTop && iRow > 0)
                {
                    if (not rowCarriesLane(pModel, iRow - 1, iLane, true))
                        return QString("row %1 cuts lane %2: missing above").arg(iRow).arg(iLane);
                }

                if (bBottom)
                {
                    bool bJoined = false;

                    for (const QVariant& vConnection : lConnections)
                    {
                        QVariantList lConnection = vConnection.toList();

                        if (lConnection.count() != 3)
                            continue;

                        if (lConnection[0].toInt() == iLane || lConnection[1].toInt() == iLane
                                || lConnection[2].toInt() == iLane)
                        {
                            bJoined = true;
                            break;
                        }
                    }

                    if (not bJoined)
                    {
                        const CLogLine* pLine = pModel->lineAt(iRow);
                        const CGraphLine* pGraphLine = qobject_cast<const CGraphLine*>(pLine);

                        if (pGraphLine == nullptr)
                            return QString("row %1 stops lane %2 on a non-graph line").arg(iRow).arg(iLane);

                        if (not pGraphLine->parents().isEmpty())
                            return QString("row %1 stops lane %2 mid-history").arg(iRow).arg(iLane);
                    }
                }
            }
        }

        return QString();
    }

    // Reference lane simulation from the ground truth parents in display
    // order, written from the specification, not from CGraphLayout
    static QStringList simulateLaneSignatures(const QStringList& lOrderedIds, const QMap<QString, QStringList>& hParentsById,
                                              const QStringList& lGhostParents)
    {
        QStringList lSignatures;
        QStringList lExpected;

        const int iRows = lOrderedIds.count() + 1;

        for (int iRow = 0; iRow < iRows; iRow++)
        {
            bool bIsGhost = (iRow == 0);
            QString sCommitId = bIsGhost ? CGraphModel::workingTreeCommitId() : lOrderedIds.at(iRow - 1);
            QStringList lParents = bIsGhost ? lGhostParents : hParentsById.value(sCommitId);

            int iLane = lExpected.indexOf(sCommitId);

            if (iLane == -1)
            {
                iLane = lExpected.indexOf(QString());

                if (iLane == -1)
                {
                    iLane = lExpected.count();
                    lExpected << QString();
                }
            }

            bool bTopAtDot = lExpected.value(iLane).isEmpty();

            QStringList lVerticals;
            QStringList lConnections;

            for (int iOther = 0; iOther < lExpected.count(); iOther++)
            {
                if (iOther != iLane && lExpected.at(iOther) == sCommitId && not sCommitId.isEmpty())
                {
                    lVerticals << QString("%1,0,1").arg(iOther);
                    lConnections << QString("%1>%2").arg(iOther).arg(iLane);
                    lExpected[iOther] = QString();
                }
            }

            if (not lParents.isEmpty())
                lExpected[iLane] = lParents.first();
            else
                lExpected[iLane] = QString();

            for (int iParentIndex = 1; iParentIndex < lParents.count(); iParentIndex++)
            {
                QString sParentId = lParents.at(iParentIndex);
                int iParentLane = lExpected.indexOf(sParentId);

                if (iParentLane != -1 && iParentLane != iLane)
                {
                    lConnections << QString("%1>%2").arg(iLane).arg(iParentLane);
                }
                else if (iParentLane == -1)
                {
                    int iNewLane = lExpected.indexOf(QString());

                    if (iNewLane == -1)
                    {
                        iNewLane = lExpected.count();
                        lExpected << QString();
                    }

                    lExpected[iNewLane] = sParentId;
                    lVerticals << QString("%1,1,0").arg(iNewLane);
                    lConnections << QString("%1>%2").arg(iLane).arg(iNewLane);
                }
            }

            lVerticals << QString("%1,%2,%3").arg(iLane).arg(bTopAtDot ? 1 : 0).arg(lExpected.value(iLane).isEmpty() ? 1 : 0);

            for (int iPass = 0; iPass < lExpected.count(); iPass++)
            {
                if (iPass == iLane || lExpected.at(iPass).isEmpty())
                    continue;

                QString sMarker = QString("%1,").arg(iPass);
                bool bKnown = false;

                for (const QString& sVertical : lVerticals)
                {
                    if (sVertical.startsWith(sMarker))
                    {
                        bKnown = true;
                        break;
                    }
                }

                if (not bKnown)
                    lVerticals << QString("%1,0,0").arg(iPass);
            }

            lVerticals.sort();
            lConnections.sort();
            lSignatures << QString("%1|%2|%3").arg(iLane).arg(lVerticals.join(";")).arg(lConnections.join(";"));
        }

        return lSignatures;
    }

    // Verifies the loaded model rows against git: order, parents and lanes
    static QString verifyGraphAgainstGitOracle(CGraphModel* pModel, const QStringList& lOrderedIds,
                                               const QMap<QString, QStringList>& hParentsById, const QString& sContext)
    {
        int iRows = pModel->rowCount();

        if (iRows == 0)
            return sContext + ": graph model is empty";

        int iGhostOffset = 0;

        if (pModel->data(pModel->index(0, 0), CGraphModel::eCommitIdRole).toString() == CGraphModel::workingTreeCommitId())
            iGhostOffset = 1;

        int iRealRows = iRows - iGhostOffset;

        if (iRealRows > lOrderedIds.count())
            return QString("%1: model holds %2 real rows but git only lists %3 commits").arg(sContext).arg(iRealRows).arg(lOrderedIds.count());

        for (int iRow = iGhostOffset; iRow < iRows; iRow++)
        {
            QString sCommitId = pModel->data(pModel->index(iRow, 0), CGraphModel::eCommitIdRole).toString();
            QString sExpectedId = lOrderedIds.at(iRow - iGhostOffset);

            if (sCommitId != sExpectedId)
                return QString("%1: row %2 shows %3 but git order expects %4").arg(sContext).arg(iRow).arg(sCommitId.left(12)).arg(sExpectedId.left(12));
        }

        for (int iRow = iGhostOffset; iRow < iRows; iRow++)
        {
            const CGraphLine* pGraphLine = qobject_cast<const CGraphLine*>(pModel->lineAt(iRow));

            if (pGraphLine == nullptr)
                return QString("%1: row %2 is not a graph line").arg(sContext).arg(iRow);

            QStringList lRealParents = hParentsById.value(pGraphLine->commitId());

            if (pGraphLine->parents() != lRealParents)
                return QString("%1: row %2 commit %3 declares %4 parents but git lists %5").arg(sContext).arg(iRow)
                    .arg(pGraphLine->commitId().left(12)).arg(pGraphLine->parents().count()).arg(lRealParents.count());
        }

        QStringList lGhostParents;

        if (iGhostOffset == 1)
        {
            const CGraphLine* pGhostLine = qobject_cast<const CGraphLine*>(pModel->lineAt(0));

            if (pGhostLine == nullptr)
                return sContext + ": ghost row is not a graph line";

            lGhostParents = pGhostLine->parents();
        }

        QStringList lExpectedSignatures = simulateLaneSignatures(lOrderedIds.mid(0, iRealRows), hParentsById, lGhostParents);

        if (lExpectedSignatures.count() != iRows)
            return QString("%1: simulation produced %2 rows for %3 model rows").arg(sContext).arg(lExpectedSignatures.count()).arg(iRows);

        for (int iRow = 0; iRow < iRows; iRow++)
        {
            QString sModelSignature = modelLaneSignature(pModel, iRow);

            if (sModelSignature != lExpectedSignatures.at(iRow))
                return QString("%1: row %2 lane data differs from the reference simulation (model [%3] reference [%4])")
                    .arg(sContext).arg(iRow).arg(sModelSignature).arg(lExpectedSignatures.at(iRow));
        }

        return QString();
    }

    // Lists the instantiated graph delegates of a list view. The delegates are
    // enumerated through the content item children, exactly like the QML lane
    // test does: the QObject tree does not expose them to findChild.
    static QList<QObject*> loadedGraphDelegates(QObject* pView)
    {
        QList<QObject*> lDelegates;
        QQuickItem* pContent = pView != nullptr ? pView->property("contentItem").value<QQuickItem*>() : nullptr;

        if (pContent == nullptr)
            return lDelegates;

        for (QQuickItem* pItem : pContent->childItems())
        {
            if (pItem != nullptr && pItem->property("graphCommitLane").isValid())
                lDelegates << pItem;
        }

        return lDelegates;
    }

    // Verifies every instantiated delegate and its drawn gutter against the
    // model, and the model against git: the full chain up to the visible UI
    static QString verifyLoadedGraphView(QObject* pView, CGraphModel* pModel, int iRowHeight,
                                         const QStringList& lOrderedIds, const QMap<QString, QStringList>& hParentsById,
                                         const QString& sContext)
    {
        QString sCut = checkGraphLanesContinuous(pModel);

        if (not sCut.isEmpty())
            return sContext + ": " + sCut;

        QString sOracleError = verifyGraphAgainstGitOracle(pModel, lOrderedIds, hParentsById, sContext);

        if (not sOracleError.isEmpty())
            return sOracleError;

        int iRows = pModel->rowCount();
        int iInstantiated = 0;
        QSet<QString> sLoadedIds;

        for (QObject* pChild : loadedGraphDelegates(pView))
        {

            QString sCommitId = pChild->property("commitId").toString();
            int iRow = pModel->rowForCommitId(sCommitId);

            if (iRow < 0)
                return QString("%1: orphan delegate showing %2").arg(sContext).arg(sCommitId.left(12));

            iInstantiated++;
            sLoadedIds << sCommitId;

            QString sModelSignature = modelLaneSignature(pModel, iRow);
            QString sDelegateSignature = delegateLaneSignature(pChild);

            if (sDelegateSignature != sModelSignature)
                return QString("%1: row %2 delegate shows [%3] instead of model [%4]")
                    .arg(sContext).arg(iRow).arg(sDelegateSignature).arg(sModelSignature);

            int iLane = pChild->property("graphCommitLane").toInt();

            if (iLane < 0)
                return QString("%1: row %2 delegate has no lane").arg(sContext).arg(iRow);

            bool bOwnLaneShown = false;

            for (const QVariant& vVertical : pChild->property("graphVerticals").toList())
            {
                if (vVertical.toList().value(0).toInt() == iLane)
                    bOwnLaneShown = true;
            }

            if (not bOwnLaneShown)
                return QString("%1: row %2 delegate misses its own lane segment").arg(sContext).arg(iRow);

            QObject* pGutter = findDelegateGutter(pChild);

            if (pGutter == nullptr)
                return QString("%1: row %2 delegate has no drawn gutter").arg(sContext).arg(iRow);

            QString sGutterSignature = laneSignature(pGutter->property("commitLane").toInt(),
                                                     pGutter->property("verticals").toList(),
                                                     pGutter->property("connections").toList());

            if (sGutterSignature != sModelSignature)
                return QString("%1: row %2 gutter draws [%3] instead of model [%4]")
                    .arg(sContext).arg(iRow).arg(sGutterSignature).arg(sModelSignature);
        }

        if (iInstantiated == 0)
            return sContext + ": no graph delegate instantiated at all";

        if (iRowHeight > 0)
        {
            int iTopRow = qMax(0, int(pView->property("contentY").toReal()) / iRowHeight);
            int iBottomRow = qMin(iRows - 1, int(pView->property("contentY").toReal() + pView->property("height").toReal()) / iRowHeight);

            for (int iRow = iTopRow; iRow <= iBottomRow; iRow++)
            {
                const CLogLine* pLine = pModel->lineAt(iRow);

                if (pLine == nullptr || not sLoadedIds.contains(pLine->commitId()))
                    return QString("%1: row %2 is visible but has no delegate").arg(sContext).arg(iRow);
            }
        }

        return QString();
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
