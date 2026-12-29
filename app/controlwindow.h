#pragma once

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSystemTrayIcon>
#include <QWidget>

class WindCompass;

class ControlWindow : public QWidget
{
    Q_OBJECT

public:
    explicit ControlWindow(QWidget *parent = nullptr);

    void startSnowNow();
    void toggleSnow();
    void togglePopupVisibility();
    void quitApplication();
    void uninstallApplication();

protected:
    void closeEvent(QCloseEvent *event) override;

private Q_SLOTS:
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);

private:
    void setupUi();
    void setupTray();
    void ensureEffectLoaded();
    void pushAllSettingsToEffect();
    void loadSavedSettings();
    void saveSettings();

    void callEffectMethod(const QString &method, const QList<QVariant> &args = {});
    void updateStatusLabel();

    QSystemTrayIcon *m_tray = nullptr;
    QAction *m_trayToggleAction = nullptr;
    QAction *m_trayDozerAction = nullptr;
    QAction *m_traySculptAction = nullptr;

    QPushButton *m_toggleSnowBtn = nullptr;
    QPushButton *m_dozerBtn = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_cacheWarningLabel = nullptr;

    QPushButton *m_flowDownBtn = nullptr;
    QPushButton *m_flowUpBtn = nullptr;
    QSlider *m_fallSpeedSlider = nullptr;
    QLabel *m_fallSpeedVal = nullptr;

    WindCompass *m_compass = nullptr;
    QLabel *m_windDirLabel = nullptr;
    QSlider *m_windSpeedSlider = nullptr;
    QLabel *m_windSpeedVal = nullptr;

    QSlider *m_densitySlider = nullptr;
    QLabel *m_densityVal = nullptr;

    QSlider *m_sizeSlider = nullptr;
    QLabel *m_sizeVal = nullptr;

    QSlider *m_meltSlider = nullptr;
    QLabel *m_meltVal = nullptr;

    QSlider *m_wakeSlider = nullptr;
    QLabel *m_wakeVal = nullptr;

    QCheckBox *m_depth3DCheck = nullptr;
    QCheckBox *m_dockSidesCheck = nullptr;
    QCheckBox *m_sculptCheck = nullptr;
    QCheckBox *m_reduceWinSnowCheck = nullptr;
    QCheckBox *m_ignoreWinSnowCheck = nullptr;
    QCheckBox *m_cancelBottomSnowCheck = nullptr;

    int m_flowDirection = 1;
    bool m_snowEnabled = true;
    bool m_quitting = false;
    void checkEffectVersion();
};
