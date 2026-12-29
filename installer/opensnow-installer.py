#!/usr/bin/env python3
"""OpenSnow Graphical Installer & Uninstaller for KDE Plasma 6 (Wayland)."""

import os
import shutil
import subprocess
import sys
from pathlib import Path

from PyQt6.QtCore import Qt, QThread, pyqtSignal
from PyQt6.QtGui import QIcon, QPixmap
from PyQt6.QtSvgWidgets import QSvgWidget
from PyQt6.QtWidgets import (
    QApplication,
    QFrame,
    QHBoxLayout,
    QLabel,
    QMessageBox,
    QProgressBar,
    QPushButton,
    QTextEdit,
    QVBoxLayout,
    QWidget,
)

ROOT_DIR = Path(__file__).resolve().parent.parent
# Build outside the source folder: a folder name such as "opensnow (1)" breaks
# CMake's resource step when the build directory is inside it.
BUILD_DIR = Path.home() / ".cache" / "opensnow-build"
DESKTOP_TEMPLATE = ROOT_DIR / "assets" / "opensnow.desktop.in"
MANAGER_TEMPLATE = ROOT_DIR / "assets" / "opensnow-manager.desktop.in"
ICON_SVG = ROOT_DIR / "assets" / "opensnow.svg"
DESKTOP_LAUNCHER = Path.home() / "Desktop" / "OpenSnow.desktop"
DESKTOP_MANAGER_LAUNCHER = Path.home() / "Desktop" / "OpenSnow-Manager.desktop"
APP_MENU_LAUNCHER = Path.home() / ".local" / "share" / "applications" / "opensnow.desktop"
APP_MENU_MANAGER_LAUNCHER = Path.home() / ".local" / "share" / "applications" / "opensnow-manager.desktop"


def check_dependencies():
    missing_tools = []
    for cmd in ("cmake", "ninja", "g++", "pkexec", "qdbus6"):
        if not shutil.which(cmd):
            missing_tools.append(cmd)

    missing_pkgs = []
    required_pkgs = [
        "cmake",
        "ninja-build",
        "g++",
        "extra-cmake-modules",
        "kwin-dev",
        "qt6-base-dev",
        "libepoxy-dev",
    ]
    if shutil.which("dpkg-query"):
        for pkg in required_pkgs:
            res = subprocess.run(
                ["dpkg-query", "-W", "-f=${Status}", pkg],
                capture_output=True,
                text=True,
            )
            if res.returncode != 0 or "install ok installed" not in res.stdout:
                missing_pkgs.append(pkg)
    return missing_tools, missing_pkgs


class WorkerThread(QThread):
    log_line = pyqtSignal(str)
    progress = pyqtSignal(int)
    finished_ok = pyqtSignal(bool, str)

    def __init__(self, mode: str, missing_pkgs=None):
        super().__init__()
        self.mode = mode  # "install" or "uninstall"
        self.missing_pkgs = missing_pkgs or []

    def run_cmd(self, cmd, cwd=None):
        self.log_line.emit(f"$ {' '.join(cmd)}")
        proc = subprocess.Popen(
            cmd,
            cwd=cwd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        assert proc.stdout is not None
        for line in proc.stdout:
            self.log_line.emit(line.rstrip("\n"))
        return proc.wait()

    def run(self):
        try:
            if self.mode == "install":
                self._do_install()
            else:
                self._do_uninstall()
        except Exception as exc:
            self.finished_ok.emit(False, str(exc))

    def _do_install(self):
        self.progress.emit(5)
        if self.missing_pkgs:
            self.log_line.emit(f"Installing missing build dependencies: {', '.join(self.missing_pkgs)}")
            rc = self.run_cmd(["pkexec", "apt-get", "install", "-y", *self.missing_pkgs])
            if rc != 0:
                self.finished_ok.emit(False, "Failed to install required packages.")
                return

        self.progress.emit(20)
        # Start clean, so files left from another source folder are never reused.
        shutil.rmtree(BUILD_DIR, ignore_errors=True)
        self.log_line.emit("Configuring OpenSnow with CMake...")
        rc = self.run_cmd(
            [
                "cmake",
                "-B",
                str(BUILD_DIR),
                "-S",
                str(ROOT_DIR),
                "-G",
                "Ninja",
                "-DCMAKE_BUILD_TYPE=Release",
            ]
        )
        if rc != 0:
            self.finished_ok.emit(False, "CMake configure failed.")
            return

        self.progress.emit(45)
        jobs = str(os.cpu_count() or 4)
        self.log_line.emit(f"Compiling OpenSnow ({jobs} parallel jobs)...")
        rc = self.run_cmd(["cmake", "--build", str(BUILD_DIR), f"-j{jobs}"])
        if rc != 0:
            self.finished_ok.emit(False, "Build failed.")
            return

        self.progress.emit(70)
        self.log_line.emit("Stopping running OpenSnow instance before installing update...")
        subprocess.run(["pkill", "-f", "opensnow-app"], capture_output=True)
        if shutil.which("qdbus6"):
            subprocess.run(
                ["qdbus6", "org.kde.KWin", "/Effects", "org.kde.kwin.Effects.unloadEffect", "opensnow"],
                capture_output=True,
            )

        self.progress.emit(75)
        self.log_line.emit("Installing KWin effect & OpenSnow app (requires administrator permission)...")
        rc = self.run_cmd(["pkexec", "cmake", "--install", str(BUILD_DIR)])
        if rc != 0:
            self.finished_ok.emit(False, "Installation cancelled or failed.")
            return

        self.progress.emit(90)
        self.log_line.emit("Creating Desktop icons & Application Menu launchers...")
        desktop_content = DESKTOP_TEMPLATE.read_text(encoding="utf-8")
        manager_content = MANAGER_TEMPLATE.read_text(encoding="utf-8")

        launchers = [
            (DESKTOP_LAUNCHER, desktop_content),
            (APP_MENU_LAUNCHER, desktop_content),
            (DESKTOP_MANAGER_LAUNCHER, manager_content),
            (APP_MENU_MANAGER_LAUNCHER, manager_content),
        ]
        for target, content in launchers:
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(content, encoding="utf-8")
            target.chmod(0o755)
            if shutil.which("gio"):
                subprocess.run(
                    ["gio", "set", str(target), "metadata::trusted", "true"],
                    capture_output=True,
                )

        if shutil.which("kbuildsycoca6"):
            subprocess.run(["kbuildsycoca6"], capture_output=True)

        self.log_line.emit("Refreshing KWin effects registry...")
        if shutil.which("qdbus6"):
            subprocess.run(
                ["qdbus6", "org.kde.KWin", "/Effects", "org.kde.kwin.Effects.reconfigure"],
                capture_output=True,
            )

        self.progress.emit(100)
        self.finished_ok.emit(
            True,
            "OpenSnow installed successfully!\n\n"
            "• Double-click OpenSnow on your Desktop to start snow.\n"
            "• Double-click OpenSnow Manager to customize or uninstall.\n"
            "• Note: If you are updating from an older version during the same login session, "
            "please log out and log back in once so KWin loads the new plugin from disk.",
        )

    def _do_uninstall(self):
        self.progress.emit(15)
        self.log_line.emit("Stopping OpenSnow app & unloading KWin effect...")
        subprocess.run(["pkill", "-f", "opensnow-app"], capture_output=True)
        if shutil.which("qdbus6"):
            subprocess.run(
                ["qdbus6", "org.kde.KWin", "/Effects", "org.kde.kwin.Effects.unloadEffect", "opensnow"],
                capture_output=True,
            )

        self.progress.emit(45)
        manifest = BUILD_DIR / "install_manifest.txt"
        files_to_remove = []
        if manifest.exists():
            files_to_remove = [line.strip() for line in manifest.read_text().splitlines() if line.strip()]
        else:
            files_to_remove = [
                "/usr/bin/opensnow-app",
                "/usr/share/icons/hicolor/scalable/apps/opensnow.svg",
                "/usr/lib/x86_64-linux-gnu/qt6/plugins/kwin/effects/plugins/opensnow.so",
            ]

        existing = [f for f in files_to_remove if os.path.exists(f)]
        if existing:
            self.log_line.emit("Removing system files (requires administrator permission)...")
            rc = self.run_cmd(["pkexec", "rm", "-f", *existing])
            if rc != 0:
                self.finished_ok.emit(False, "Uninstall cancelled or failed.")
                return

        self.progress.emit(85)
        for launcher in (DESKTOP_LAUNCHER, DESKTOP_MANAGER_LAUNCHER, APP_MENU_LAUNCHER, APP_MENU_MANAGER_LAUNCHER):
            if launcher.exists():
                launcher.unlink()
                self.log_line.emit(f"Removed {launcher}")

        self.progress.emit(100)
        self.finished_ok.emit(True, "OpenSnow uninstalled cleanly.")


class InstallerWindow(QWidget):
    def __init__(self, start_uninstall: bool = False):
        super().__init__()
        self.setWindowTitle("OpenSnow Uninstaller" if start_uninstall else "OpenSnow Installer")
        if ICON_SVG.exists():
            self.setWindowIcon(QIcon(str(ICON_SVG)))
        self.setMinimumSize(620, 480)
        self.worker = None
        self._build_ui()
        self._refresh_status()
        if start_uninstall:
            from PyQt6.QtCore import QTimer
            QTimer.singleShot(150, self.start_uninstall)

    def _build_ui(self):
        self.setStyleSheet(
            """
            QWidget {
                background-color: #0e1927;
                color: #e9f3ff;
                font-family: "Noto Sans", sans-serif;
                font-size: 13px;
            }
            QFrame#Card {
                background-color: #152538;
                border: 1px solid #284362;
                border-radius: 10px;
            }
            QPushButton {
                background-color: #213954;
                border: 1px solid #395e87;
                border-radius: 7px;
                padding: 8px 16px;
                font-weight: 600;
            }
            QPushButton:hover {
                background-color: #2a496b;
                border-color: #62abff;
            }
            QPushButton:disabled {
                opacity: 0.45;
            }
            QPushButton#InstallBtn {
                background-color: #1e6fb8;
                border-color: #4aa3f5;
                color: #ffffff;
            }
            QPushButton#InstallBtn:hover {
                background-color: #2683d6;
            }
            QPushButton#UninstallBtn {
                background-color: #4b202a;
                border-color: #7c3543;
                color: #ffdbe1;
            }
            QProgressBar {
                border: 1px solid #2a4565;
                border-radius: 6px;
                background: #0a121d;
                text-align: center;
                height: 18px;
            }
            QProgressBar::chunk {
                background-color: #2c88dc;
                border-radius: 5px;
            }
            QTextEdit {
                background-color: #09111b;
                border: 1px solid #233b57;
                border-radius: 7px;
                font-family: "JetBrains Mono", "Monospace";
                font-size: 11px;
                color: #b7d7f7;
            }
            """
        )

        root = QVBoxLayout(self)
        root.setContentsMargins(18, 18, 18, 18)
        root.setSpacing(12)

        # Header
        head_card = QFrame()
        head_card.setObjectName("Card")
        head_layout = QHBoxLayout(head_card)
        head_layout.setContentsMargins(14, 14, 14, 14)
        head_layout.setSpacing(14)

        if ICON_SVG.exists():
            svg = QSvgWidget(str(ICON_SVG))
            svg.setFixedSize(56, 56)
            head_layout.addWidget(svg)

        title_col = QVBoxLayout()
        title = QLabel("OpenSnow for KDE Plasma 6 Wayland")
        title.setStyleSheet("font-size: 18px; font-weight: 700; color: #ffffff;")
        subtitle = QLabel(
            "3D physics snowfall • Window & dock snow collection • Cursor wake • Snowman sculpting • Dock bulldozer"
        )
        subtitle.setStyleSheet("color: #93c4f5; font-size: 12px;")
        subtitle.setWordWrap(True)
        title_col.addWidget(title)
        title_col.addWidget(subtitle)
        head_layout.addLayout(title_col, 1)
        root.addWidget(head_card)

        self.status_label = QLabel()
        self.status_label.setWordWrap(True)
        root.addWidget(self.status_label)

        self.progress = QProgressBar()
        self.progress.setValue(0)
        root.addWidget(self.progress)

        self.log_box = QTextEdit()
        self.log_box.setReadOnly(True)
        root.addWidget(self.log_box, 1)

        btn_row = QHBoxLayout()
        self.install_btn = QPushButton("Build & Install OpenSnow")
        self.install_btn.setObjectName("InstallBtn")
        self.install_btn.clicked.connect(self.start_install)

        self.launch_btn = QPushButton("Launch OpenSnow Now")
        self.launch_btn.setEnabled(False)
        self.launch_btn.clicked.connect(self.launch_opensnow)

        self.uninstall_btn = QPushButton("Uninstall")
        self.uninstall_btn.setObjectName("UninstallBtn")
        self.uninstall_btn.clicked.connect(self.start_uninstall)

        btn_row.addWidget(self.install_btn, 2)
        btn_row.addWidget(self.launch_btn, 1)
        btn_row.addWidget(self.uninstall_btn, 1)
        root.addLayout(btn_row)

    def _refresh_status(self):
        _, missing_pkgs = check_dependencies()
        installed = bool(shutil.which("opensnow-app")) and DESKTOP_LAUNCHER.exists()
        self.launch_btn.setEnabled(installed)
        if missing_pkgs:
            self.status_label.setText(
                f"Ready to install. Missing build packages will be installed automatically: {', '.join(missing_pkgs)}"
            )
        elif installed:
            self.status_label.setText(
                f"OpenSnow is installed! Source folder: {ROOT_DIR} | Desktop launcher: {DESKTOP_LAUNCHER}"
            )
        else:
            self.status_label.setText(
                f"All build dependencies found! Click 'Build & Install OpenSnow' to compile and install from {ROOT_DIR}."
            )

    def _set_busy(self, busy: bool):
        self.install_btn.setEnabled(not busy)
        self.uninstall_btn.setEnabled(not busy)
        if busy:
            self.launch_btn.setEnabled(False)

    def start_install(self):
        _, missing_pkgs = check_dependencies()
        self.log_box.clear()
        self._set_busy(True)
        self.worker = WorkerThread("install", missing_pkgs)
        self.worker.log_line.connect(self.log_box.append)
        self.worker.progress.connect(self.progress.setValue)
        self.worker.finished_ok.connect(self._on_finished)
        self.worker.start()

    def start_uninstall(self):
        reply = QMessageBox.question(
            self,
            "Uninstall OpenSnow",
            "Remove OpenSnow KWin effect, control app, and Desktop launcher?",
        )
        if reply != QMessageBox.StandardButton.Yes:
            return
        self.log_box.clear()
        self._set_busy(True)
        self.worker = WorkerThread("uninstall")
        self.worker.log_line.connect(self.log_box.append)
        self.worker.progress.connect(self.progress.setValue)
        self.worker.finished_ok.connect(self._on_finished)
        self.worker.start()

    def _on_finished(self, ok: bool, msg: str):
        self._set_busy(False)
        self._refresh_status()
        if ok:
            self.log_box.append(f"\n[DONE] {msg}")
            QMessageBox.information(self, "OpenSnow Installer", msg)
        else:
            self.log_box.append(f"\n[ERROR] {msg}")
            QMessageBox.warning(self, "OpenSnow Installer", msg)

    def launch_opensnow(self):
        subprocess.Popen(["opensnow-app", "--start-snow"], start_new_session=True)


def main():
    app = QApplication(sys.argv)
    start_uninstall = "--uninstall" in sys.argv
    app.setApplicationName("OpenSnow Uninstaller" if start_uninstall else "OpenSnow Installer")
    w = InstallerWindow(start_uninstall=start_uninstall)
    w.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
