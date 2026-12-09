
// Qt
#include <QElapsedTimer>
#include <QQuickItem>
#include <QSet>
#include <QSignalSpy>
#include <QTest>

// Application
#include "CGraphLine.h"
#include "CGraphModel.h"
#include "CLogLine.h"

// Self
#include "GraphTestHelpers.h"

//-------------------------------------------------------------------------------------------------

bool GraphTest::waitGraphSettled(CGraphModel* pGraphModel, int iTimeoutMs)
{
    QSignalSpy tRowsInserted(pGraphModel, &QAbstractItemModel::rowsInserted);
    QSignalSpy tDataChanged(pGraphModel, &QAbstractItemModel::dataChanged);
    QElapsedTimer tSettleTimer;

    tSettleTimer.start();

    int iRows = -1;
    int iData = -1;
    int iQuietWindows = 0;

    while (tSettleTimer.elapsed() < iTimeoutMs)
    {
        if (tRowsInserted.count() == iRows && tDataChanged.count() == iData)
        {
            if (++iQuietWindows >= 4)
                return true;
        }
        else
        {
            iRows = tRowsInserted.count();
            iData = tDataChanged.count();
            iQuietWindows = 0;
        }

        QTest::qWait(250);
    }

    return false;
}

//-------------------------------------------------------------------------------------------------

// Lane signature of one row: lane plus sorted verticals and connections,
// shared by the model, delegate, gutter and reference simulation checks
QString GraphTest::laneSignature(int iLane, const QVariantList& lVerticals, const QVariantList& lConnections)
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

//-------------------------------------------------------------------------------------------------

QString GraphTest::modelLaneSignature(CGraphModel* pModel, int iRow)
{
    QModelIndex tIndex = pModel->index(iRow, 0);

    return laneSignature(pModel->data(tIndex, CGraphModel::eGraphCommitLaneRole).toInt(),
                         pModel->data(tIndex, CGraphModel::eGraphVerticalsRole).toList(),
                         pModel->data(tIndex, CGraphModel::eGraphConnectionsRole).toList());
}

//-------------------------------------------------------------------------------------------------

QString GraphTest::delegateLaneSignature(QObject* pDelegate)
{
    return laneSignature(pDelegate->property("graphCommitLane").toInt(),
                         pDelegate->property("graphVerticals").toList(),
                         pDelegate->property("graphConnections").toList());
}

//-------------------------------------------------------------------------------------------------

QObject* GraphTest::findDelegateGutter(QObject* pDelegate)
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

//-------------------------------------------------------------------------------------------------

bool GraphTest::rowCarriesLane(CGraphModel* pModel, int iRow, int iLane, bool bFromAbove)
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

//-------------------------------------------------------------------------------------------------

QString GraphTest::checkGraphLanesContinuous(CGraphModel* pModel)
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

//-------------------------------------------------------------------------------------------------

QStringList GraphTest::simulateLaneSignatures(const QStringList& lOrderedIds,
                                              const QMap<QString, QStringList>& hParentsById,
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

//-------------------------------------------------------------------------------------------------

QString GraphTest::verifyGraphAgainstGitOracle(CGraphModel* pModel, const QStringList& lOrderedIds,
                                               const QMap<QString, QStringList>& hParentsById,
                                               const QString& sContext)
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

//-------------------------------------------------------------------------------------------------

// Delegates are enumerated through the content item children: the QObject
// tree does not expose them to findChild
QList<QObject*> GraphTest::loadedGraphDelegates(QObject* pView)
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

//-------------------------------------------------------------------------------------------------

QObject* GraphTest::findGhostDelegate(QObject* pView)
{
    for (QObject* pDelegate : loadedGraphDelegates(pView))
    {
        if (pDelegate != nullptr
            && pDelegate->property("commitId").toString() == CGraphModel::workingTreeCommitId())
            return pDelegate;
    }

    return nullptr;
}

//-------------------------------------------------------------------------------------------------

QString GraphTest::verifyLoadedGraphView(QObject* pView, CGraphModel* pModel, int iRowHeight,
                                         const QStringList& lOrderedIds,
                                         const QMap<QString, QStringList>& hParentsById,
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

//-------------------------------------------------------------------------------------------------

QString GraphTest::pollVerifyGraphView(QObject* pView, CGraphModel* pModel, int iRowHeight,
                                       const QStringList& lOrderedIds,
                                       const QMap<QString, QStringList>& hParentsById,
                                       const QString& sStep, int iTimeoutMs)
{
    QString sPolledCheck;
    QElapsedTimer tStepTimer;

    tStepTimer.start();

    do
    {
        sPolledCheck = verifyLoadedGraphView(pView, pModel, iRowHeight, lOrderedIds, hParentsById, sStep);

        if (sPolledCheck.isEmpty())
            break;

        QTest::qWait(50);
    }
    while (tStepTimer.elapsed() < iTimeoutMs);

    return sPolledCheck;
}

