// Qt
#include <QtQuickTest/quicktest.h>
#include <QQmlEngine>
#include <QtQml>
#include <QAbstractListModel>
#include <QDateTime>

// Application
#include "CEnums.h"
#include "CDiffLine.h"
#include "CDiffModel.h"
#include "CDiffModelProxy.h"

//-------------------------------------------------------------------------------------------------

//! Row of the graph lane test model, mirroring the CGraphModel roles
struct SGraphLaneTestRow
{
    QString sCommitId;
    bool bWorkingTree = false;
    int iLane = -1;
    QVariantList lVerticals;
    QVariantList lConnections;
};

//-------------------------------------------------------------------------------------------------

//! Minimal list model exposing the graph lane roles exactly like CGraphModel
//! does, so the real GraphView delegate and GraphGutter are tested through
//! the same QVariantList data path as production (QML ListModel drops nested
//! arrays and cannot drive the gutter)
class GraphLaneTestModel : public QAbstractListModel
{
    Q_OBJECT

public:

    enum ERoles
    {
        eCommitIdRole = Qt::UserRole + 1,
        eIsWorkingTreeRole,
        eAuthorRole,
        eDateRole,
        eMessageRole,
        eFullMessageRole,
        eLabelsRole,
        eMessageIsCompleteRole,
        eMarkedAsDiffFromRole,
        eMarkedAsDiffToRole,
        eGraphCommitLaneRole,
        eGraphVerticalsRole,
        eGraphConnectionsRole
    };

    explicit GraphLaneTestModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    void clear()
    {
        beginResetModel();
        m_lRows.clear();
        endResetModel();
    }

    void addRow(const QString& sCommitId, int iLane, const QVariantList& lVerticals,
                const QVariantList& lConnections, bool bWorkingTree)
    {
        beginInsertRows(QModelIndex(), m_lRows.count(), m_lRows.count());
        SGraphLaneTestRow tRow;
        tRow.sCommitId = sCommitId;
        tRow.bWorkingTree = bWorkingTree;
        tRow.iLane = iLane;
        tRow.lVerticals = lVerticals;
        tRow.lConnections = lConnections;
        m_lRows << tRow;
        endInsertRows();
    }

    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        Q_UNUSED(parent);
        return m_lRows.count();
    }

    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
    {
        if (not index.isValid() || index.row() < 0 || index.row() >= m_lRows.count())
            return QVariant();

        const SGraphLaneTestRow& tRow = m_lRows.at(index.row());

        switch (role)
        {
        case eCommitIdRole:
            return tRow.sCommitId;
        case eIsWorkingTreeRole:
            return tRow.bWorkingTree;
        case eAuthorRole:
            return QString("probe");
        case eDateRole:
            return QDateTime::currentDateTime();
        case eMessageRole:
        case eFullMessageRole:
            return tRow.sCommitId;
        case eLabelsRole:
            return QStringList();
        case eMessageIsCompleteRole:
            return true;
        case eMarkedAsDiffFromRole:
        case eMarkedAsDiffToRole:
            return false;
        case eGraphCommitLaneRole:
            return tRow.iLane;
        case eGraphVerticalsRole:
            return tRow.lVerticals;
        case eGraphConnectionsRole:
            return tRow.lConnections;
        default:
            return QVariant();
        }
    }

    virtual QHash<int, QByteArray> roleNames() const override
    {
        QHash<int, QByteArray> hRoles;
        hRoles[eCommitIdRole] = "commitId";
        hRoles[eIsWorkingTreeRole] = "isWorkingTree";
        hRoles[eAuthorRole] = "author";
        hRoles[eDateRole] = "date";
        hRoles[eMessageRole] = "message";
        hRoles[eFullMessageRole] = "fullMessage";
        hRoles[eLabelsRole] = "labels";
        hRoles[eMessageIsCompleteRole] = "messageIsComplete";
        hRoles[eMarkedAsDiffFromRole] = "markedAsDiffFrom";
        hRoles[eMarkedAsDiffToRole] = "markedAsDiffTo";
        hRoles[eGraphCommitLaneRole] = "graphCommitLane";
        hRoles[eGraphVerticalsRole] = "graphVerticals";
        hRoles[eGraphConnectionsRole] = "graphConnections";
        return hRoles;
    }

private:

    QList<SGraphLaneTestRow> m_lRows;
};

//-------------------------------------------------------------------------------------------------

class GraphLaneTestHelper : public QObject
{
    Q_OBJECT

    Q_PROPERTY(GraphLaneTestModel* graphModel READ graphModel CONSTANT)

public:

    explicit GraphLaneTestHelper(QObject* parent = nullptr) : QObject(parent), m_pModel(new GraphLaneTestModel(this)) {}

    GraphLaneTestModel* graphModel() const { return m_pModel; }

    Q_INVOKABLE void reset() { m_pModel->clear(); }

    Q_INVOKABLE void addRow(const QString& sCommitId, int iLane, const QVariantList& lVerticals,
                            const QVariantList& lConnections, bool bWorkingTree)
    {
        m_pModel->addRow(sCommitId, iLane, lVerticals, lConnections, bWorkingTree);
    }

private:

    GraphLaneTestModel* m_pModel;
};

//-------------------------------------------------------------------------------------------------

class FakeDiffRepository : public QObject
{
    Q_OBJECT

public:

    explicit FakeDiffRepository(QObject* parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE void stageDiffLines(const QVariantList& lProxyRows) { emit stageDiffLinesCalled(lProxyRows); }
    Q_INVOKABLE void unstageDiffLines(const QVariantList& lProxyRows) { emit unstageDiffLinesCalled(lProxyRows); }
    Q_INVOKABLE void stageDiffHunk(int iHunkId) { emit stageDiffHunkCalled(iHunkId); }
    Q_INVOKABLE void unstageDiffHunk(int iHunkId) { emit unstageDiffHunkCalled(iHunkId); }

signals:

    void stageDiffLinesCalled(const QVariantList& lProxyRows);
    void unstageDiffLinesCalled(const QVariantList& lProxyRows);
    void stageDiffHunkCalled(int iHunkId);
    void unstageDiffHunkCalled(int iHunkId);
};

//-------------------------------------------------------------------------------------------------

class DiffTestHelper : public QObject
{
    Q_OBJECT

    Q_PROPERTY(CDiffModelProxy* modelProxy READ modelProxy CONSTANT)
    Q_PROPERTY(FakeDiffRepository* repository READ repository CONSTANT)

public:

    explicit DiffTestHelper(QObject* parent = nullptr)
        : QObject(parent)
        , m_pModel(new CDiffModel(this))
        , m_pProxy(new CDiffModelProxy(nullptr, this))
        , m_pRepository(new FakeDiffRepository(this))
    {
        m_pProxy->setSourceModel(m_pModel);
    }

    CDiffModelProxy* modelProxy() const { return m_pProxy; }
    FakeDiffRepository* repository() const { return m_pRepository; }

    Q_INVOKABLE void reset() { m_lPending.clear(); }

    Q_INVOKABLE void addFileHeader(const QString& sName) { addLine(CEnums::DiffFileName, sName, -1); }
    Q_INVOKABLE void addHunk(int iHunkId, const QString& sHeader) { addLine(CEnums::DiffHunk, sHeader, iHunkId); }

    Q_INVOKABLE void addLine(int iOperation, const QString& sText, int iHunkId)
    {
        CDiffLine* pLine = new CDiffLine();
        pLine->setOperation(static_cast<CEnums::EDiffOperation>(iOperation));
        pLine->setText(sText);
        pLine->setHunkId(iHunkId);
        m_lPending << pLine;
    }

    Q_INVOKABLE void commitLines()
    {
        m_pModel->setLines(m_lPending);
        m_lPending.clear();
    }

private:

    CDiffModel* m_pModel;
    CDiffModelProxy* m_pProxy;
    FakeDiffRepository* m_pRepository;
    QList<CDiffLine*> m_lPending;
};

//-------------------------------------------------------------------------------------------------

class DiffTestSetup : public QObject
{
    Q_OBJECT

public slots:

    void applicationAvailable() {}

    void qmlEngineAvailable(QQmlEngine* pEngine)
    {
        Q_UNUSED(pEngine)
        qmlRegisterUncreatableType<CEnums>("CuteGit", 1, 0, "CEnums", "Cannot create a CEnums instance.");
        qmlRegisterType<DiffTestHelper>("DiffTest", 1, 0, "DiffTestHelper");
        qmlRegisterType<GraphLaneTestHelper>("GraphLaneTest", 1, 0, "GraphLaneTestHelper");
    }
};

//-------------------------------------------------------------------------------------------------

QUICK_TEST_MAIN_WITH_SETUP(DiffViewTests, DiffTestSetup)

#include "setup.moc"
