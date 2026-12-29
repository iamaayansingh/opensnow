#include "controlwindow.h"
#include "windcompass.h"

#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QApplication>
#include <QCloseEvent>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QMenu>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

namespace
{
QString cardinalFromDeg(double deg)
{
    static const char *dirs[] = {"E", "SE", "S", "SW", "W", "NW", "N", "NE"};
    int idx = static_cast<int>(std::round(deg / 45.0)) % 8;
    return QString::fromLatin1(dirs[idx]);
}
} // namespace

ControlWindow::ControlWindow(QWidget *parent)
    : QWidget(parent)
{
    setWindowTitle(QStringLiteral("OpenSnow Manager"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/opensnow.svg")));
    setWindowFlags(Qt::Window | Qt::WindowStaysOnTopHint);
    setFixedWidth(400);

    setupUi();
    setupTray();
    loadSavedSettings();
}

void ControlWindow::setupUi()
{
    setStyleSheet(QStringLiteral(R"(
        QWidget {
            background-color: #0f1b2a;
            color: #e9f3ff;
            font-family: "Noto Sans", sans-serif;
            font-size: 12px;
        }
        QFrame#Card {
            background-color: #16263a;
            border: 1px solid #284261;
            border-radius: 10px;
        }
        QPushButton {
            background-color: #213854;
            border: 1px solid #355880;
            border-radius: 7px;
            padding: 6px 11px;
            font-weight: 600;
        }
        QPushButton:hover {
            background-color: #2a476a;
            border-color: #5ea8f0;
        }
        QPushButton:checked, QPushButton#PrimaryBtn {
            background-color: #1e6fb8;
            border-color: #4aa3f5;
            color: #ffffff;
        }
        QPushButton#PrimaryBtn:hover {
            background-color: #2682d4;
        }
        QPushButton#QuitBtn {
            background-color: #4a2029;
            border-color: #7c3543;
            color: #ffdbe1;
        }
        QPushButton#QuitBtn:hover {
            background-color: #692b38;
        }
        QSlider::groove:horizontal {
            height: 6px;
            background: #0b1420;
            border-radius: 3px;
        }
        QSlider::handle:horizontal {
            width: 15px;
            height: 15px;
            margin: -5px 0;
            border-radius: 7px;
            background: #6bc0ff;
            border: 2px solid #ffffff;
        }
        QSlider::sub-page:horizontal {
            background: #3a8ee0;
            border-radius: 3px;
        }
        QCheckBox {
            spacing: 8px;
        }
        QCheckBox::indicator {
            width: 16px;
            height: 16px;
            border-radius: 4px;
            border: 1px solid #4873a0;
            background: #0d1826;
        }
        QCheckBox::indicator:checked {
            background: #3a94eb;
            border-color: #84c8ff;
        }
    )"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(9);

    // Header
    auto *header = new QHBoxLayout();
    auto *titleBox = new QVBoxLayout();
    titleBox->setSpacing(1);
    auto *title = new QLabel(QStringLiteral("OpenSnow Manager"));
    title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #ffffff;"));
    m_statusLabel = new QLabel(QStringLiteral("Snowfall Active"));
    m_statusLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: #8ec5ff;"));
    titleBox->addWidget(title);
    titleBox->addWidget(m_statusLabel);

    m_toggleSnowBtn = new QPushButton(QStringLiteral("Pause Snow"));
    m_toggleSnowBtn->setObjectName(QStringLiteral("PrimaryBtn"));
    connect(m_toggleSnowBtn, &QPushButton::clicked, this, &ControlWindow::toggleSnow);

    header->addLayout(titleBox, 1);
    header->addWidget(m_toggleSnowBtn);
    root->addLayout(header);

    m_cacheWarningLabel = new QLabel();
    m_cacheWarningLabel->setWordWrap(true);
    m_cacheWarningLabel->setVisible(false);
    m_cacheWarningLabel->setStyleSheet(QStringLiteral(
        "background-color: #3d2c10; border: 1px solid #b58328; border-radius: 7px; padding: 7px; color: #ffe4a3; font-size: 11px;"));
    root->addWidget(m_cacheWarningLabel);

    // Flow Direction & Gravity Card
    auto *flowCard = new QFrame();
    flowCard->setObjectName(QStringLiteral("Card"));
    auto *flowLayout = new QVBoxLayout(flowCard);
    flowLayout->setContentsMargins(10, 9, 10, 9);
    flowLayout->setSpacing(7);

    auto *flowHeader = new QHBoxLayout();
    auto *flowTitle = new QLabel(QStringLiteral("Flow Direction"));
    flowTitle->setStyleSheet(QStringLiteral("font-weight: 700;"));
    flowHeader->addWidget(flowTitle);
    flowHeader->addStretch();
    flowLayout->addLayout(flowHeader);

    auto *flowBtns = new QHBoxLayout();
    m_flowDownBtn = new QPushButton(QStringLiteral("Top → Bottom"));
    m_flowDownBtn->setCheckable(true);
    m_flowDownBtn->setChecked(true);
    m_flowUpBtn = new QPushButton(QStringLiteral("Bottom → Top"));
    m_flowUpBtn->setCheckable(true);

    connect(m_flowDownBtn, &QPushButton::clicked, this, [this]() {
        m_flowDirection = 1;
        m_flowDownBtn->setChecked(true);
        m_flowUpBtn->setChecked(false);
        callEffectMethod(QStringLiteral("setFlowDirection"), {1});
        saveSettings();
    });
    connect(m_flowUpBtn, &QPushButton::clicked, this, [this]() {
        m_flowDirection = -1;
        m_flowDownBtn->setChecked(false);
        m_flowUpBtn->setChecked(true);
        callEffectMethod(QStringLiteral("setFlowDirection"), {-1});
        saveSettings();
    });

    flowBtns->addWidget(m_flowDownBtn, 1);
    flowBtns->addWidget(m_flowUpBtn, 1);
    flowLayout->addLayout(flowBtns);

    auto *fallRow = new QHBoxLayout();
    fallRow->addWidget(new QLabel(QStringLiteral("Flow Speed")));
    m_fallSpeedSlider = new QSlider(Qt::Horizontal);
    m_fallSpeedSlider->setRange(20, 300);
    m_fallSpeedSlider->setValue(95);
    m_fallSpeedVal = new QLabel(QStringLiteral("95 px/s"));
    m_fallSpeedVal->setMinimumWidth(52);
    m_fallSpeedVal->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    fallRow->addWidget(m_fallSpeedSlider, 1);
    fallRow->addWidget(m_fallSpeedVal);
    flowLayout->addLayout(fallRow);

    connect(m_fallSpeedSlider, &QSlider::valueChanged, this, [this](int val) {
        m_fallSpeedVal->setText(QString::number(val) + QStringLiteral(" px/s"));
        callEffectMethod(QStringLiteral("setFallSpeed"), {static_cast<double>(val)});
        saveSettings();
    });

    root->addWidget(flowCard);

    // Wind card
    auto *windCard = new QFrame();
    windCard->setObjectName(QStringLiteral("Card"));
    auto *windLayout = new QHBoxLayout(windCard);
    windLayout->setContentsMargins(10, 10, 10, 10);
    windLayout->setSpacing(12);

    m_compass = new WindCompass();
    windLayout->addWidget(m_compass);

    auto *windRight = new QVBoxLayout();
    auto *wHeader = new QHBoxLayout();
    auto *wTitle = new QLabel(QStringLiteral("Wind"));
    wTitle->setStyleSheet(QStringLiteral("font-weight: 700;"));
    m_windDirLabel = new QLabel(QStringLiteral("15° (E)"));
    m_windDirLabel->setStyleSheet(QStringLiteral("color: #9dd0ff;"));
    wHeader->addWidget(wTitle);
    wHeader->addStretch();
    wHeader->addWidget(m_windDirLabel);
    windRight->addLayout(wHeader);

    auto *wSpeedRow = new QHBoxLayout();
    wSpeedRow->addWidget(new QLabel(QStringLiteral("Wind Speed")));
    m_windSpeedVal = new QLabel(QStringLiteral("35"));
    wSpeedRow->addStretch();
    wSpeedRow->addWidget(m_windSpeedVal);
    windRight->addLayout(wSpeedRow);

    m_windSpeedSlider = new QSlider(Qt::Horizontal);
    m_windSpeedSlider->setRange(0, 300);
    m_windSpeedSlider->setValue(35);
    windRight->addWidget(m_windSpeedSlider);

    auto *presetRow = new QHBoxLayout();
    auto addPreset = [&](const QString &label, int spd, double deg) {
        auto *btn = new QPushButton(label);
        btn->setStyleSheet(QStringLiteral("padding: 3px 6px; font-size: 10px;"));
        connect(btn, &QPushButton::clicked, this, [this, spd, deg]() {
            m_windSpeedSlider->setValue(spd);
            m_compass->setAngleDegrees(deg);
            m_windDirLabel->setText(QStringLiteral("%1° (%2)").arg(qRound(deg)).arg(cardinalFromDeg(deg)));
            callEffectMethod(QStringLiteral("setWindDirection"), {deg});
            saveSettings();
        });
        presetRow->addWidget(btn);
    };
    addPreset(QStringLiteral("Calm"), 10, 90.0);
    addPreset(QStringLiteral("→ Breeze"), 55, 15.0);
    addPreset(QStringLiteral("← Gale"), 160, 175.0);
    addPreset(QStringLiteral("Storm"), 240, 25.0);
    windRight->addLayout(presetRow);

    windLayout->addLayout(windRight, 1);
    root->addWidget(windCard);

    connect(m_compass, &WindCompass::angleChanged, this, [this](double deg) {
        m_windDirLabel->setText(QStringLiteral("%1° (%2)").arg(qRound(deg)).arg(cardinalFromDeg(deg)));
        callEffectMethod(QStringLiteral("setWindDirection"), {deg});
        saveSettings();
    });
    connect(m_windSpeedSlider, &QSlider::valueChanged, this, [this](int val) {
        m_windSpeedVal->setText(QString::number(val));
        callEffectMethod(QStringLiteral("setWindSpeed"), {static_cast<double>(val)});
        saveSettings();
    });

    // Snow Physics Sliders Card
    auto *physCard = new QFrame();
    physCard->setObjectName(QStringLiteral("Card"));
    auto *physGrid = new QGridLayout(physCard);
    physGrid->setContentsMargins(10, 9, 10, 9);
    physGrid->setVerticalSpacing(6);
    physGrid->setHorizontalSpacing(10);

    auto addSliderRow = [&](int row, const QString &name, int minV, int maxV, int initV,
                            QSlider *&sliderOut, QLabel *&valOut) {
        physGrid->addWidget(new QLabel(name), row, 0);
        sliderOut = new QSlider(Qt::Horizontal);
        sliderOut->setRange(minV, maxV);
        sliderOut->setValue(initV);
        valOut = new QLabel(QString::number(initV));
        valOut->setMinimumWidth(38);
        valOut->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        physGrid->addWidget(sliderOut, row, 1);
        physGrid->addWidget(valOut, row, 2);
    };

    addSliderRow(0, QStringLiteral("Density"), 10, 100, 55, m_densitySlider, m_densityVal);
    addSliderRow(1, QStringLiteral("Flake Size"), 50, 220, 100, m_sizeSlider, m_sizeVal);
    addSliderRow(2, QStringLiteral("Melt Speed"), 0, 100, 15, m_meltSlider, m_meltVal);
    addSliderRow(3, QStringLiteral("Cursor Wake"), 0, 200, 100, m_wakeSlider, m_wakeVal);

    connect(m_densitySlider, &QSlider::valueChanged, this, [this](int v) {
        m_densityVal->setText(QString::number(v) + QStringLiteral("%"));
        callEffectMethod(QStringLiteral("setDensity"), {v / 100.0});
        saveSettings();
    });
    connect(m_sizeSlider, &QSlider::valueChanged, this, [this](int v) {
        m_sizeVal->setText(QString::number(v / 100.0, 'f', 1) + QStringLiteral("x"));
        callEffectMethod(QStringLiteral("setFlakeSize"), {v / 100.0});
        saveSettings();
    });
    connect(m_meltSlider, &QSlider::valueChanged, this, [this](int v) {
        m_meltVal->setText(QString::number(v) + QStringLiteral("%"));
        callEffectMethod(QStringLiteral("setMeltRate"), {v / 100.0});
        saveSettings();
    });
    connect(m_wakeSlider, &QSlider::valueChanged, this, [this](int v) {
        m_wakeVal->setText(QString::number(v / 100.0, 'f', 1) + QStringLiteral("x"));
        callEffectMethod(QStringLiteral("setCursorWake"), {v / 100.0});
        saveSettings();
    });

    root->addWidget(physCard);

    // Toggles Card
    auto *optCard = new QFrame();
    optCard->setObjectName(QStringLiteral("Card"));
    auto *optLayout = new QVBoxLayout(optCard);
    optLayout->setContentsMargins(10, 9, 10, 9);
    optLayout->setSpacing(6);

    m_depth3DCheck = new QCheckBox(QStringLiteral("3D Depth (snow behind & in front of windows)"));
    m_depth3DCheck->setChecked(true);
    m_dockSidesCheck = new QCheckBox(QStringLiteral("Collect snow on dock sides (off = Void)"));
    m_dockSidesCheck->setChecked(true);
    m_sculptCheck = new QCheckBox(QStringLiteral("Sculpt Mode (or hold Right Alt to grab & roll snow)"));
    m_sculptCheck->setChecked(false);
    m_reduceWinSnowCheck = new QCheckBox(QStringLiteral("Reduce window snow (~10–20%, especially focused)"));
    m_reduceWinSnowCheck->setChecked(false);
    m_ignoreWinSnowCheck = new QCheckBox(QStringLiteral("Ignore window snow (hide snow in focused window)"));
    m_ignoreWinSnowCheck->setChecked(false);
    m_cancelBottomSnowCheck = new QCheckBox(QStringLiteral("Cancel bottom snow piling up"));
    m_cancelBottomSnowCheck->setChecked(false);
    m_cancelBottomSnowCheck->setStyleSheet(QStringLiteral("padding-left: 20px; color: #b8dcff;"));
    m_cancelBottomSnowCheck->setVisible(false);

    connect(m_depth3DCheck, &QCheckBox::toggled, this, [this](bool on) {
        callEffectMethod(QStringLiteral("setDepth3D"), {on});
        saveSettings();
    });
    connect(m_dockSidesCheck, &QCheckBox::toggled, this, [this](bool on) {
        callEffectMethod(QStringLiteral("setCollectDockSides"), {on});
        saveSettings();
    });
    connect(m_sculptCheck, &QCheckBox::toggled, this, [this](bool on) {
        callEffectMethod(QStringLiteral("setSculptMode"), {on});
        if (m_traySculptAction) {
            m_traySculptAction->setChecked(on);
        }
        if (on) {
            hide();
        }
    });
    connect(m_reduceWinSnowCheck, &QCheckBox::toggled, this, [this](bool on) {
        callEffectMethod(QStringLiteral("setReduceWindowSnow"), {on});
        saveSettings();
    });
    connect(m_ignoreWinSnowCheck, &QCheckBox::toggled, this, [this](bool on) {
        callEffectMethod(QStringLiteral("setIgnoreFocusedWindow"), {on});
        if (m_cancelBottomSnowCheck) {
            m_cancelBottomSnowCheck->setVisible(on);
            adjustSize();
        }
        saveSettings();
    });
    connect(m_cancelBottomSnowCheck, &QCheckBox::toggled, this, [this](bool on) {
        callEffectMethod(QStringLiteral("setCancelBottomSnow"), {on});
        saveSettings();
    });

    optLayout->addWidget(m_depth3DCheck);
    optLayout->addWidget(m_dockSidesCheck);
    optLayout->addWidget(m_sculptCheck);
    optLayout->addWidget(m_reduceWinSnowCheck);
    optLayout->addWidget(m_ignoreWinSnowCheck);
    optLayout->addWidget(m_cancelBottomSnowCheck);
    root->addWidget(optCard);

    // Bulldozer & Clear Actions
    auto *actRow = new QHBoxLayout();
    m_dozerBtn = new QPushButton(QStringLiteral("Bulldozer"));
    m_dozerBtn->setCheckable(true);
    auto *steerLeftBtn = new QPushButton(QStringLiteral("◀"));
    steerLeftBtn->setFixedWidth(34);
    steerLeftBtn->setToolTip(QStringLiteral("Drive bulldozer left"));
    auto *steerRightBtn = new QPushButton(QStringLiteral("▶"));
    steerRightBtn->setFixedWidth(34);
    steerRightBtn->setToolTip(QStringLiteral("Drive bulldozer right"));
    auto *clearSnowBtn = new QPushButton(QStringLiteral("Clear Snow"));
    auto *clearMenBtn = new QPushButton(QStringLiteral("Clear Snowmen"));

    connect(m_dozerBtn, &QPushButton::toggled, this, [this](bool on) {
        if (on) {
            ensureEffectLoaded();
        }
        callEffectMethod(QStringLiteral("setBulldozerEnabled"), {on});
        if (m_trayDozerAction && m_trayDozerAction->isChecked() != on) {
            m_trayDozerAction->setChecked(on);
        }
    });
    connect(steerLeftBtn, &QPushButton::pressed, this, [this]() {
        if (m_dozerBtn && !m_dozerBtn->isChecked()) {
            m_dozerBtn->setChecked(true);
        }
        callEffectMethod(QStringLiteral("steerBulldozer"), {-1.0});
    });
    connect(steerLeftBtn, &QPushButton::released, this, [this]() {
        callEffectMethod(QStringLiteral("steerBulldozer"), {0.0});
    });
    connect(steerRightBtn, &QPushButton::pressed, this, [this]() {
        if (m_dozerBtn && !m_dozerBtn->isChecked()) {
            m_dozerBtn->setChecked(true);
        }
        callEffectMethod(QStringLiteral("steerBulldozer"), {1.0});
    });
    connect(steerRightBtn, &QPushButton::released, this, [this]() {
        callEffectMethod(QStringLiteral("steerBulldozer"), {0.0});
    });
    connect(clearSnowBtn, &QPushButton::clicked, this, [this]() {
        callEffectMethod(QStringLiteral("clearSnow"));
    });
    connect(clearMenBtn, &QPushButton::clicked, this, [this]() {
        callEffectMethod(QStringLiteral("clearSnowmen"));
    });

    actRow->addWidget(m_dozerBtn);
    actRow->addWidget(steerLeftBtn);
    actRow->addWidget(steerRightBtn);
    actRow->addWidget(clearSnowBtn);
    actRow->addWidget(clearMenBtn);
    root->addLayout(actRow);

    // Festive Spawn Actions
    auto *festiveRow = new QHBoxLayout();
    auto *treeBtn = new QPushButton(QStringLiteral("Grow Christmas Tree"));
    treeBtn->setToolTip(QStringLiteral("Grow a festive Christmas tree beside the dock"));
    auto *santaBtn = new QPushButton(QStringLiteral("Bring Santa Claus"));
    santaBtn->setToolTip(QStringLiteral("Fly Santa Claus & reindeer sleigh across the sky"));

    connect(treeBtn, &QPushButton::clicked, this, [this]() {
        ensureEffectLoaded();
        if (m_dockSidesCheck && !m_dockSidesCheck->isChecked()) {
            m_dockSidesCheck->setChecked(true);
        }
        callEffectMethod(QStringLiteral("spawnChristmasTree"));
    });
    connect(santaBtn, &QPushButton::clicked, this, [this]() {
        ensureEffectLoaded();
        callEffectMethod(QStringLiteral("spawnSanta"));
    });

    festiveRow->addWidget(treeBtn, 1);
    festiveRow->addWidget(santaBtn, 1);
    root->addLayout(festiveRow);

    // Footer: Hide + Quit
    auto *footer = new QHBoxLayout();
    auto *hideBtn = new QPushButton(QStringLiteral("Hide to Top Bar"));
    auto *quitBtn = new QPushButton(QStringLiteral("Quit OpenSnow"));
    quitBtn->setObjectName(QStringLiteral("QuitBtn"));

    connect(hideBtn, &QPushButton::clicked, this, &QWidget::hide);
    connect(quitBtn, &QPushButton::clicked, this, &ControlWindow::quitApplication);

    footer->addWidget(hideBtn, 1);
    footer->addWidget(quitBtn, 1);

    auto *uninstallBtn = new QPushButton(QStringLiteral("Uninstall"));
    uninstallBtn->setObjectName(QStringLiteral("QuitBtn"));
    connect(uninstallBtn, &QPushButton::clicked, this, &ControlWindow::uninstallApplication);
    footer->addWidget(uninstallBtn, 1);
    root->addLayout(footer);
}

void ControlWindow::setupTray()
{
    m_tray = new QSystemTrayIcon(QIcon(QStringLiteral(":/icons/opensnow-tray.svg")), this);
    m_tray->setToolTip(QStringLiteral("OpenSnow Manager — Click to control flow, wind & snow"));

    auto *menu = new QMenu(this);
    m_trayToggleAction = menu->addAction(QStringLiteral("Pause Snow"));
    connect(m_trayToggleAction, &QAction::triggered, this, &ControlWindow::toggleSnow);

    auto *flowTopAct = menu->addAction(QStringLiteral("Flow: Top → Bottom"));
    connect(flowTopAct, &QAction::triggered, this, [this]() { m_flowDownBtn->click(); });

    auto *flowBotAct = menu->addAction(QStringLiteral("Flow: Bottom → Top"));
    connect(flowBotAct, &QAction::triggered, this, [this]() { m_flowUpBtn->click(); });

    menu->addSeparator();
    m_trayDozerAction = menu->addAction(QStringLiteral("Dock Bulldozer"));
    m_trayDozerAction->setCheckable(true);
    connect(m_trayDozerAction, &QAction::toggled, this, [this](bool on) {
        if (m_dozerBtn && m_dozerBtn->isChecked() != on) {
            m_dozerBtn->setChecked(on);
        }
    });

    m_traySculptAction = menu->addAction(QStringLiteral("Sculpt Snowman Mode"));
    m_traySculptAction->setCheckable(true);
    connect(m_traySculptAction, &QAction::toggled, this, [this](bool on) {
        m_sculptCheck->setChecked(on);
    });

    auto *treeAct = menu->addAction(QStringLiteral("Grow Christmas Tree"));
    connect(treeAct, &QAction::triggered, this, [this]() {
        ensureEffectLoaded();
        if (m_dockSidesCheck && !m_dockSidesCheck->isChecked()) {
            m_dockSidesCheck->setChecked(true);
        }
        callEffectMethod(QStringLiteral("spawnChristmasTree"));
    });

    auto *santaAct = menu->addAction(QStringLiteral("Bring Santa Claus"));
    connect(santaAct, &QAction::triggered, this, [this]() {
        ensureEffectLoaded();
        callEffectMethod(QStringLiteral("spawnSanta"));
    });

    auto *clearAct = menu->addAction(QStringLiteral("Clear All Snow"));
    connect(clearAct, &QAction::triggered, this, [this]() {
        callEffectMethod(QStringLiteral("clearSnow"));
    });

    menu->addSeparator();
    auto *openAct = menu->addAction(QStringLiteral("Open OpenSnow Manager..."));
    connect(openAct, &QAction::triggered, this, &ControlWindow::togglePopupVisibility);

    auto *quitAct = menu->addAction(QStringLiteral("Quit OpenSnow"));
    connect(quitAct, &QAction::triggered, this, &ControlWindow::quitApplication);

    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, &ControlWindow::onTrayActivated);
    m_tray->show();
}

void ControlWindow::onTrayActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        togglePopupVisibility();
    }
}

void ControlWindow::togglePopupVisibility()
{
    if (isVisible()) {
        hide();
        return;
    }
    checkEffectVersion();
    show();
    raise();
    activateWindow();
}

void ControlWindow::ensureEffectLoaded()
{
    QDBusInterface kwinEffects(QStringLiteral("org.kde.KWin"),
                               QStringLiteral("/Effects"),
                               QStringLiteral("org.kde.kwin.Effects"),
                               QDBusConnection::sessionBus());
    if (!kwinEffects.isValid()) {
        return;
    }
    const QStringList loaded = kwinEffects.property("loadedEffects").toStringList();
    if (!loaded.contains(QStringLiteral("opensnow"))) {
        kwinEffects.call(QStringLiteral("loadEffect"), QStringLiteral("opensnow"));
    }
}

void ControlWindow::checkEffectVersion()
{
    QDBusInterface snowIface(QStringLiteral("org.opensnow.Effect"),
                             QStringLiteral("/OpenSnow"),
                             QStringLiteral("org.opensnow.Effect"),
                             QDBusConnection::sessionBus());
    if (!snowIface.isValid()) {
        m_cacheWarningLabel->setVisible(false);
        return;
    }
    QDBusReply<int> reply = snowIface.call(QStringLiteral("apiVersion"));
    if (!reply.isValid() || reply.value() < 5) {
        m_cacheWarningLabel->setText(QStringLiteral(
            "KWin is still holding an older cached plugin in RAM from earlier in this session. "
            "Please log out and log back in once so the new OpenSnow engine loads."));
        m_cacheWarningLabel->setVisible(true);
    } else {
        m_cacheWarningLabel->setVisible(false);
    }
}

void ControlWindow::callEffectMethod(const QString &method, const QList<QVariant> &args)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.opensnow.Effect"),
        QStringLiteral("/OpenSnow"),
        QStringLiteral("org.opensnow.Effect"),
        method);
    msg.setArguments(args);
    QDBusConnection::sessionBus().send(msg);
}

void ControlWindow::pushAllSettingsToEffect()
{
    callEffectMethod(QStringLiteral("setEnabled"), {m_snowEnabled});
    callEffectMethod(QStringLiteral("setFlowDirection"), {m_flowDirection});
    callEffectMethod(QStringLiteral("setFallSpeed"), {static_cast<double>(m_fallSpeedSlider->value())});
    callEffectMethod(QStringLiteral("setWindSpeed"), {static_cast<double>(m_windSpeedSlider->value())});
    callEffectMethod(QStringLiteral("setWindDirection"), {m_compass->angleDegrees()});
    callEffectMethod(QStringLiteral("setDensity"), {m_densitySlider->value() / 100.0});
    callEffectMethod(QStringLiteral("setFlakeSize"), {m_sizeSlider->value() / 100.0});
    callEffectMethod(QStringLiteral("setMeltRate"), {m_meltSlider->value() / 100.0});
    callEffectMethod(QStringLiteral("setCursorWake"), {m_wakeSlider->value() / 100.0});
    callEffectMethod(QStringLiteral("setDepth3D"), {m_depth3DCheck->isChecked()});
    callEffectMethod(QStringLiteral("setCollectDockSides"), {m_dockSidesCheck->isChecked()});
    callEffectMethod(QStringLiteral("setSculptMode"), {m_sculptCheck->isChecked()});
    callEffectMethod(QStringLiteral("setReduceWindowSnow"), {m_reduceWinSnowCheck->isChecked()});
    callEffectMethod(QStringLiteral("setIgnoreFocusedWindow"), {m_ignoreWinSnowCheck->isChecked()});
    callEffectMethod(QStringLiteral("setCancelBottomSnow"), {m_cancelBottomSnowCheck->isChecked()});
}

void ControlWindow::updateStatusLabel()
{
    if (m_snowEnabled) {
        m_statusLabel->setText(QStringLiteral("Snowfall Active"));
        m_toggleSnowBtn->setText(QStringLiteral("Pause Snow"));
        if (m_trayToggleAction) {
            m_trayToggleAction->setText(QStringLiteral("Pause Snow"));
        }
    } else {
        m_statusLabel->setText(QStringLiteral("Paused"));
        m_toggleSnowBtn->setText(QStringLiteral("Start Snow"));
        if (m_trayToggleAction) {
            m_trayToggleAction->setText(QStringLiteral("Start Snow"));
        }
    }
}

void ControlWindow::startSnowNow()
{
    m_snowEnabled = true;
    ensureEffectLoaded();
    pushAllSettingsToEffect();
    updateStatusLabel();
    QTimer::singleShot(250, this, &ControlWindow::checkEffectVersion);
}

void ControlWindow::toggleSnow()
{
    m_snowEnabled = !m_snowEnabled;
    if (m_snowEnabled) {
        ensureEffectLoaded();
        pushAllSettingsToEffect();
    } else {
        callEffectMethod(QStringLiteral("setEnabled"), {false});
    }
    updateStatusLabel();
}

void ControlWindow::quitApplication()
{
    m_quitting = true;
    saveSettings();

    callEffectMethod(QStringLiteral("setSculptMode"), {false});
    callEffectMethod(QStringLiteral("setEnabled"), {false});

    QDBusInterface kwinEffects(QStringLiteral("org.kde.KWin"),
                               QStringLiteral("/Effects"),
                               QStringLiteral("org.kde.kwin.Effects"),
                               QDBusConnection::sessionBus());
    if (kwinEffects.isValid()) {
        kwinEffects.call(QStringLiteral("unloadEffect"), QStringLiteral("opensnow"));
    }

    if (m_tray) {
        m_tray->hide();
    }
    qApp->quit();
}

void ControlWindow::uninstallApplication()
{
    const auto answer = QMessageBox::question(
        this,
        QStringLiteral("Uninstall OpenSnow"),
        QStringLiteral("Remove OpenSnow and its desktop icons from this computer?"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }

    // Release the mouse/keyboard and hide, so the password dialog is usable
    m_sculptCheck->setChecked(false);
    hide();

    // Remove system files first: if the password is cancelled, nothing changes
    const int result = QProcess::execute(QStringLiteral("pkexec"),
                                         {QStringLiteral("rm"), QStringLiteral("-f"),
                                          QStringLiteral(OPENSNOW_APP_PATH),
                                          QStringLiteral(OPENSNOW_EFFECT_PATH),
                                          QStringLiteral(OPENSNOW_ICON_PATH)});
    if (result != 0) {
        show();
        QMessageBox::warning(this,
                             QStringLiteral("Uninstall OpenSnow"),
                             QStringLiteral("Uninstall was cancelled or failed."));
        return;
    }

    const QStringList desktops = {
        QDir::homePath() + QStringLiteral("/Desktop"),
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
    };
    for (const QString &dir : desktops) {
        QFile::remove(dir + QStringLiteral("/OpenSnow.desktop"));
        QFile::remove(dir + QStringLiteral("/OpenSnow-Manager.desktop"));
    }
    const QString menuDir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    QFile::remove(menuDir + QStringLiteral("/opensnow.desktop"));
    QFile::remove(menuDir + QStringLiteral("/opensnow-manager.desktop"));
    QProcess::startDetached(QStringLiteral("kbuildsycoca6"), {});

    // Stops the snow, unloads the KWin effect and closes this app
    quitApplication();
}

void ControlWindow::closeEvent(QCloseEvent *event)
{
    if (m_quitting) {
        event->accept();
    } else {
        hide();
        event->ignore();
    }
}

void ControlWindow::loadSavedSettings()
{
    QSettings s(QStringLiteral("opensnow"), QStringLiteral("opensnow"));
    // Always start Top -> Bottom; a previously saved upward direction is ignored.
    m_fallSpeedSlider->setValue(s.value(QStringLiteral("fallSpeed"), 95).toInt());

    m_windSpeedSlider->setValue(s.value(QStringLiteral("windSpeed"), 35).toInt());
    double dir = s.value(QStringLiteral("windDirection"), 15.0).toDouble();
    m_compass->setAngleDegrees(dir);
    m_windDirLabel->setText(QStringLiteral("%1° (%2)").arg(qRound(dir)).arg(cardinalFromDeg(dir)));
    m_densitySlider->setValue(s.value(QStringLiteral("density"), 55).toInt());
    m_sizeSlider->setValue(s.value(QStringLiteral("flakeSize"), 100).toInt());
    m_meltSlider->setValue(s.value(QStringLiteral("meltRate"), 15).toInt());
    m_wakeSlider->setValue(s.value(QStringLiteral("cursorWake"), 100).toInt());
    m_depth3DCheck->setChecked(s.value(QStringLiteral("depth3D"), true).toBool());
    m_dockSidesCheck->setChecked(s.value(QStringLiteral("collectDockSides"), true).toBool());
    m_reduceWinSnowCheck->setChecked(s.value(QStringLiteral("reduceWindowSnow"), false).toBool());
    const bool ignoreWin = s.value(QStringLiteral("ignoreFocusedWindow"), false).toBool();
    m_ignoreWinSnowCheck->setChecked(ignoreWin);
    m_cancelBottomSnowCheck->setChecked(s.value(QStringLiteral("cancelBottomSnow"), false).toBool());
    m_cancelBottomSnowCheck->setVisible(ignoreWin);
}

void ControlWindow::saveSettings()
{
    QSettings s(QStringLiteral("opensnow"), QStringLiteral("opensnow"));
    s.setValue(QStringLiteral("fallSpeed"), m_fallSpeedSlider->value());
    s.setValue(QStringLiteral("windSpeed"), m_windSpeedSlider->value());
    s.setValue(QStringLiteral("windDirection"), m_compass->angleDegrees());
    s.setValue(QStringLiteral("density"), m_densitySlider->value());
    s.setValue(QStringLiteral("flakeSize"), m_sizeSlider->value());
    s.setValue(QStringLiteral("meltRate"), m_meltSlider->value());
    s.setValue(QStringLiteral("cursorWake"), m_wakeSlider->value());
    s.setValue(QStringLiteral("depth3D"), m_depth3DCheck->isChecked());
    s.setValue(QStringLiteral("collectDockSides"), m_dockSidesCheck->isChecked());
    s.setValue(QStringLiteral("reduceWindowSnow"), m_reduceWinSnowCheck->isChecked());
    s.setValue(QStringLiteral("ignoreFocusedWindow"), m_ignoreWinSnowCheck->isChecked());
    s.setValue(QStringLiteral("cancelBottomSnow"), m_cancelBottomSnowCheck->isChecked());
}
