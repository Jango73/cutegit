
#pragma once

// Qt
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

//-------------------------------------------------------------------------------------------------
// Forward declarations

class CGraphLine;
class CGraphModel;

//-------------------------------------------------------------------------------------------------

//! Shared lane oracle and view polling helpers of the startup tests
namespace GraphTest
{

//! Waits until the graph model stops emitting rows and lane updates
bool waitGraphSettled(CGraphModel* pGraphModel, int iTimeoutMs);

//! Lane signature of one row: lane plus sorted verticals and connections
QString laneSignature(int iLane, const QVariantList& lVerticals, const QVariantList& lConnections);

//! Lane signature of a loaded model row
QString modelLaneSignature(CGraphModel* pModel, int iRow);

//! Lane signature of an instantiated delegate, through the QML bindings
QString delegateLaneSignature(QObject* pDelegate);

//! Drawn gutter inside a delegate, found by its unique property set
QObject* findDelegateGutter(QObject* pDelegate);

//! True when a row draws a lane segment open toward the checked side
bool rowCarriesLane(CGraphModel* pModel, int iRow, int iLane, bool bFromAbove);

//! Empty when every lane of the loaded rows is continuous, else the first cut
QString checkGraphLanesContinuous(CGraphModel* pModel);

//! Reference lane simulation from the ground truth parents, written from the specification
QStringList simulateLaneSignatures(const QStringList& lOrderedIds, const QMap<QString, QStringList>& hParentsById,
                                   const QStringList& lGhostParents);

//! Verifies the loaded model rows against git: order, parents and lanes
QString verifyGraphAgainstGitOracle(CGraphModel* pModel, const QStringList& lOrderedIds,
                                    const QMap<QString, QStringList>& hParentsById, const QString& sContext);

//! Lists the instantiated graph delegates enumerated through the content item children
QList<QObject*> loadedGraphDelegates(QObject* pView);

//! Finds the instantiated delegate showing the working tree ghost row
QObject* findGhostDelegate(QObject* pView);

//! Verifies every instantiated delegate and its gutter against the model, and the model against git
QString verifyLoadedGraphView(QObject* pView, CGraphModel* pModel, int iRowHeight,
                              const QStringList& lOrderedIds, const QMap<QString, QStringList>& hParentsById,
                              const QString& sContext);

//! Polls the full-chain verification until it passes or the timeout in milliseconds expires
QString pollVerifyGraphView(QObject* pView, CGraphModel* pModel, int iRowHeight,
                            const QStringList& lOrderedIds, const QMap<QString, QStringList>& hParentsById,
                            const QString& sStep, int iTimeoutMs);

}
