
// Qt
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTextStream>

// Self
#include "GraphTestGit.h"

//-------------------------------------------------------------------------------------------------

bool GraphTest::runGit(const QStringList& lArguments, QString& sOutput, const QString& sRepositoryPath,
                       int iTimeoutMs)
{
    QProcess tGit;
    QStringList lCompleteArguments;

    if (not sRepositoryPath.isEmpty())
        lCompleteArguments << "-C" << sRepositoryPath;

    lCompleteArguments << lArguments;
    tGit.start("git", lCompleteArguments);

    if (not tGit.waitForFinished(iTimeoutMs))
        return false;

    sOutput = QString::fromUtf8(tGit.readAllStandardOutput()).trimmed();

    if (tGit.exitCode() != 0)
        sOutput += QString::fromUtf8(tGit.readAllStandardError());

    return tGit.exitCode() == 0;
}

//-------------------------------------------------------------------------------------------------

bool GraphTest::runGitWithDate(const QStringList& lArguments, const QString& sDate, QString& sOutput,
                               const QString& sRepositoryPath, int iTimeoutMs)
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

    if (not tGit.waitForFinished(iTimeoutMs))
        return false;

    sOutput = QString::fromUtf8(tGit.readAllStandardOutput()).trimmed();

    if (tGit.exitCode() != 0)
        sOutput += QString::fromUtf8(tGit.readAllStandardError());

    return tGit.exitCode() == 0;
}

//-------------------------------------------------------------------------------------------------

int GraphTest::cloneFixture(const QString& sFixtureRepository, const QString& sClonePath, int iTimeoutMs)
{
    QProcess tGit;
    tGit.start("git", QStringList() << "clone" << "--quiet" << sFixtureRepository << sClonePath);
    tGit.waitForFinished(iTimeoutMs);
    return tGit.exitCode();
}

//-------------------------------------------------------------------------------------------------

bool GraphTest::initGitRepo(const QString& sPath, int iTimeoutMs)
{
    QProcess tGit;
    tGit.start("git", QStringList() << "init" << "--quiet" << sPath);
    return tGit.waitForFinished(iTimeoutMs) && tGit.exitCode() == 0;
}

//-------------------------------------------------------------------------------------------------

void GraphTest::parseGitLogOutput(const QString& sLogOutput, QStringList& lOrder,
                                  QMap<QString, QStringList>& hParents)
{
    lOrder.clear();
    hParents.clear();

    for (const QString& sLine : sLogOutput.split("\n", Qt::SkipEmptyParts))
    {
        QStringList lTokens = sLine.split(" ", Qt::SkipEmptyParts);

        if (lTokens.isEmpty())
            continue;

        QString sCommitId = lTokens.takeFirst();

        lOrder << sCommitId;
        hParents.insert(sCommitId, lTokens);
    }
}

//-------------------------------------------------------------------------------------------------

bool GraphTest::createFiveCommitRepository(const QString& sPath, QString& sError, int iTimeoutMs)
{
    QDir().mkpath(sPath + "/source");

    QString sOutput;

    if (not runGit(QStringList() << "init" << "--quiet" << "-b" << "main", sOutput, sPath, iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    if (not runGit(QStringList() << "config" << "user.name" << "Test User", sOutput, sPath, iTimeoutMs)
        || not runGit(QStringList() << "config" << "user.email" << "test.user@example.com", sOutput, sPath,
                      iTimeoutMs))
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

        if (not runGit(QStringList() << "add" << "source/module.txt", sOutput, sPath, iTimeoutMs)
            || not runGit(QStringList() << "commit" << "--quiet" << "-m"
                          << QString("Base commit %1 on main").arg(iIndex), sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }
    }

    return true;
}

//-------------------------------------------------------------------------------------------------

// Builds the 1051-commit lane fixture with deterministic dates: base, two
// features, middle and final main commits, then a no-ff merge into main
bool GraphTest::createLanesFixtureRepository(const QString& sPath, QString& sFeatureTip, QString& sExtraTip,
                                             QString& sSubTip, QString& sMainTip, QString& sError,
                                             int iTimeoutMs)
{
    QString sOutput;

    if (not runGit(QStringList() << "init" << "--quiet" << "-b" << "main" << sPath, sOutput, QString(),
                   iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    if (not runGit(QStringList() << "config" << "user.name" << "probe", sOutput, sPath, iTimeoutMs)
        || not runGit(QStringList() << "config" << "user.email" << "probe@local", sOutput, sPath,
                      iTimeoutMs))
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
                               nextDate(), sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }
    }

    if (not runGit(QStringList() << "branch" << "feature-long", sOutput, sPath, iTimeoutMs)
        || not runGit(QStringList() << "checkout" << "--quiet" << "feature-long", sOutput, sPath, iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    for (int iCommit = 0; iCommit < iFeatureCommits; iCommit++)
    {
        if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                               << QString("feature-commit-%1").arg(iCommit),
                               nextDate(), sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }
    }

    if (not runGit(QStringList() << "rev-parse" << "HEAD", sFeatureTip, sPath, iTimeoutMs))
    {
        sError = sFeatureTip;
        return false;
    }

    sFeatureTip = sFeatureTip.trimmed();

    QString sFeatureMiddle;

    if (not runGit(QStringList() << "rev-parse" << QString("feature-long~%1").arg(iFeatureCommits / 2),
                   sFeatureMiddle, sPath, iTimeoutMs))
    {
        sError = sFeatureMiddle;
        return false;
    }

    if (not runGit(QStringList() << "branch" << "feature-sub" << sFeatureMiddle.trimmed(), sOutput, sPath,
                   iTimeoutMs)
        || not runGit(QStringList() << "checkout" << "--quiet" << "feature-sub", sOutput, sPath, iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    for (int iCommit = 0; iCommit < iSubCommits; iCommit++)
    {
        if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                               << QString("sub-commit-%1").arg(iCommit),
                               nextDate(), sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }
    }

    if (not runGit(QStringList() << "rev-parse" << "HEAD", sSubTip, sPath, iTimeoutMs))
    {
        sError = sSubTip;
        return false;
    }

    sSubTip = sSubTip.trimmed();

    if (not runGit(QStringList() << "checkout" << "--quiet" << "main", sOutput, sPath, iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    for (int iCommit = 0; iCommit < iMainMiddleCommits; iCommit++)
    {
        if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                               << QString("main-middle-commit-%1").arg(iCommit),
                               nextDate(), sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }
    }

    if (not runGit(QStringList() << "branch" << "feature-extra", sOutput, sPath, iTimeoutMs)
        || not runGit(QStringList() << "checkout" << "--quiet" << "feature-extra", sOutput, sPath, iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    for (int iCommit = 0; iCommit < iExtraCommits; iCommit++)
    {
        if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                               << QString("extra-commit-%1").arg(iCommit),
                               nextDate(), sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }
    }

    if (not runGit(QStringList() << "rev-parse" << "HEAD", sExtraTip, sPath, iTimeoutMs))
    {
        sError = sExtraTip;
        return false;
    }

    sExtraTip = sExtraTip.trimmed();

    if (not runGit(QStringList() << "checkout" << "--quiet" << "main", sOutput, sPath, iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    for (int iCommit = 0; iCommit < iMainFinalCommits; iCommit++)
    {
        if (not runGitWithDate(QStringList() << "commit" << "--allow-empty" << "-qm"
                               << QString("main-final-commit-%1").arg(iCommit),
                               nextDate(), sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }
    }

    if (not runGitWithDate(QStringList() << "merge" << "--no-ff" << "--quiet" << "-m"
                           << "merge-feature-long-into-main" << "feature-long",
                           nextDate(), sOutput, sPath, iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    if (not runGit(QStringList() << "rev-parse" << "HEAD", sMainTip, sPath, iTimeoutMs))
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

    if (not runGit(QStringList() << "rev-list" << "--all" << "--count", sCount, sPath, iTimeoutMs)
        || sCount.trimmed().toInt() != iBaseCommits + iFeatureCommits + iSubCommits
           + iMainMiddleCommits + iExtraCommits + iMainFinalCommits + 1)
    {
        sError = "Unexpected total commit count: " + sCount;
        return false;
    }

    QString sMainCount;

    if (not runGit(QStringList() << "rev-list" << "main" << "--count", sMainCount, sPath, iTimeoutMs)
        || sMainCount.trimmed().toInt() != iBaseCommits + iMainMiddleCommits + iMainFinalCommits
           + iFeatureCommits + 1)
    {
        sError = "Unexpected main commit count: " + sMainCount;
        return false;
    }

    return true;
}

//-------------------------------------------------------------------------------------------------

bool GraphTest::createLinearFixtureRepository(const QString& sPath, int iCommits, QString& sError,
                                             int iTimeoutMs)
{
    QString sOutput;

    if (not runGit(QStringList() << "init" << "--quiet" << "-b" << "main" << sPath, sOutput, QString(),
                   iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    if (not runGit(QStringList() << "config" << "user.name" << "probe", sOutput, sPath, iTimeoutMs)
        || not runGit(QStringList() << "config" << "user.email" << "probe@local", sOutput, sPath,
                      iTimeoutMs))
    {
        sError = sOutput;
        return false;
    }

    QFile tFile(sPath + "/file.txt");

    if (not tFile.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        sError = "Could not create the fixture file";
        return false;
    }

    QTextStream tStream(&tFile);

    for (int iCommit = 0; iCommit < iCommits; iCommit++)
    {
        tStream << QString("content-line-%1\n").arg(iCommit);
        tStream.flush();

        if (not runGit(QStringList() << "add" << "file.txt", sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }

        QString sDate = QString("@%1 +0100").arg(1700000000 + iCommit * 180);

        if (not runGitWithDate(QStringList() << "commit" << "-qm"
                               << QString("linear-commit-%1").arg(iCommit),
                               sDate, sOutput, sPath, iTimeoutMs))
        {
            sError = sOutput;
            return false;
        }
    }

    tFile.close();

    QString sCount;

    if (not runGit(QStringList() << "rev-list" << "--all" << "--count", sCount, sPath, iTimeoutMs)
        || sCount.trimmed().toInt() != iCommits)
    {
        sError = "Unexpected total commit count: " + sCount;
        return false;
    }

    return true;
}
