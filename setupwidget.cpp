/*
 * Atsumari: Roll your Twitch Chat Emotes and Emojis in a ball
 * Copyright (C) 2024 - Andrius da Costa Ribas <andriusmao@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "setupwidget.h"
#include "gamerfychatreader.h"
#include "chatplatformsettings.h"
#include "communityshadersdialog.h"
#include <QQuickItem>
#include "./ui_setupwidget.h"

#include <algorithm>
#include <utility>
#include <QtAlgorithms>

#include <QSettings>
#include <QColorDialog>
#include <QInputDialog>
#include <QFileDialog>
#include <QFile>
#include <QDesktopServices>
#include <QMessageBox>
#include <QStyleHints>
#include <QMenu>
#include <QCloseEvent>
#include <QUrl>
#include <QDir>
#include <QTableWidget>
#include <QCheckBox>
#include <QSpinBox>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QPainter>
#include <QPixmap>
#include <QRandomGenerator>
#include <QQuick3DTextureData>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVersionNumber>
#include <QTimer>
#include <QCoreApplication>
#include <QPointer>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>

#include "settings_defaults.h"
#include "logsettings.h"
#include "logcommandcolors.h"
#include "materialtype.h"
#include "atsumarilauncher.h"
#include "localehelper.h"

namespace {
QPointer<SetupWidget> g_shaderErrorWidget;
QtMessageHandler g_previousMessageHandler = nullptr;
QMutex g_shaderMessageHandlerMutex;

void shaderReloadMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    QtMessageHandler previousHandler = nullptr;
    QPointer<SetupWidget> target;

    {
        QMutexLocker locker(&g_shaderMessageHandlerMutex);
        previousHandler = g_previousMessageHandler;
        target = g_shaderErrorWidget;
    }

    if (target) {
        const QString capturedMessage = message;
        QMetaObject::invokeMethod(target.data(), [target, capturedMessage]() {
            if (target) {
                target->handleShaderCompilerMessage(capturedMessage);
            }
        }, Qt::QueuedConnection);
    }

    if (previousHandler) {
        previousHandler(type, context, message);
    }
}
}

SetupWidget::SetupWidget(QWidget *parent)
    : QWidget(parent)
    , m_previewVertFile(nullptr)
    , m_previewFragFile(nullptr)
    , m_shouldSave(false)
    , m_rebuildingCombo(false)
    , m_waitingForShaderReloadError(false)
    , m_shaderReloadErrorShown(false)
    , m_profileMenu(nullptr)
    , m_newProfileAction(nullptr)
    , m_duplicateProfileAction(nullptr)
    , m_renameProfileAction(nullptr)
    , m_deleteProfileAction(nullptr)
    , m_communityReleaseLoader(nullptr)
    , ui(new Ui::SetupWidget)
{
    ui->setupUi(this);
    setIcons();
    populateLanguages();
    populateMaterialTypes();
    populateRefractionTypes();
    loadSettings();
    checkForUpdates();
    m_communityReleaseLoader = new CommunityShadersLoader(ui->cboLanguage->currentData().toLocale(), this);

    connect(m_communityReleaseLoader, &CommunityShadersLoader::latestReleaseChanged, this, [this]() {
        m_latestCommunityRelease = m_communityReleaseLoader->releaseInfo();
        updateCommunityShadersStatusLabel();
    });

    // Appearance tab
    connect(ui->cboProfile, &QComboBox::currentIndexChanged, this, [=]() {
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        populateCurrentProfileControls();
        runPreview();
    });

    createProfileMenus();

    connect(ui->btnSelectBaseColor, &QPushButton::clicked, this, [=]() {
        selectColor(&ProfileData::baseColor, &ProfileData::setBaseColor, ui->frmBaseColor);
    });

    connect(ui->btnSelectSpecular, &QPushButton::clicked, this, [=]() {
        selectColor(&ProfileData::specularColor, &ProfileData::setSpecularColor, ui->frmSpecularColor);
    });

    connect(ui->btnSelectAmbient, &QPushButton::clicked, this, [=]() {
        selectColor(&ProfileData::ambientColor, &ProfileData::setAmbientColor, ui->frmAmbientColor);
    });

    connect(ui->btnSelectLight, &QPushButton::clicked, this, [=]() {
        selectColor(&ProfileData::lightColor, &ProfileData::setLightColor, ui->frmLightColor);
    });

    connect(ui->cboLanguage, &QComboBox::currentIndexChanged, this, [=]() {
        LocaleHelper::loadTranslation(ui->cboLanguage->currentData().toLocale());
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        ui->retranslateUi(this);
        if (m_communityReleaseLoader) {
            m_communityReleaseLoader->setLocale(ui->cboLanguage->currentData().toLocale());
        }
        updateCommunityShadersStatusLabel();

        // Menus are not retranslated, let's recreate them
        createProfileMenus();
    });

    connect(ui->cboEmojiFont, &QComboBox::currentIndexChanged, this, [=]() {
        m_profiles[m_currentProfile]->setFont(ui->cboEmojiFont->currentFont().family());
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->cboMaterialType, &QComboBox::currentIndexChanged, this, [=]() {
        m_profiles[m_currentProfile]->setMaterialType(static_cast<MaterialType>(ui->cboMaterialType->currentData().toInt()));
        ui->grpPrincipled->setVisible(ui->cboMaterialType->currentData() == static_cast<int>(MaterialType::Principled));
        ui->grpSpecularGlossy->setVisible(ui->cboMaterialType->currentData() == static_cast<int>(MaterialType::SpecularGlossy));
        ui->grpCustomMaterial->setVisible(ui->cboMaterialType->currentData() == static_cast<int>(MaterialType::Custom));
        ui->btnReloadShaders->setEnabled(false);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    // any of those values changing may trigger a preview update

    connect(ui->sldRoughness, &QSlider::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setRoughness(ui->sldRoughness->value());
        ui->spnRoughness->setValue(ui->sldRoughness->value() / 100.0);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->spnRoughness, &QDoubleSpinBox::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setRoughness(ui->spnRoughness->value() * 100);
        ui->sldRoughness->setValue(ui->spnRoughness->value() * 100);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->sldMetalness, &QSlider::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setMetalness(ui->sldMetalness->value());
        ui->spnMetalness->setValue(ui->sldMetalness->value() / 100.0);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->spnMetalness, &QDoubleSpinBox::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setMetalness(ui->spnMetalness->value() * 100);
        ui->sldMetalness->setValue(ui->spnMetalness->value() * 100);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->sldRefraction, &QSlider::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setRefraction(ui->sldRefraction->value());
        ui->spnRefraction->setValue(ui->sldRefraction->value() / 100.0);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->spnRefraction, &QDoubleSpinBox::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setRefraction(ui->spnRefraction->value() * 100);
        ui->sldRefraction->setValue(ui->spnRefraction->value() * 100);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->cboRefraction, &QComboBox::currentIndexChanged, this, [=]() {
        bool isCustom = ui->cboRefraction->currentData() == static_cast<int>(IndexOfRefraction::Custom);
        ui->spnRefraction->setEnabled(isCustom);
        ui->sldRefraction->setEnabled(isCustom);

        if (!isCustom) {
            int refractionValue = ui->cboRefraction->currentData().toInt();
            ui->spnRefraction->setValue(refractionValue / 100.0);
            ui->sldRefraction->setValue(refractionValue);
            m_profiles[m_currentProfile]->setRefraction(refractionValue);
        }

        m_profiles[m_currentProfile]->setIndexOfRefractionType(static_cast<IndexOfRefraction>(ui->cboRefraction->currentData().toInt()));
        runPreview();
    });

    connect(ui->spnIteration, &QDoubleSpinBox::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setIteration(ui->spnIteration->value());
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->sldLightBrightness, &QSlider::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setLightBrightness(ui->sldLightBrightness->value());
        ui->spnLightBrightness->setValue(ui->sldLightBrightness->value() / 100.0);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->spnLightBrightness, &QDoubleSpinBox::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setLightBrightness(ui->spnLightBrightness->value() * 100);
        ui->sldLightBrightness->setValue(ui->spnLightBrightness->value() * 100);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->sldGlossiness, &QSlider::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setGlossiness(ui->sldGlossiness->value());
        ui->spnGlossiness->setValue(ui->sldGlossiness->value() / 100.0);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->spnGlossiness, &QDoubleSpinBox::valueChanged, this, [=]() {
        m_profiles[m_currentProfile]->setGlossiness(ui->spnGlossiness->value() * 100);
        ui->sldGlossiness->setValue(ui->spnGlossiness->value() * 100);
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
    });

    connect(ui->txtVertexShader, &QPlainTextEdit::textChanged, this, [=]() {
        m_profiles[m_currentProfile]->setCustomVertexShader(ui->txtVertexShader->toPlainText());
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        ui->btnReloadShaders->setEnabled(true);
    });

    connect(ui->txtFragmentShader, &QPlainTextEdit::textChanged, this, [=]() {
        m_profiles[m_currentProfile]->setCustomFragmentShader(ui->txtFragmentShader->toPlainText());
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        ui->btnReloadShaders->setEnabled(true);
    });

    connect(ui->btnReloadShaders, &QPushButton::clicked, this, [=]() {
        m_waitingForShaderReloadError = true;
        m_shaderReloadErrorShown = false;

        {
            QMutexLocker locker(&g_shaderMessageHandlerMutex);
            g_shaderErrorWidget = this;
            if (!g_previousMessageHandler) {
                g_previousMessageHandler = qInstallMessageHandler(shaderReloadMessageHandler);
            }
        }

        runPreview();
        ui->btnReloadShaders->setEnabled(false);

        QTimer::singleShot(1500, this, [=]() {
            m_waitingForShaderReloadError = false;
            ui->btnReloadShaders->setEnabled(true);

            QMutexLocker locker(&g_shaderMessageHandlerMutex);
            if (g_shaderErrorWidget == this) {
                g_shaderErrorWidget = nullptr;
            }
        });
    });

    connect(ui->btnResetDecoration, &QPushButton::clicked, this, &SetupWidget::resetDecoration);
    connect(ui->btnSelectDecoration, &QPushButton::clicked, this, &SetupWidget::selectDecoration);
    connect(ui->btnResetBaseTexture, &QPushButton::clicked, this, &SetupWidget::resetBaseTexture);
    connect(ui->btnSelectBaseTexture, &QPushButton::clicked, this, &SetupWidget::selectBaseTexture);
    connect(ui->btnOpenCommunityShaders, &QPushButton::clicked, this, &SetupWidget::openCommunityShadersDialog);

    setupPreview();
    runPreview();
    updateCommunityShadersStatusLabel();
    checkCommunityShadersRelease();

    const auto updateChatPlatforms = [this] {
        const bool gamerfy = ui->chkGamerfyEnabled->isChecked();
        const bool twitch = ui->chkTwitchEnabled->isChecked();
        ui->edtGamerfyKey->setEnabled(gamerfy);
        ui->edtClientId->setEnabled(twitch);
        ui->btnDevConsole->setEnabled(twitch);
        ui->btnForceAuth->setEnabled(twitch);
    };
    updateChatPlatforms();
    for (QCheckBox *checkbox : {ui->chkTwitchEnabled, ui->chkGamerfyEnabled, ui->chkTikFinityEnabled}) {
        connect(checkbox, &QCheckBox::toggled, this, [this, updateChatPlatforms] {
            updateChatPlatforms();
            m_shouldSave = true;
            ui->btnSaveSettings->setEnabled(true);
        });
    }
    connect(ui->edtGamerfyKey, &QLineEdit::textChanged, this, [this] {
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
    });

    // Twitch Tab
    connect(ui->btnAddExcludeChat, &QPushButton::clicked, this, &SetupWidget::addToExcludeList);
    connect(ui->btnRemoveExcludeChat, &QPushButton::clicked, this, &SetupWidget::removeFromExcludeList);
    connect(ui->btnDevConsole, &QPushButton::clicked, this, &SetupWidget::openDevConsole);
    connect(ui->btnForceAuth, &QPushButton::clicked, this, &SetupWidget::resetAuth);
    connect(ui->edtClientId, &QLineEdit::textChanged, this, [=]() {
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
    });

    connect(ui->edtExcludeChat, &QLineEdit::textChanged, this, [=]() {
        QString userName = ui->edtExcludeChat->text();
        if (userName.startsWith("@")) {
            userName = userName.mid(1);
        }

        ui->btnAddExcludeChat->setEnabled(!userName.isEmpty());
    });

    // About
    connect(ui->btnAboutQt, &QPushButton::clicked, this, &SetupWidget::aboutQt);
    connect(ui->tabWidget, &QTabWidget::currentChanged, this, [=](int index) {
        if (index == 3) {
            // Workaround as big labels may get incorrect size
            ui->lblAtsuLicense->adjustSize();
#ifdef Q_OS_WIN
            ui->lblBreezeLicense->adjustSize();
#else
            ui->lblBreezeLicense->hide();
            ui->hlBreeze->hide();
#endif
            ui->scrollAreaWidgetContents->layout()->update();
        }
    });

    // Actions
    connect(ui->btnSaveSettings, &QPushButton::clicked, this, &SetupWidget::saveSettings);
    connect(ui->btnClose, &QPushButton::clicked, this, &SetupWidget::checkClose);
}

SetupWidget::~SetupWidget()
{
    {
        QMutexLocker locker(&g_shaderMessageHandlerMutex);
        if (g_shaderErrorWidget == this) {
            g_shaderErrorWidget = nullptr;
        }
    }

    qDeleteAll(m_profiles);
    m_profiles.clear();

    delete ui;
    if (m_previewWindow) m_previewWindow->deleteLater();
}

void SetupWidget::runPreview()
{
    if (!m_previewRootItem) {
        return;
    }

    // Update QML properties for real-time preview

    // common material properties
    m_previewRootItem->setProperty("baseColor", QColor(m_profiles[m_currentProfile]->baseColor()));
    QString tex = m_profiles[m_currentProfile]->baseTexture();
    QString texUrl;
    if (tex.startsWith(":/"))
        texUrl = QString("qrc") + tex;
    else if (!tex.isEmpty())
        texUrl = QUrl::fromLocalFile(tex).toString();
    m_previewRootItem->setProperty("baseColorTexture", texUrl);
    m_previewRootItem->setProperty("ambientColor", QColor(m_profiles[m_currentProfile]->ambientColor()));

    MaterialType materialType = static_cast<MaterialType>(ui->cboMaterialType->currentData().toInt());
    if(materialType == MaterialType::Principled) {
        // principled material properties
        m_previewRootItem->setProperty("useCustomMaterial", false);
        m_previewRootItem->setProperty("useSpecularGlossyMaterial", false);
        m_previewRootItem->setProperty("roughness", ui->spnRoughness->value());
        m_previewRootItem->setProperty("metalness", ui->spnMetalness->value());
        m_previewRootItem->setProperty("refraction", ui->spnRefraction->value());
    } else if (materialType == MaterialType::SpecularGlossy) {
        // specular glossy material properties
        m_previewRootItem->setProperty("useCustomMaterial", false);
        m_previewRootItem->setProperty("useSpecularGlossyMaterial", true);
        m_previewRootItem->setProperty("specularColor", QColor(m_profiles[m_currentProfile]->specularColor()));
        m_previewRootItem->setProperty("glossiness", ui->spnGlossiness->value());
    } else if (materialType == MaterialType::Custom) {
        m_previewRootItem->setProperty("useSpecularGlossyMaterial", false);
        m_previewRootItem->setProperty("useCustomMaterial", true);
        if (m_previewVertFile)
            delete m_previewVertFile;
        if (m_previewFragFile)
            delete m_previewFragFile;

        m_previewVertFile = new QTemporaryFile(QDir::tempPath() + "/atsumariXXXXXX.vert", this);
        m_previewFragFile = new QTemporaryFile(QDir::tempPath() + "/atsumariXXXXXX.frag", this);

        if (m_previewVertFile->open()) {
            m_previewVertFile->write(m_profiles[m_currentProfile]->customVertexShader().toUtf8());
            m_previewVertFile->flush();
            m_previewVertFile->close();
        }
        if (m_previewFragFile->open()) {
            m_previewFragFile->write(m_profiles[m_currentProfile]->customFragmentShader().toUtf8());
            m_previewFragFile->flush();
            m_previewFragFile->close();
        }

        m_previewRootItem->setProperty("vertexShaderPath", QUrl::fromLocalFile(m_previewVertFile->fileName()).toString());
        m_previewRootItem->setProperty("fragmentShaderPath", QUrl::fromLocalFile(m_previewFragFile->fileName()).toString());
    }

    // other common properties
    m_previewRootItem->setProperty("rotationInterval", ui->spnIteration->value() * 1000);
    m_previewRootItem->setProperty("lightColor", m_profiles[m_currentProfile]->lightColor());
    m_previewRootItem->setProperty("brightness", ui->spnLightBrightness->value());
    
    // Set decoration path from current profile
    QString decorationPath = m_profiles[m_currentProfile]->decorationPath();
    // Convert to QUrl format for QML compatibility
    if (decorationPath.startsWith(":/")) {
        // Resource path - adjust for QML
        decorationPath = decorationPath.mid(2);
        m_previewRootItem->setProperty("decorationPath", decorationPath);
    } else {
        // Local file path - convert to file:// URL
        m_previewRootItem->setProperty("decorationPath", QUrl::fromLocalFile(decorationPath).toString());
    }
    
    // Add emotes at icosahedron vertices using QML function
    QMetaObject::invokeMethod(m_previewRootItem, "addEmoteAtIcosahedronVertex", Qt::QueuedConnection);
    
    // Add test emojis for font testing (random positions)
    QStringList testEmojis = {"💜", "🦋", "👁️", "❄️", "🥑", "🙂"};
    for (const QString& emoji : testEmojis) {
        QPixmap emojiPixmap(64, 64);
        emojiPixmap.fill(Qt::transparent);
        QPainter painter(&emojiPixmap);
        painter.setFont(QFont(m_profiles[m_currentProfile]->font(), 32));
        painter.setPen(Qt::black);
        painter.drawText(emojiPixmap.rect(), Qt::AlignCenter, emoji);
        painter.end();

        QImage image = emojiPixmap.toImage().convertToFormat(QImage::Format_RGBA8888);
        auto *texData = new QQuick3DTextureData();
        texData->setParent(m_previewRootItem);
        texData->setSize(image.size());
        texData->setFormat(QQuick3DTextureData::RGBA8);
        texData->setTextureData(QByteArray(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes()));

        QMetaObject::invokeMethod(m_previewRootItem, "addEmote", Qt::QueuedConnection,
                                Q_ARG(QVariant, QVariant::fromValue(texData)),
                                Q_ARG(QVariant, -1.0), Q_ARG(QVariant, -1.0), Q_ARG(QVariant, 0.3));
    }
}

void SetupWidget::resetDecoration()
{
    m_profiles[m_currentProfile]->setDecorationPath(DEFAULT_DECORATION_PATH);
    ui->lblDecoration->setPixmap(QPixmap(DEFAULT_DECORATION_PATH));
    m_shouldSave = true;
    ui->btnSaveSettings->setEnabled(true);
    runPreview();
}

void SetupWidget::resetBaseTexture()
{
    m_profiles[m_currentProfile]->setBaseTexture(QString());
    ui->lblBaseTexture->setPixmap(QPixmap());
    m_shouldSave = true;
    ui->btnSaveSettings->setEnabled(true);
    runPreview();
}

void SetupWidget::selectBaseTexture()
{
    QFileDialog* dlg = new QFileDialog(this, tr("Select base texture file"), QString(), tr("Image Files (*.svg *.png *.jpg *.bmp)"));
    dlg->setWindowIcon(QIcon(":/appicon/atsumari.svg"));

    connect(dlg, &QFileDialog::fileSelected, this, [=](const QString& file) {
        m_profiles[m_currentProfile]->setBaseTexture(file);
        ui->lblBaseTexture->setPixmap(QPixmap(file));
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
        dlg->deleteLater();
    });

    dlg->open();
}

void SetupWidget::loadSettings()
{
    QSettings settings;

    const int savedSettingsVersion = settings.value(CFG_VERSION, CURRENT_SETTINGS_VERSION).toInt();
    if (savedSettingsVersion > CURRENT_SETTINGS_VERSION) {
        const QMessageBox::StandardButton choice = QMessageBox::warning(
            this,
            tr("Newer settings version detected"),
            tr("This installation has settings created by a newer version of Atsumari. "
               "Some data may be incompatible with this version. Do you want to continue anyway?"),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No
        );

        if (choice == QMessageBox::No) {
            QTimer::singleShot(0, []() {
                QCoreApplication::quit();
            });
            return;
        }
    }

    // Appearance & Behavior
    QLocale defaultLocale = settings.value(CFG_LANGUAGE, LocaleHelper::findBestLocale()).toLocale();
    int langIndex = ui->cboLanguage->findData(defaultLocale);
    if (langIndex == -1) {
        langIndex = ui->cboLanguage->findData(LocaleHelper::findBestLocale());
    }
    ui->cboLanguage->setCurrentIndex(langIndex);

    // profiles
    const int storedProfilesVersion = settings.value(CFG_PROFILES_VERSION, DEFAULT_PROFILES_VERSION).toInt();
    int size = settings.beginReadArray(CFG_PROFILES);
    if (size == 0) {
        settings.endArray();

        // populate default profile
        m_currentProfile = 0;
        ProfileData* profileData = new ProfileData;
        QString defaultProfileName = tr("Default");
        profileData->setProfileName(defaultProfileName);
        profileData->setMaterialType(DEFAULT_MATERIAL_TYPE);
        profileData->setBaseColor(DEFAULT_COLORS_BASE);
        profileData->setBaseTexture(DEFAULT_BASE_TEXTURE);
        profileData->setAmbientColor(DEFAULT_COLORS_AMBIENT);
        profileData->setLightColor(DEFAULT_COLORS_LIGHT);
        profileData->setRoughness(DEFAULT_ROUGHNESS);
        profileData->setMetalness(DEFAULT_METALNESS);
        profileData->setIndexOfRefractionType(DEFAULT_REFRACTION_TYPE);
        profileData->setRefraction(DEFAULT_REFRACTION);
        profileData->setSpecularColor(DEFAULT_COLORS_SPECULAR);
        profileData->setGlossiness(DEFAULT_GLOSSINESS);
        profileData->setDecorationPath(DEFAULT_DECORATION_PATH);
        profileData->setLightBrightness(DEFAULT_LIGHT_BRIGHTNESS);
        profileData->setIteration(DEFAULT_ITERATION_TIME);
        profileData->setFont(DEFAULT_EMOJI_FONT);

        m_profiles.append(profileData);

        ui->cboProfile->addItem(defaultProfileName);
    } else {
        for (qsizetype i = 0; i < size; ++i) {
            settings.setArrayIndex(i);
            ProfileData* profileData = new ProfileData;
            QString profileName = settings.value(CFG_PROFILE_NAME).toString();

            int version = storedProfilesVersion;
            if (version < CURRENT_PROFILES_VERSION) {
                // Backward compatibility: older releases stored the profile version inside each profile entry.
                version = settings.value(CFG_VERSION, version).toInt();
            }
            profileData->setProfileName(profileName);

            if ( version == 1 ) {
                // migrate to Specular Glossy
                profileData->setMaterialType(DEFAULT_MATERIAL_TYPE);
                profileData->setBaseColor(settings.value(CFG_V1_COLORS_DIFFUSE, DEFAULT_COLORS_BASE).toString()); // from v1
                profileData->setBaseTexture(settings.value(CFG_BASE_TEXTURE, DEFAULT_BASE_TEXTURE).toString());
                profileData->setAmbientColor(settings.value(CFG_COLORS_AMBIENT, DEFAULT_COLORS_AMBIENT).toString());
                profileData->setLightColor(settings.value(CFG_COLORS_LIGHT, DEFAULT_COLORS_LIGHT).toString());

                // default values for Principled Material
                profileData->setRoughness(DEFAULT_ROUGHNESS);
                profileData->setMetalness(DEFAULT_METALNESS);
                profileData->setIndexOfRefractionType(DEFAULT_REFRACTION_TYPE);
                profileData->setRefraction(DEFAULT_REFRACTION);

                profileData->setSpecularColor(settings.value(CFG_COLORS_SPECULAR, DEFAULT_COLORS_SPECULAR).toString());
                profileData->setGlossiness(settings.value(CFG_V1_SHININESS, DEFAULT_GLOSSINESS).toInt() / 2); // from v1

                profileData->setLightBrightness(settings.value(CFG_V1_LIGHT_INTENSITY, DEFAULT_LIGHT_BRIGHTNESS).toInt()); // from v1
                profileData->setIteration(settings.value(CFG_ITERATION_TIME, DEFAULT_ITERATION_TIME).toDouble());
                profileData->setDecorationPath(settings.value(CFG_DECORATION_PATH, DEFAULT_DECORATION_PATH).toString());
                profileData->setFont(settings.value(CFG_EMOJI_FONT, DEFAULT_EMOJI_FONT).toString());
                profileData->setCustomVertexShader(DEFAULT_CUSTOM_VERT);
                profileData->setCustomFragmentShader(DEFAULT_CUSTOM_FRAG);
            } else if ( version == 2 ) {
                int materialType = settings.value(CFG_MATERIAL_TYPE).toInt();
                profileData->setMaterialType(static_cast<MaterialType>(materialType));
                profileData->setBaseColor(settings.value(CFG_COLORS_BASE, DEFAULT_COLORS_BASE).toString());
                profileData->setBaseTexture(settings.value(CFG_BASE_TEXTURE, DEFAULT_BASE_TEXTURE).toString());
                profileData->setAmbientColor(settings.value(CFG_COLORS_AMBIENT, DEFAULT_COLORS_AMBIENT).toString());
                profileData->setLightColor(settings.value(CFG_COLORS_LIGHT, DEFAULT_COLORS_LIGHT).toString());

                // Principled Material
                profileData->setRoughness(settings.value(CFG_ROUGHNESS, DEFAULT_ROUGHNESS).toInt());
                profileData->setMetalness(settings.value(CFG_METALNESS, DEFAULT_METALNESS).toInt());
                int indexOfRefraction = settings.value(CFG_REFRACTION_TYPE, static_cast<int>(DEFAULT_REFRACTION_TYPE)).toInt();
                profileData->setIndexOfRefractionType(static_cast<IndexOfRefraction>(indexOfRefraction));
                profileData->setRefraction(settings.value(CFG_REFRACTION, DEFAULT_REFRACTION).toInt());

                // Specular Glossy Material
                profileData->setSpecularColor(settings.value(CFG_COLORS_SPECULAR, DEFAULT_COLORS_SPECULAR).toString());
                profileData->setGlossiness(settings.value(CFG_GLOSSINESS, DEFAULT_GLOSSINESS).toInt());

                profileData->setLightBrightness(settings.value(CFG_LIGHT_BRIGHTNESS, DEFAULT_LIGHT_BRIGHTNESS).toInt());
                profileData->setIteration(settings.value(CFG_ITERATION_TIME, DEFAULT_ITERATION_TIME).toDouble());
                profileData->setDecorationPath(settings.value(CFG_DECORATION_PATH, DEFAULT_DECORATION_PATH).toString());
                profileData->setFont(settings.value(CFG_EMOJI_FONT, DEFAULT_EMOJI_FONT).toString());
                profileData->setCustomVertexShader(settings.value(CFG_CUSTOM_VERT, DEFAULT_CUSTOM_VERT).toString());
                profileData->setCustomFragmentShader(settings.value(CFG_CUSTOM_FRAG, DEFAULT_CUSTOM_FRAG).toString());
            }

            ui->cboProfile->addItem(profileName);
            m_profiles.append(profileData);
        }
        settings.endArray();

        m_currentProfile = settings.value(CFG_CURRENT_PROFILE, DEFAULT_CURRENT_PROFILE).toInt();
    }

    ui->cboProfile->setCurrentIndex(m_currentProfile);

    populateCurrentProfileControls();

    // Twitch
    ui->lstExcludeChat->clear();
    QStringList excludeChatList = settings.value(CFG_EXCLUDE_CHAT, DEFAULT_EXCLUDE_CHAT).toStringList();
    excludeChatList.sort();
    ui->lstExcludeChat->addItems(excludeChatList);
    ui->edtClientId->setText(settings.value(CFG_CLIENT_ID, DEFAULT_CLIENT_ID).toString());

    const QStringList platforms = enabledChatPlatforms(settings);
    ui->chkTwitchEnabled->setChecked(platforms.contains("twitch"));
    ui->chkGamerfyEnabled->setChecked(platforms.contains("gamerfy"));
    ui->chkTikFinityEnabled->setChecked(platforms.contains("tikfinity"));
    ui->edtGamerfyKey->setText(settings.value(CFG_GAMERFY_OVERLAY_KEY).toString());
    loadLogSettings();
}

void SetupWidget::saveSettings()
{
    bool fontWarn = false;
    QSettings settings;
    settings.setValue(CFG_VERSION, CURRENT_SETTINGS_VERSION);
    settings.setValue(CFG_LANGUAGE, ui->cboLanguage->currentData());
    settings.setValue(CFG_CURRENT_PROFILE, m_currentProfile);
    settings.setValue(CFG_PROFILES_VERSION, CURRENT_PROFILES_VERSION);

    settings.beginWriteArray(CFG_PROFILES, m_profiles.size());
    for (qsizetype i = 0; i < m_profiles.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(CFG_MATERIAL_TYPE, static_cast<int>(m_profiles[i]->materialType()));
        settings.setValue(CFG_PROFILE_NAME, m_profiles[i]->profileName());
        settings.setValue(CFG_COLORS_BASE, m_profiles[i]->baseColor());
        settings.setValue(CFG_BASE_TEXTURE, m_profiles[i]->baseTexture());
        settings.setValue(CFG_COLORS_AMBIENT, m_profiles[i]->ambientColor());
        settings.setValue(CFG_COLORS_LIGHT, m_profiles[i]->lightColor());

        // Principled Material Properties
        settings.setValue(CFG_ROUGHNESS, m_profiles[i]->roughness());
        settings.setValue(CFG_METALNESS, m_profiles[i]->metalness());
        settings.setValue(CFG_REFRACTION_TYPE, static_cast<int>(m_profiles[i]->indexOfRefractionType()));
        settings.setValue(CFG_REFRACTION, m_profiles[i]->refraction());

        // Specular Glossy Material Properties
        settings.setValue(CFG_COLORS_SPECULAR, m_profiles[i]->specularColor());
        settings.setValue(CFG_GLOSSINESS, m_profiles[i]->glossiness());

        settings.setValue(CFG_LIGHT_BRIGHTNESS, m_profiles[i]->lightBrightness());
        settings.setValue(CFG_ITERATION_TIME, m_profiles[i]->iteration());
        settings.setValue(CFG_DECORATION_PATH, m_profiles[i]->decorationPath());
        settings.setValue(CFG_CUSTOM_VERT, m_profiles[i]->customVertexShader());
        settings.setValue(CFG_CUSTOM_FRAG, m_profiles[i]->customFragmentShader());

        QString newFont = m_profiles[i]->font();
        QString previousFont = settings.value(CFG_EMOJI_FONT, DEFAULT_EMOJI_FONT).toString();
        if (newFont != previousFont && newFont != DEFAULT_EMOJI_FONT) {
            fontWarn = true;
        }

        settings.setValue(CFG_EMOJI_FONT, newFont);
    }
    settings.endArray();

    if (fontWarn) {
        QMessageBox::warning(this, tr("Changing default font"),
                             tr("Changing default font is not advised. SVG Based fonts may not work correctly on Windows, and non-SVG Based fonts may also fail to render correctly on other platforms"));
    }

    // Twitch
    QStringList excludeChat;

    for (int i = 0; i < ui->lstExcludeChat->count(); ++i) {
        excludeChat << (ui->lstExcludeChat->item(i)->text());
    }

    excludeChat.removeDuplicates();

    settings.setValue(CFG_EXCLUDE_CHAT, excludeChat);

    QString clientId = ui->edtClientId->text();
    if (ui->chkTwitchEnabled->isChecked() && clientId.isEmpty()) {
        QMessageBox::warning(this, tr("Empty ClientId"), tr("Twitch Client Id is empty, you'll be not able to connect to your chat, use the Twitch Dev Console button to create a Client on Twitch."));
    }
    settings.setValue(CFG_CLIENT_ID, ui->edtClientId->text());

    QStringList platforms;
    if (ui->chkTwitchEnabled->isChecked())
        platforms.append("twitch");
    if (ui->chkGamerfyEnabled->isChecked())
        platforms.append("gamerfy");
    if (ui->chkTikFinityEnabled->isChecked())
        platforms.append("tikfinity");
    settings.setValue(CFG_CHAT_PLATFORMS, platforms);
    settings.remove(CFG_CHAT_PROVIDER);
    settings.setValue(CFG_GAMERFY_OVERLAY_KEY, ui->edtGamerfyKey->text().trimmed());
    saveLogSettings();

    ui->btnSaveSettings->setEnabled(false);
    m_shouldSave = false;

    QMessageBox::information(this, tr("Success"), tr("Settings saved successfully!"));
}

void SetupWidget::checkClose()
{
    if (m_shouldSave) {
        int ret = QMessageBox::question(this, tr("There are unsaved changes"),
                                        tr("Do you want to save changes before running?"),
                                        QMessageBox::Yes|QMessageBox::No|QMessageBox::Cancel,
                                        QMessageBox::Yes);

        if (ret == QMessageBox::Yes) {
            saveSettings();
        } else if (ret == QMessageBox::Cancel) {
            return;
        }
    }

    QSettings settings;

    QString clientId = settings.value(CFG_CLIENT_ID, DEFAULT_CLIENT_ID).toString();

    const QStringList platforms = enabledChatPlatforms(settings);
    const bool gamerfy = platforms.contains("gamerfy");
    if (gamerfy && !GamerfyChatReader::isValidOverlayToken(settings.value(CFG_GAMERFY_OVERLAY_KEY).toString())) {
        QMessageBox::critical(this, tr("Gamerfy overlay key"), tr("Enter your Gamerfy overlay key (gfo_…) from Live → Overlays and save the settings."));
        return;
    }
    if (platforms.contains("twitch") && clientId.isEmpty()) {
        QMessageBox::critical(this, tr("Empty ClientId"), tr("Twitch Client Id is empty, you'll be not able to connect to your chat, use the Twitch Dev Console button to create a Client on Twitch."));
        return;
    }

    this->setEnabled(false);

    // It's only safe to launch a new 3D Window when the previous one was destroyed
    connect(m_previewWindow, &QQuickView::destroyed, [=]() {
        AtsumariLauncher* launcher = new AtsumariLauncher;
        launcher->launch();
    });
    this->deleteLater();
}

void SetupWidget::selectColor(QString(ProfileData::*getter)() const, void (ProfileData::*setter)(const QString&), QFrame *frame)
{
    QString currentColor = (m_profiles[m_currentProfile]->*getter)();
    QColorDialog* dlg = new QColorDialog(QColor(currentColor), this);

    dlg->setWindowIcon(QIcon(":/appicon/atsumari.svg"));

    connect(dlg, &QColorDialog::colorSelected, this, [=](const QColor& color) {
        (m_profiles[m_currentProfile]->*setter)(color.name());
        frame->setStyleSheet("background-color: " + color.name() + ";");
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
        dlg->deleteLater();
    });

    dlg->open();
}

void SetupWidget::selectDecoration()
{
    QFileDialog* dlg = new QFileDialog(this, tr("Select decoration file"), QString(), tr("Image Files (*.svg *.png *.jpg *.bmp)"));

    dlg->setWindowIcon(QIcon(":/appicon/atsumari.svg"));

    connect(dlg, &QFileDialog::fileSelected, this, [=](const QString& file) {
        m_profiles[m_currentProfile]->setDecorationPath(file);
        ui->lblDecoration->setPixmap(QPixmap(file));
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
        runPreview();
        dlg->deleteLater();
    });

    dlg->open();
}

void SetupWidget::openDevConsole()
{
    QDesktopServices::openUrl(QUrl("https://dev.twitch.tv/console"));
}

void SetupWidget::resetAuth()
{
    QSettings settings;
    settings.setValue(CFG_TOKEN, "");

    QMessageBox::information(this, tr("Success"), tr("Authentication token has been reset! Twitch login will be required on next startup."));
}

void SetupWidget::setIcons()
{
#ifdef Q_OS_WIN
    const auto scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme == Qt::ColorScheme::Dark) {
        QIcon::setThemeName("breeze-dark");
    } else {
        QIcon::setThemeName("breeze");
    }
#endif
    ui->btnProfileActions->setIcon(QIcon::fromTheme("application-menu"));
    ui->btnSelectBaseColor->setIcon(QIcon::fromTheme("color-picker"));
    ui->btnSelectSpecular->setIcon(QIcon::fromTheme("color-picker"));
    ui->btnSelectAmbient->setIcon(QIcon::fromTheme("color-picker"));
    ui->btnSelectLight->setIcon(QIcon::fromTheme("color-picker"));
    ui->btnResetCommandColors->setIcon(QIcon::fromTheme("edit-undo"));
    ui->btnResetDecoration->setIcon(QIcon::fromTheme("edit-undo"));
    ui->btnSelectDecoration->setIcon(QIcon::fromTheme("document-open"));
    ui->btnResetBaseTexture->setIcon(QIcon::fromTheme("edit-undo"));
    ui->btnSelectBaseTexture->setIcon(QIcon::fromTheme("document-open"));
    ui->btnOpenCommunityShaders->setIcon(QIcon::fromTheme("document-open"));
    ui->btnAddExcludeChat->setIcon(QIcon::fromTheme("list-add"));
    ui->btnRemoveExcludeChat->setIcon(QIcon::fromTheme("list-remove"));
    ui->btnSaveSettings->setIcon(QIcon::fromTheme("document-save"));
    ui->btnClose->setIcon(QIcon::fromTheme("system-run"));
    ui->btnDevConsole->setIcon(QIcon::fromTheme("applications-development"));
    ui->btnForceAuth->setIcon(QIcon::fromTheme("security-high"));
    ui->btnAboutQt->setIcon(QIcon::fromTheme("help-about"));
    ui->tabWidget->setTabIcon(0, QIcon::fromTheme("configure"));
    ui->tabWidget->setTabIcon(1, QIcon::fromTheme("computer"));
    ui->tabWidget->setTabIcon(2, QIcon::fromTheme("dialog-messages"));
    ui->tabWidget->setTabIcon(3, QIcon::fromTheme("help-about"));
}

void SetupWidget::populateLanguages()
{
    ui->cboLanguage->clear();

    QList<QLocale> availableLocales = LocaleHelper::availableLocales();
    std::sort(availableLocales.begin(), availableLocales.end(), [=](QLocale l1, QLocale l2) {
        QString s1 = l1.nativeLanguageName();
        s1.front() = s1.front().toUpper();
        s1 = QString("%1 (%2)").arg(s1, l1.nativeTerritoryName());

        QString s2 = l2.nativeLanguageName();
        s2.front() = s2.front().toUpper();
        s2 = QString("%1 (%2)").arg(s2, l2.nativeTerritoryName());
        return s1 < s2;
    });

    for (const QLocale& l: availableLocales) {
        QString s = l.nativeLanguageName();
        s.front() = s.front().toUpper();
        s = QString("%1 (%2)").arg(s, l.nativeTerritoryName());
        ui->cboLanguage->addItem(s, l);
    }
}

void SetupWidget::populateMaterialTypes()
{
    ui->cboMaterialType->clear();
    ui->cboMaterialType->addItem(tr("Principled Material"), static_cast<int>(MaterialType::Principled));
    ui->cboMaterialType->addItem(tr("Specular Glossy Material"), static_cast<int>(MaterialType::SpecularGlossy));
    ui->cboMaterialType->addItem(tr("Custom Material"), static_cast<int>(MaterialType::Custom));
}

void SetupWidget::populateRefractionTypes()
{
    ui->cboRefraction->clear();
    ui->cboRefraction->addItem(tr("Custom"), static_cast<int>(IndexOfRefraction::Custom));
    ui->cboRefraction->addItem(tr("Air"), static_cast<int>(IndexOfRefraction::Air));
    ui->cboRefraction->addItem(tr("Water"), static_cast<int>(IndexOfRefraction::Water));
    ui->cboRefraction->addItem(tr("Glass"), static_cast<int>(IndexOfRefraction::Glass));
    ui->cboRefraction->addItem(tr("Sapphire"), static_cast<int>(IndexOfRefraction::Sapphire));
    ui->cboRefraction->addItem(tr("Diamond"), static_cast<int>(IndexOfRefraction::Diamond));
}

void SetupWidget::handleShaderReloadFailure(const QString &message)
{
    if (!m_waitingForShaderReloadError || m_shaderReloadErrorShown) {
        return;
    }

    m_shaderReloadErrorShown = true;
    m_waitingForShaderReloadError = false;
    ui->btnReloadShaders->setEnabled(true);

    QMessageBox::critical(this, tr("Shader reload failed"), message);
}

void SetupWidget::handleShaderCompilerMessage(const QString &message)
{
    if (!m_waitingForShaderReloadError) {
        return;
    }

    if (!message.contains("Failed to compile", Qt::CaseInsensitive)
        && !message.contains("QSpirvCompiler", Qt::CaseInsensitive)) {
        return;
    }

    handleShaderReloadFailure(message);
}

void SetupWidget::setupPreview()
{
    // Create QQuickView for preview using the same QML as standalone
    m_previewWindow = new QQuickView;
    m_previewWindow->setColor(Qt::black);
    m_previewWindow->setResizeMode(QQuickView::SizeRootObjectToView);

    connect(m_previewWindow, &QQuickWindow::sceneGraphError, this, [=](QQuickWindow::SceneGraphError, const QString &message) {
        handleShaderReloadFailure(message);
    });
    
    // Set the same QML source as standalone window
    m_previewWindow->setSource(QUrl("qrc:/main.qml"));
    
    // Add to preview group
    ui->grpPreview->layout()->addWidget(QWidget::createWindowContainer(m_previewWindow));
    m_previewWindow->show();
    
    // Get the root QML object for property updates
    m_previewRootItem = m_previewWindow->rootObject();
}

void SetupWidget::newProfile()
{
    const QString profileName = promptForUniqueProfileName(tr("New Profile"), tr("Profile"));
    if (profileName.isEmpty()) {
        return;
    }

    appendProfile(createDefaultProfile(profileName));
}

void SetupWidget::duplicateProfile()
{
    bool ok = true;
    QString profileName;
    QStringList existingProfiles;
    ProfileData* currentProfile = m_profiles[m_currentProfile];
    QString currentName = currentProfile->profileName();

    for (const ProfileData* pd: m_profiles) {
        existingProfiles << pd->profileName();
    }

    do {
        //: Note to translators: this refers to the action of copying/duplicating a profile
        profileName = QInputDialog::getText(this, tr("Duplicate Profile"),
                                            tr("Profile name:"), QLineEdit::Normal,
                                            tr("Copy of %1").arg(currentName), &ok);

        if (!ok) {
            return;
        }

        if (existingProfiles.contains(profileName)) {
            QMessageBox::critical(this, tr("Profile already exists!"), tr("A profile named '%1' already exists. Try a different name.").arg(profileName));
        }
    } while (existingProfiles.contains(profileName));

    ProfileData* profile = new ProfileData(*currentProfile);
    profile->setProfileName(profileName);

    m_profiles.append(profile);
    ui->cboProfile->addItem(profileName);
    ui->cboProfile->setCurrentIndex(ui->cboProfile->count() - 1);
    m_deleteProfileAction->setEnabled(true);

    m_shouldSave = true;
    ui->btnSaveSettings->setEnabled(true);
    runPreview();
}

void SetupWidget::renameProfile()
{
    bool ok = true;
    QString profileName;
    QStringList existingProfiles;
    ProfileData* currentProfile = m_profiles[m_currentProfile];
    QString currentName = currentProfile->profileName();

    for (const ProfileData* pd: m_profiles) {
        existingProfiles << pd->profileName();
    }

    do {
        profileName = QInputDialog::getText(this, tr("Rename Profile"),
                                            tr("Profile name:"), QLineEdit::Normal,
                                            currentName, &ok);

        if (!ok || (profileName == currentName)) {
            return;
        }

        if (existingProfiles.contains(profileName)) {
            QMessageBox::critical(this, tr("Profile already exists!"), tr("A profile named '%1' already exists. Try a different name.").arg(profileName));
        }
    } while (existingProfiles.contains(profileName));

    currentProfile->setProfileName(profileName);

    m_rebuildingCombo = true;
    ui->cboProfile->clear();
    for (const ProfileData* pd: m_profiles) {
        ui->cboProfile->addItem(pd->profileName());
    }
    ui->cboProfile->setCurrentIndex(m_currentProfile);
    m_rebuildingCombo = false;
    populateCurrentProfileControls();

    m_shouldSave = true;
    ui->btnSaveSettings->setEnabled(true);
    runPreview();
}

void SetupWidget::deleteProfile()
{
    if (m_profiles.size() == 1) {
        QMessageBox::critical(this, tr("Cannot delete profile"),
                              tr("Cannot delete the only remaining profile."));
        return;
    }

    ProfileData* currentProfile = m_profiles[m_currentProfile];
    QString currentName = currentProfile->profileName();

    int ret = QMessageBox::question(this, tr("Delete Profile"),
                                    tr("Are you sure you want to delete profile '%1'?").arg(currentName));

    if (ret == QMessageBox::Yes) {
        m_profiles.removeAt(m_currentProfile);
        delete currentProfile;
    }
    m_currentProfile = 0;

    if (m_profiles.size() == 1) {
        m_deleteProfileAction->setEnabled(false);
    }

    m_rebuildingCombo = true;
    ui->cboProfile->clear();
    for (const ProfileData* pd: m_profiles) {
        ui->cboProfile->addItem(pd->profileName());
    }
    m_rebuildingCombo = false;
    ui->cboProfile->setCurrentIndex(qMax(0, m_currentProfile - 1));
    populateCurrentProfileControls();

    m_shouldSave = true;
    ui->btnSaveSettings->setEnabled(true);
    runPreview();
}

void SetupWidget::createProfileMenus()
{
    // delete previous entries if not already deleted
    if (m_newProfileAction) {
        m_newProfileAction->deleteLater();
    }
    if (m_duplicateProfileAction) {
        m_duplicateProfileAction->deleteLater();
    }
    if (m_renameProfileAction) {
        m_renameProfileAction->deleteLater();
    }
    if (m_deleteProfileAction) {
        m_deleteProfileAction->deleteLater();
    }
    if (m_profileMenu) {
        m_profileMenu->deleteLater();
    }

    m_profileMenu = new QMenu(ui->btnProfileActions);
    m_newProfileAction = m_profileMenu->addAction(QIcon::fromTheme("document-new"), tr("New Profile..."));
    m_duplicateProfileAction = m_profileMenu->addAction(QIcon::fromTheme("document-new-from-template"), tr("Duplicate this profile..."));
    m_renameProfileAction = m_profileMenu->addAction(QIcon::fromTheme("document-edit"), tr("Rename this Profile"));
    m_deleteProfileAction = m_profileMenu->addAction(QIcon::fromTheme("edit-delete"), tr("Delete this Profile"));
    ui->btnProfileActions->setMenu(m_profileMenu);

    connect(m_newProfileAction, &QAction::triggered, this, &SetupWidget::newProfile);
    connect(m_duplicateProfileAction, &QAction::triggered, this, &SetupWidget::duplicateProfile);
    connect(m_renameProfileAction, &QAction::triggered, this, &SetupWidget::renameProfile);
    connect(m_deleteProfileAction, &QAction::triggered, this, &SetupWidget::deleteProfile);

    if (m_profiles.size() == 1) {
        m_deleteProfileAction->setEnabled(false);
    }
}

void SetupWidget::populateCurrentProfileControls()
{
    if (m_rebuildingCombo) {
        return;
    }

    m_currentProfile = qMax(0, ui->cboProfile->currentIndex());

    const ProfileData* p = m_profiles[m_currentProfile];

    ui->cboMaterialType->setCurrentIndex(static_cast<int>(p->materialType()));

    // Initialize GroupBox visibility based on material type
    ui->grpPrincipled->setVisible(p->materialType() == MaterialType::Principled);
    ui->grpSpecularGlossy->setVisible(p->materialType() == MaterialType::SpecularGlossy);
    ui->grpCustomMaterial->setVisible(p->materialType() == MaterialType::Custom);

    {
        QSignalBlocker b1(ui->txtVertexShader);
        QSignalBlocker b2(ui->txtFragmentShader);
        ui->txtVertexShader->setPlainText(p->customVertexShader());
        ui->txtFragmentShader->setPlainText(p->customFragmentShader());
    }
    ui->btnReloadShaders->setEnabled(false);

    ui->frmBaseColor->setStyleSheet(QString("background-color: %1;").arg(p->baseColor()));
    ui->frmAmbientColor->setStyleSheet(QString("background-color: %1;").arg(p->ambientColor()));
    ui->frmLightColor->setStyleSheet(QString("background-color: %1;").arg(p->lightColor()));
    ui->frmSpecularColor->setStyleSheet(QString("background-color: %1;").arg(p->specularColor()));

    ui->sldRoughness->setValue(p->roughness());
    ui->spnRoughness->setValue(p->roughness() / 100.0);
    ui->sldMetalness->setValue(p->metalness());
    ui->spnMetalness->setValue(p->metalness() / 100.0);
    ui->cboRefraction->setCurrentIndex(static_cast<int>(p->indexOfRefractionType()));
    ui->sldRefraction->setEnabled(p->indexOfRefractionType() == IndexOfRefraction::Custom);
    ui->spnRefraction->setEnabled(p->indexOfRefractionType() == IndexOfRefraction::Custom);
    ui->sldRefraction->setValue(p->refraction());
    ui->spnRefraction->setValue(p->refraction() / 100.0);

    ui->sldGlossiness->setValue(p->glossiness());
    ui->spnGlossiness->setValue(p->glossiness() / 100.0);

    ui->sldLightBrightness->setValue(p->lightBrightness());
    ui->spnLightBrightness->setValue(p->lightBrightness() / 100.0);
    ui->spnIteration->setValue(p->iteration());
    ui->lblDecoration->setPixmap(p->decorationPath());
    ui->lblBaseTexture->setPixmap(p->baseTexture());
    ui->cboEmojiFont->setCurrentFont(QFont(p->font(), -1));
}

void SetupWidget::closeEvent(QCloseEvent *event)
{
    if (m_shouldSave) {
        int ret = QMessageBox::question(this, tr("There are unsaved changes"),
                                        tr("Do you want to save changes before closing?"),
                                        QMessageBox::Yes|QMessageBox::No|QMessageBox::Cancel,
                                        QMessageBox::Cancel);

        if (ret == QMessageBox::No) {
            event->accept();
        } else if (ret == QMessageBox::Yes) {
            saveSettings();
            event->accept();
        } else {
            event->ignore();
            return;
        }
    }

    qGuiApp->quit();
}

void SetupWidget::aboutQt()
{
    QMessageBox::aboutQt(this, tr("About Qt"));
}

void SetupWidget::addToExcludeList()
{
    QString userName = ui->edtExcludeChat->text();
    if (userName.startsWith("@")) {
        userName = userName.mid(1);
    }
    userName = userName.toLower();

    ui->lstExcludeChat->addItem(userName);
    ui->edtExcludeChat->clear();

    m_shouldSave = true;
    ui->btnSaveSettings->setEnabled(true);
}

void SetupWidget::removeFromExcludeList()
{
    QListWidgetItem* item = ui->lstExcludeChat->currentItem();
    if (item) {
        delete ui->lstExcludeChat->takeItem(ui->lstExcludeChat->row(item));

        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
    }
}

void SetupWidget::loadLogSettings()
{
    QSettings settings;
    migrateLogCommands(settings);
    const QStringList cols = migrateLogColumns(settings);

    ui->chkPlatform->setChecked(cols.contains("Platform"));
    ui->chkDirection->setChecked(cols.contains("Direction"));
    ui->chkSource->setChecked(cols.contains("Source"));
    ui->chkTimestamp->setChecked(cols.contains("Timestamp"));
    ui->chkCommand->setChecked(cols.contains("Command"));
    ui->chkSender->setChecked(cols.contains("Sender"));
    ui->chkMessage->setChecked(cols.contains("Message"));
    ui->chkTags->setChecked(cols.contains("Tags"));
    ui->chkEmotes->setChecked(cols.contains("Emotes"));

    ui->chkLogAutosaveEnabled->setChecked(settings.value(CFG_LOG_AUTOSAVE_ENABLED, DEFAULT_LOG_AUTOSAVE_ENABLED).toBool());
    ui->edtLogAutosaveDirectory->setText(settings.value(CFG_LOG_AUTOSAVE_DIRECTORY, defaultLogAutosaveDirectory()).toString());
    ui->edtLogAutosavePattern->setText(settings.value(CFG_LOG_AUTOSAVE_NAME_PATTERN, DEFAULT_LOG_AUTOSAVE_NAME_PATTERN).toString());

    auto applyAutosaveEnabled = [=]() {
        const bool enabled = ui->chkLogAutosaveEnabled->isChecked();
        ui->lblLogAutosaveDirectory->setEnabled(enabled);
        ui->edtLogAutosaveDirectory->setEnabled(enabled);
        ui->btnLogAutosaveBrowseDir->setEnabled(enabled);
        ui->lblLogAutosavePattern->setEnabled(enabled);
        ui->edtLogAutosavePattern->setEnabled(enabled);
    };
    applyAutosaveEnabled();

    ui->tblCommandColors->setColumnCount(4);
    ui->tblCommandColors->setHorizontalHeaderLabels(QStringList() << tr("Command") << tr("Show") << tr("Foreground") << tr("Background"));
    QStringList cmds = DEFAULT_LOG_COMMANDS;
    QStringList hidden = settings.value(CFG_LOG_HIDE_CMDS, DEFAULT_LOG_HIDE_CMDS).toStringList();
    ui->tblCommandColors->setRowCount(cmds.size());
    for (int i = 0; i < cmds.size(); ++i) {
        QString cmd = cmds.at(i);
        settings.beginGroup(QStringLiteral("log/colors/%1").arg(cmd));
        const auto defaults = defaultCommandColors(cmd);
        QColor fg = settings.value("fg", defaults.first).value<QColor>();
        QColor bg = settings.value("bg", defaults.second).value<QColor>();
        settings.endGroup();

        QTableWidgetItem* cmdItem = new QTableWidgetItem(cmd);
        cmdItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        ui->tblCommandColors->setItem(i, 0, cmdItem);

        QTableWidgetItem* showItem = new QTableWidgetItem();
        showItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        showItem->setCheckState(hidden.contains(cmd) ? Qt::Unchecked : Qt::Checked);
        ui->tblCommandColors->setItem(i, 1, showItem);

        QTableWidgetItem* fgItem = new QTableWidgetItem(fg.name());
        fgItem->setForeground(fg);
        fgItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        ui->tblCommandColors->setItem(i, 2, fgItem);

        QTableWidgetItem* bgItem = new QTableWidgetItem(bg.name());
        bgItem->setBackground(bg);
        bgItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        ui->tblCommandColors->setItem(i, 3, bgItem);
    }

    connect(ui->tblCommandColors, &QTableWidget::itemDoubleClicked, this, [=](QTableWidgetItem* item) {
        QColor initial;
        if (item->column() == 2)
            initial = item->foreground().color();
        else if (item->column() == 3)
            initial = item->background().color();
        else
            return;
        QColor c = QColorDialog::getColor(initial, this, tr("Select color"));
        if (!c.isValid()) return;
        if (item->column() == 2) {
            item->setForeground(c);
            item->setText(c.name());
        } else {
            item->setBackground(c);
            item->setText(c.name());
        }
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
    });

    auto markDirty = [=]() {
        m_shouldSave = true;
        ui->btnSaveSettings->setEnabled(true);
    };

    connect(ui->tblCommandColors, &QTableWidget::itemChanged, this, [=](QTableWidgetItem* item) {
        if (item->column() == 1)
            markDirty();
    });

    connect(ui->chkPlatform, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkDirection, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkSource, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkTimestamp, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkCommand, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkSender, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkMessage, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkTags, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkEmotes, &QCheckBox::checkStateChanged, this, markDirty);
    connect(ui->chkLogAutosaveEnabled, &QCheckBox::checkStateChanged, this, [=]() {
        applyAutosaveEnabled();
        markDirty();
    });
    connect(ui->edtLogAutosaveDirectory, &QLineEdit::textChanged, this, [=]() {
        markDirty();
    });
    connect(ui->edtLogAutosavePattern, &QLineEdit::textChanged, this, [=]() {
        markDirty();
    });
    connect(ui->btnLogAutosaveBrowseDir, &QPushButton::clicked, this, [=]() {
        QString path = QFileDialog::getExistingDirectory(this, tr("Select auto-save directory"), ui->edtLogAutosaveDirectory->text());
        if (!path.isEmpty()) {
            ui->edtLogAutosaveDirectory->setText(path);
            markDirty();
        }
    });
    connect(ui->btnResetCommandColors, &QPushButton::clicked, this, [=]() {
        for (int r = 0; r < ui->tblCommandColors->rowCount(); ++r) {
            QString cmd = ui->tblCommandColors->item(r,0)->text();
            const auto defaults = defaultCommandColors(cmd);
            QTableWidgetItem* fgItem = ui->tblCommandColors->item(r,2);
            QTableWidgetItem* bgItem = ui->tblCommandColors->item(r,3);
            fgItem->setForeground(defaults.first);
            fgItem->setText(defaults.first.name());
            bgItem->setBackground(defaults.second);
            bgItem->setText(defaults.second.name());
        }
        markDirty();
    });
}

void SetupWidget::saveLogSettings()
{
    QSettings settings;
    QStringList cols;
    if (ui->chkPlatform->isChecked()) cols << "Platform";
    if (ui->chkDirection->isChecked()) cols << "Direction";
    if (ui->chkSource->isChecked()) cols << "Source";
    if (ui->chkTimestamp->isChecked()) cols << "Timestamp";
    if (ui->chkCommand->isChecked()) cols << "Command";
    if (ui->chkSender->isChecked()) cols << "Sender";
    if (ui->chkMessage->isChecked()) cols << "Message";
    if (ui->chkTags->isChecked()) cols << "Tags";
    if (ui->chkEmotes->isChecked()) cols << "Emotes";
    settings.setValue(CFG_LOG_COLUMNS, cols);
    settings.setValue(CFG_LOG_SOURCE_MIGRATED, true);

    settings.beginGroup("log/colors");
    settings.remove("");
    QStringList hidden;
    for (int r = 0; r < ui->tblCommandColors->rowCount(); ++r) {
        QString cmd = ui->tblCommandColors->item(r,0)->text();
        bool show = ui->tblCommandColors->item(r,1)->checkState() == Qt::Checked;
        if (!show)
            hidden << cmd;
        QColor fg = ui->tblCommandColors->item(r,2)->foreground().color();
        QColor bg = ui->tblCommandColors->item(r,3)->background().color();
        settings.beginGroup(cmd);
        settings.setValue("fg", fg);
        settings.setValue("bg", bg);
        settings.endGroup();
    }
    settings.endGroup();
    settings.setValue(CFG_LOG_HIDE_CMDS, hidden);

    settings.setValue(CFG_LOG_AUTOSAVE_ENABLED, ui->chkLogAutosaveEnabled->isChecked());
    settings.remove(QStringLiteral("log/autosave/period_minutes"));
    settings.setValue(CFG_LOG_AUTOSAVE_DIRECTORY, ui->edtLogAutosaveDirectory->text().trimmed());
    settings.setValue(CFG_LOG_AUTOSAVE_NAME_PATTERN, ui->edtLogAutosavePattern->text().trimmed());
}

void SetupWidget::checkForUpdates()
{
    QNetworkAccessManager* manager = new QNetworkAccessManager(this);
    QNetworkRequest request(QUrl("https://api.github.com/repos/xiluembo/atsumari/releases/latest"));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Atsumari"));
    QNetworkReply* reply = manager->get(request);

    connect(reply, &QNetworkReply::finished, this, [reply, this]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;

        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        const QString tag = doc.object().value(QStringLiteral("tag_name")).toString();
        QString latest = tag.startsWith('v') ? tag.mid(1) : tag;
        const QString current = QCoreApplication::applicationVersion();

        if (QVersionNumber::fromString(latest) > QVersionNumber::fromString(current)) {
            const auto res = QMessageBox::question(this,
                                                   tr("New release available"),
                                                   tr("Version %1 is available. Open download page?").arg(latest));
            if (res == QMessageBox::Yes) {
                QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/xiluembo/atsumari/releases/latest")));
            }
        }
    });
}

void SetupWidget::checkCommunityShadersRelease()
{
    if (m_communityReleaseLoader) {
        m_communityReleaseLoader->fetchLatestRelease();
    }
}

void SetupWidget::updateCommunityShadersStatusLabel()
{
    const QString latestRelease = m_latestCommunityRelease.tag.isEmpty()
        ? QStringLiteral("-")
        : m_latestCommunityRelease.tag;

    QSettings settings;
    const QString lastSeenRelease = settings.value(CFG_COMMUNITY_SHADERS_LAST_SEEN_RELEASE).toString();
    if (!m_latestCommunityRelease.tag.isEmpty() && m_latestCommunityRelease.tag != lastSeenRelease) {
        ui->lblNewShadersAvailable->setText(tr("New Packs Available: %1").arg(latestRelease));
        ui->lblNewShadersAvailable->setStyleSheet(QStringLiteral("color: #2e7d32; font-weight: 600;"));
    } else {
        ui->lblNewShadersAvailable->setText(tr("Latest Packs: %1").arg(latestRelease));
        ui->lblNewShadersAvailable->setStyleSheet(QString());
    }
}

void SetupWidget::openCommunityShadersDialog()
{
    if (!m_latestCommunityRelease.tag.isEmpty()) {
        markCommunityShadersReleaseAsSeen(m_latestCommunityRelease.tag);
    }

    CommunityShadersDialog dialog(
        ui->cboLanguage->currentData().toLocale(),
        m_latestCommunityRelease,
        [this](const CommunityShaderPack& pack) {
            applyCommunityShaderPackToCurrentProfile(pack);
        },
        [this](const CommunityShaderPack& pack) {
            createProfileFromCommunityShaderPack(pack);
        },
        [this](const QString& releaseTag) {
            markCommunityShadersReleaseAsSeen(releaseTag);
        },
        this);
    dialog.exec();
}

void SetupWidget::markCommunityShadersReleaseAsSeen(const QString& releaseTag)
{
    if (releaseTag.isEmpty()) {
        return;
    }

    QSettings settings;
    settings.setValue(CFG_COMMUNITY_SHADERS_LAST_SEEN_RELEASE, releaseTag);
    m_latestCommunityRelease.tag = releaseTag;
    updateCommunityShadersStatusLabel();
}

QString SetupWidget::promptForUniqueProfileName(const QString& title, const QString& suggestedName)
{
    bool ok = true;
    QString profileName;
    QStringList existingProfiles;

    for (const ProfileData* pd : std::as_const(m_profiles)) {
        existingProfiles << pd->profileName();
    }

    do {
        profileName = QInputDialog::getText(this,
                                            title,
                                            tr("Profile name:"),
                                            QLineEdit::Normal,
                                            suggestedName,
                                            &ok);

        if (!ok) {
            return QString();
        }

        if (existingProfiles.contains(profileName)) {
            QMessageBox::critical(this,
                                  tr("Profile already exists!"),
                                  tr("A profile named '%1' already exists. Try a different name.").arg(profileName));
        }
    } while (existingProfiles.contains(profileName));

    return profileName;
}

ProfileData* SetupWidget::createDefaultProfile(const QString& profileName) const
{
    ProfileData* profile = new ProfileData;
    profile->setProfileName(profileName);
    profile->setMaterialType(DEFAULT_MATERIAL_TYPE);
    profile->setBaseColor(DEFAULT_COLORS_BASE);
    profile->setBaseTexture(DEFAULT_BASE_TEXTURE);
    profile->setAmbientColor(DEFAULT_COLORS_AMBIENT);
    profile->setLightColor(DEFAULT_COLORS_LIGHT);
    profile->setRoughness(DEFAULT_ROUGHNESS);
    profile->setMetalness(DEFAULT_METALNESS);
    profile->setIndexOfRefractionType(DEFAULT_REFRACTION_TYPE);
    profile->setRefraction(DEFAULT_REFRACTION);
    profile->setSpecularColor(DEFAULT_COLORS_SPECULAR);
    profile->setGlossiness(DEFAULT_GLOSSINESS);
    profile->setCustomVertexShader(DEFAULT_CUSTOM_VERT);
    profile->setCustomFragmentShader(DEFAULT_CUSTOM_FRAG);
    profile->setDecorationPath(DEFAULT_DECORATION_PATH);
    profile->setLightBrightness(DEFAULT_LIGHT_BRIGHTNESS);
    profile->setIteration(DEFAULT_ITERATION_TIME);
    profile->setFont(DEFAULT_EMOJI_FONT);
    return profile;
}

void SetupWidget::appendProfile(ProfileData* profile)
{
    if (!profile) {
        return;
    }

    m_profiles.append(profile);
    ui->cboProfile->addItem(profile->profileName());
    ui->cboProfile->setCurrentIndex(ui->cboProfile->count() - 1);
    m_deleteProfileAction->setEnabled(true);

    m_shouldSave = true;
    ui->btnSaveSettings->setEnabled(true);
    runPreview();
}

void SetupWidget::applyCommunityShaderPackToCurrentProfile(const CommunityShaderPack& pack)
{
    ProfileData* profile = m_profiles[m_currentProfile];
    profile->setMaterialType(MaterialType::Custom);
    profile->setCustomVertexShader(pack.vertexShaderSource);
    profile->setCustomFragmentShader(pack.fragmentShaderSource);

    populateCurrentProfileControls();
    ui->btnReloadShaders->setEnabled(false);

    m_shouldSave = true;
    ui->btnSaveSettings->setEnabled(true);
    runPreview();
}

void SetupWidget::createProfileFromCommunityShaderPack(const CommunityShaderPack& pack)
{
    const QString profileName = promptForUniqueProfileName(tr("New Profile"), pack.name);
    if (profileName.isEmpty()) {
        return;
    }

    ProfileData* profile = createDefaultProfile(profileName);
    profile->setMaterialType(MaterialType::Custom);
    profile->setCustomVertexShader(pack.vertexShaderSource);
    profile->setCustomFragmentShader(pack.fragmentShaderSource);
    appendProfile(profile);
}
