
#pragma once

// Qt
#include <QMap>
#include <QString>
#include <QStringList>

//-------------------------------------------------------------------------------------------------

//! Git runner and fixture builders shared by the startup tests
namespace GraphTest
{

//! Runs git with the given arguments in a repository folder, timeout in milliseconds
bool runGit(const QStringList& lArguments, QString& sOutput, const QString& sRepositoryPath, int iTimeoutMs);

//! Runs git with fixed author and committer dates, for deterministic history order
bool runGitWithDate(const QStringList& lArguments, const QString& sDate, QString& sOutput,
                    const QString& sRepositoryPath, int iTimeoutMs);

//! Clones the fixture repository to a path, returns the git exit code
int cloneFixture(const QString& sFixtureRepository, const QString& sClonePath, int iTimeoutMs);

//! Initializes an empty git repository at a path
bool initGitRepo(const QString& sPath, int iTimeoutMs);

//! Parses git log date-order output into commit order and parents per commit
void parseGitLogOutput(const QString& sLogOutput, QStringList& lOrder, QMap<QString, QStringList>& hParents);

//! Builds a five-commit repository with file content
bool createFiveCommitRepository(const QString& sPath, QString& sError, int iTimeoutMs);

//! Builds the 1051-commit lane fixture with deterministic dates, reports the branch tips
bool createLanesFixtureRepository(const QString& sPath, QString& sFeatureTip, QString& sExtraTip,
                                 QString& sSubTip, QString& sMainTip, QString& sError, int iTimeoutMs);

//! Builds a linear fixture of dated commits with content, so a mixed reset leaves changes behind
bool createLinearFixtureRepository(const QString& sPath, int iCommits, QString& sError, int iTimeoutMs);

}
