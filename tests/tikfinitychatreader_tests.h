#ifndef TIKFINITYCHATREADER_TESTS_H
#define TIKFINITYCHATREADER_TESTS_H

#include <QObject>
#include <QTemporaryDir>

class TikFinityChatReaderTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void chatImagesAndStickersWithoutText();
    void giftsWaitForComboEnd();
    void logsExplicitViewerPresence();
    void excludesAccountsAndIgnoresInvalidImageUrls();

private:
    QTemporaryDir m_settingsDir;
};

#endif
