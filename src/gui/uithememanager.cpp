/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2023-2026  Vladimir Golovnev <glassez@yandex.ru>
 * Copyright (C) 2019, 2021  Prince Gupta <jagannatharjun11@gmail.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301,
 * USA.
 *
 * In addition, as a special exception, the copyright holders give permission to
 * link this program with the OpenSSL project's "OpenSSL" library (or with
 * modified versions of it that use the same license as the "OpenSSL" library),
 * and distribute the linked executables. You must obey the GNU General Public
 * License in all respects for all of the code used other than "OpenSSL".  If
 * you modify file(s), you may extend this exception to your version of the
 * file(s), but you are not obligated to do so. If you do not wish to do so,
 * delete this exception statement from your version.
 */

#include "uithememanager.h"

#include <QApplication>
#include <QPalette>
#include <QPixmapCache>
#include <QResource>
#include <QStyle>
#include <QStyleHints>

#include "base/logger.h"
#include "base/path.h"
#include "base/profile.h"
#include "base/preferences.h"
#include "uithemecommon.h"

#ifdef Q_OS_WIN
#include "base/utils/reg.h"
#endif

using namespace Qt::Literals::StringLiterals;

namespace
{
    bool isDarkTheme()
    {
        const QPalette palette = qApp->palette();
        const QColor &color = palette.color(QPalette::Active, QPalette::Base);
        return (color.lightness() < 127);
    }

    Path resolveThemePath(const Path &themePath)
    {
        return (themePath.isAbsolute() ? themePath : (Profile::instance()->location(SpecialFolder::Config) / themePath));
    }

    QString modernDefaultStyleSheet(const bool dark)
    {
        if (dark)
        {
            return uR"(
                QMainWindow, QDialog {
                    background-color: #0F172A;
                    color: #E2E8F0;
                }
                QMenuBar {
                    background-color: #0F172A;
                    color: #CBD5E1;
                    border-bottom: 1px solid #1E293B;
                    padding: 2px 6px;
                }
                QMenuBar::item {
                    padding: 5px 10px;
                    border-radius: 5px;
                    background: transparent;
                }
                QMenuBar::item:selected {
                    background-color: #1E293B;
                    color: #F8FAFC;
                }
                QMenu {
                    background-color: #1E293B;
                    color: #E2E8F0;
                    border: 1px solid #334155;
                    border-radius: 8px;
                    padding: 5px;
                }
                QMenu::item {
                    padding: 6px 24px 6px 12px;
                    border-radius: 5px;
                }
                QMenu::item:selected {
                    background-color: #2563EB;
                    color: #FFFFFF;
                }
                QMenu::separator {
                    height: 1px;
                    background: #334155;
                    margin: 4px 8px;
                }
                QToolBar {
                    background-color: #0F172A;
                    border: none;
                    border-bottom: 1px solid #1E293B;
                    spacing: 4px;
                    padding: 5px 8px;
                }
                QToolBar::separator {
                    width: 1px;
                    background-color: #1E293B;
                    margin: 5px 6px;
                }
                QToolButton {
                    background-color: transparent;
                    border: 1px solid transparent;
                    border-radius: 6px;
                    padding: 5px 7px;
                    color: #E2E8F0;
                }
                QToolButton:hover {
                    background-color: #1E293B;
                    border-color: #334155;
                }
                QToolButton:pressed, QToolButton:checked {
                    background-color: #334155;
                }
                QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
                    background-color: #1E293B;
                    color: #F1F5F9;
                    border: 1px solid #334155;
                    border-radius: 6px;
                    padding: 4px 10px;
                    min-height: 20px;
                    selection-background-color: #2563EB;
                }
                QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
                    border: 1px solid #3B82F6;
                    background-color: #0F172A;
                }
                QComboBox::drop-down {
                    border: none;
                    width: 22px;
                }
                QTreeView, QListView, QTableView {
                    background-color: #131C2E;
                    alternate-background-color: #162033;
                    color: #E2E8F0;
                    border: 1px solid #1E293B;
                    border-radius: 8px;
                    outline: 0;
                    gridline-color: transparent;
                }
                QTreeView::item, QListView::item {
                    padding: 3px 6px;
                    border-radius: 4px;
                }
                QTreeView::item:hover, QListView::item:hover {
                    background-color: #1E293B;
                }
                QTreeView::item:selected, QListView::item:selected {
                    background-color: #1D4ED8;
                    color: #FFFFFF;
                }
                QHeaderView {
                    background-color: transparent;
                }
                QHeaderView::section {
                    background-color: #131C2E;
                    color: #94A3B8;
                    font-weight: 600;
                    border: none;
                    border-bottom: 1px solid #1E293B;
                    border-right: 1px solid #1E293B;
                    padding: 6px 8px;
                }
                QHeaderView::section:hover {
                    background-color: #1E293B;
                    color: #F8FAFC;
                }
                QTabWidget::pane {
                    border: 1px solid #1E293B;
                    border-radius: 8px;
                    background-color: #131C2E;
                }
                QTabBar::tab {
                    background-color: transparent;
                    color: #94A3B8;
                    padding: 6px 14px;
                    margin-right: 4px;
                    border-radius: 6px;
                    font-weight: 500;
                }
                QTabBar::tab:hover {
                    background-color: #1E293B;
                    color: #E2E8F0;
                }
                QTabBar::tab:selected {
                    background-color: #1E3A8A;
                    color: #93C5FD;
                    font-weight: 600;
                }
                QPushButton {
                    background-color: #1E293B;
                    color: #E2E8F0;
                    border: 1px solid #334155;
                    border-radius: 6px;
                    padding: 5px 14px;
                }
                QPushButton:hover {
                    background-color: #334155;
                    border-color: #475569;
                }
                QPushButton:pressed {
                    background-color: #2563EB;
                    color: #FFFFFF;
                }
                QPushButton#propTabButton {
                    background-color: transparent;
                    color: #94A3B8;
                    border: 1px solid transparent;
                    border-radius: 6px;
                    padding: 5px 12px;
                    font-weight: 500;
                }
                QPushButton#propTabButton:hover {
                    background-color: #1E293B;
                    color: #F1F5F9;
                }
                QPushButton#propTabButton:checked {
                    background-color: #1E3A8A;
                    color: #93C5FD;
                    border-color: #1D4ED8;
                    font-weight: 600;
                }
                QGroupBox {
                    border: 1px solid #1E293B;
                    border-radius: 8px;
                    margin-top: 10px;
                    padding-top: 10px;
                    font-weight: 600;
                }
                QGroupBox::title {
                    subcontrol-origin: margin;
                    left: 10px;
                    padding: 0 4px;
                    color: #94A3B8;
                }
                QSplitter::handle {
                    background-color: transparent;
                }
                QStatusBar {
                    background-color: #0F172A;
                    color: #94A3B8;
                    border-top: 1px solid #1E293B;
                }
                QStatusBar::item {
                    border: none;
                }
                QFrame#statusSeparator {
                    color: #1E293B;
                    background-color: #1E293B;
                }
                QPushButton#statusSpeedButton {
                    background-color: transparent;
                    border: none;
                    color: #CBD5E1;
                }
                QPushButton#statusSpeedButton:hover {
                    background-color: #1E293B;
                    color: #FFFFFF;
                }
                QScrollBar:vertical {
                    background: transparent;
                    width: 8px;
                    margin: 2px;
                }
                QScrollBar::handle:vertical {
                    background: #334155;
                    min-height: 28px;
                    border-radius: 4px;
                }
                QScrollBar::handle:vertical:hover {
                    background: #475569;
                }
                QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
                QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
                    background: none;
                    height: 0px;
                }
                QScrollBar:horizontal {
                    background: transparent;
                    height: 8px;
                    margin: 2px;
                }
                QScrollBar::handle:horizontal {
                    background: #334155;
                    min-width: 28px;
                    border-radius: 4px;
                }
                QScrollBar::handle:horizontal:hover {
                    background: #475569;
                }
                QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
                QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
                    background: none;
                    width: 0px;
                }
                QToolTip {
                    background-color: #1E293B;
                    color: #F8FAFC;
                    border: 1px solid #334155;
                    border-radius: 6px;
                    padding: 4px 8px;
                }
            )"_s;
        }

        return uR"(
            QMainWindow, QDialog {
                background-color: #F4F6F9;
                color: #1E293B;
            }
            QMenuBar {
                background-color: #FFFFFF;
                color: #334155;
                border-bottom: 1px solid #E2E8F0;
                padding: 2px 6px;
            }
            QMenuBar::item {
                padding: 5px 10px;
                border-radius: 5px;
                background: transparent;
            }
            QMenuBar::item:selected {
                background-color: #F1F5F9;
                color: #0F172A;
            }
            QMenu {
                background-color: #FFFFFF;
                color: #1E293B;
                border: 1px solid #E2E8F0;
                border-radius: 8px;
                padding: 5px;
            }
            QMenu::item {
                padding: 6px 24px 6px 12px;
                border-radius: 5px;
            }
            QMenu::item:selected {
                background-color: #EFF6FF;
                color: #1D4ED8;
            }
            QMenu::separator {
                height: 1px;
                background: #E2E8F0;
                margin: 4px 8px;
            }
            QToolBar {
                background-color: #FFFFFF;
                border: none;
                border-bottom: 1px solid #E2E8F0;
                spacing: 4px;
                padding: 5px 8px;
            }
            QToolBar::separator {
                width: 1px;
                background-color: #E2E8F0;
                margin: 5px 6px;
            }
            QToolButton {
                background-color: transparent;
                border: 1px solid transparent;
                border-radius: 6px;
                padding: 5px 7px;
                color: #334155;
            }
            QToolButton:hover {
                background-color: #EFF6FF;
                border-color: #BFDBFE;
                color: #1D4ED8;
            }
            QToolButton:pressed, QToolButton:checked {
                background-color: #DBEAFE;
                border-color: #93C5FD;
            }
            QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
                background-color: #F8FAFC;
                color: #0F172A;
                border: 1px solid #CBD5E1;
                border-radius: 6px;
                padding: 4px 10px;
                min-height: 20px;
                selection-background-color: #3B82F6;
                selection-color: #FFFFFF;
            }
            QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
                background-color: #FFFFFF;
                border: 1px solid #3B82F6;
            }
            QComboBox::drop-down {
                border: none;
                width: 22px;
            }
            QTreeView, QListView, QTableView {
                background-color: #FFFFFF;
                alternate-background-color: #F8FAFC;
                color: #1E293B;
                border: 1px solid #E2E8F0;
                border-radius: 8px;
                outline: 0;
                gridline-color: transparent;
            }
            QTreeView::item, QListView::item {
                padding: 3px 6px;
                border-radius: 4px;
            }
            QTreeView::item:hover, QListView::item:hover {
                background-color: #F1F5F9;
            }
            QTreeView::item:selected, QListView::item:selected {
                background-color: #DBEAFE;
                color: #1E3A8A;
            }
            QHeaderView {
                background-color: transparent;
            }
            QHeaderView::section {
                background-color: #F8FAFC;
                color: #475569;
                font-weight: 600;
                border: none;
                border-bottom: 1px solid #E2E8F0;
                border-right: 1px solid #F1F5F9;
                padding: 6px 8px;
            }
            QHeaderView::section:hover {
                background-color: #EFF6FF;
                color: #1D4ED8;
            }
            QTabWidget::pane {
                border: 1px solid #E2E8F0;
                border-radius: 8px;
                background-color: #FFFFFF;
            }
            QTabBar::tab {
                background-color: transparent;
                color: #64748B;
                padding: 6px 14px;
                margin-right: 4px;
                border-radius: 6px;
                font-weight: 500;
            }
            QTabBar::tab:hover {
                background-color: #E2E8F0;
                color: #1E293B;
            }
            QTabBar::tab:selected {
                background-color: #DBEAFE;
                color: #1D4ED8;
                font-weight: 600;
            }
            QPushButton {
                background-color: #FFFFFF;
                color: #334155;
                border: 1px solid #CBD5E1;
                border-radius: 6px;
                padding: 5px 14px;
            }
            QPushButton:hover {
                background-color: #F8FAFC;
                border-color: #94A3B8;
                color: #0F172A;
            }
            QPushButton:pressed {
                background-color: #EFF6FF;
                border-color: #3B82F6;
                color: #1D4ED8;
            }
            QPushButton#propTabButton {
                background-color: transparent;
                color: #64748B;
                border: 1px solid transparent;
                border-radius: 6px;
                padding: 5px 12px;
                font-weight: 500;
            }
            QPushButton#propTabButton:hover {
                background-color: #E2E8F0;
                color: #0F172A;
            }
            QPushButton#propTabButton:checked {
                background-color: #DBEAFE;
                color: #1D4ED8;
                border-color: #BFDBFE;
                font-weight: 600;
            }
            QGroupBox {
                border: 1px solid #E2E8F0;
                border-radius: 8px;
                margin-top: 10px;
                padding-top: 10px;
                font-weight: 600;
            }
            QGroupBox::title {
                subcontrol-origin: margin;
                left: 10px;
                padding: 0 4px;
                color: #475569;
            }
            QSplitter::handle {
                background-color: transparent;
            }
            QStatusBar {
                background-color: #FFFFFF;
                color: #475569;
                border-top: 1px solid #E2E8F0;
            }
            QStatusBar::item {
                border: none;
            }
            QFrame#statusSeparator {
                color: #E2E8F0;
                background-color: #E2E8F0;
            }
            QPushButton#statusSpeedButton {
                background-color: transparent;
                border: none;
                color: #334155;
            }
            QPushButton#statusSpeedButton:hover {
                background-color: #EFF6FF;
                color: #1D4ED8;
            }
            QScrollBar:vertical {
                background: transparent;
                width: 8px;
                margin: 2px;
            }
            QScrollBar::handle:vertical {
                background: #CBD5E1;
                min-height: 28px;
                border-radius: 4px;
            }
            QScrollBar::handle:vertical:hover {
                background: #94A3B8;
            }
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
            QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
                background: none;
                height: 0px;
            }
            QScrollBar:horizontal {
                background: transparent;
                height: 8px;
                margin: 2px;
            }
            QScrollBar::handle:horizontal {
                background: #CBD5E1;
                min-width: 28px;
                border-radius: 4px;
            }
            QScrollBar::handle:horizontal:hover {
                background: #94A3B8;
            }
            QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
            QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
                background: none;
                width: 0px;
            }
            QToolTip {
                background-color: #0F172A;
                color: #F8FAFC;
                border: none;
                border-radius: 6px;
                padding: 5px 9px;
            }
        )"_s;
    }
}

UIThemeManager *UIThemeManager::m_instance = nullptr;

void UIThemeManager::freeInstance()
{
    delete m_instance;
    m_instance = nullptr;
}

void UIThemeManager::initInstance()
{
    if (!m_instance)
        m_instance = new UIThemeManager;
}

UIThemeManager::UIThemeManager()
    : m_useCustomTheme {Preferences::instance()->useCustomUITheme()}
#ifdef QBT_HAS_COLORSCHEME_OPTION
    , m_colorSchemeSetting {u"Appearance/ColorScheme"_s}
#endif
    , m_trayIconStyleSetting {u"Appearance/TrayIconStyle"_s}
#if (defined(Q_OS_UNIX) && !defined(Q_OS_MACOS))
    , m_useSystemIcons {Preferences::instance()->useSystemIcons()}
#endif
{
#ifdef Q_OS_WIN
    updateSystemColorMode();
#endif

    if (const QString styleName = Preferences::instance()->getStyle(); styleName.compare(u"system", Qt::CaseInsensitive) != 0)
    {
        if (!QApplication::setStyle(styleName))
            LogMsg(tr("Set app style failed. Unknown style: \"%1\"").arg(styleName), Log::WARNING);
    }

#ifdef QBT_HAS_COLORSCHEME_OPTION
    applyColorScheme();
#endif

    connect(QApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &UIThemeManager::onColorSchemeChanged);

    if (m_useCustomTheme)
    {
        const Path themePath = resolveThemePath(Preferences::instance()->customUIThemePath());

        if (themePath.hasExtension(u".qbtheme"_s))
        {
            if (QResource::registerResource(themePath.data(), u"/uitheme"_s))
                m_themeSource = std::make_unique<QRCThemeSource>();
            else
                LogMsg(tr("Failed to load UI theme from file: \"%1\"").arg(themePath.toString()), Log::WARNING);
        }
        else if (themePath.filename() == CONFIG_FILE_NAME)
        {
            m_themeSource = std::make_unique<FolderThemeSource>(themePath.parentPath());
        }
    }

    if (!m_themeSource)
        m_themeSource = std::make_unique<DefaultThemeSource>();

    if (m_useCustomTheme)
    {
        applyPalette();
        applyStyleSheet();
    }
    else
    {
        qApp->setStyleSheet(modernDefaultStyleSheet(isDarkTheme()));
    }
}

UIThemeManager *UIThemeManager::instance()
{
    return m_instance;
}

#ifdef QBT_HAS_COLORSCHEME_OPTION
ColorScheme UIThemeManager::colorScheme() const
{
    return m_colorSchemeSetting.get(ColorScheme::System);
}

void UIThemeManager::setColorScheme(const ColorScheme value)
{
    if (value == colorScheme())
        return;

    m_colorSchemeSetting = value;
}

void UIThemeManager::applyColorScheme() const
{
    switch (colorScheme())
    {
    case ColorScheme::System:
    default:
        qApp->styleHints()->unsetColorScheme();
        break;
    case ColorScheme::Light:
        qApp->styleHints()->setColorScheme(Qt::ColorScheme::Light);
        break;
    case ColorScheme::Dark:
        qApp->styleHints()->setColorScheme(Qt::ColorScheme::Dark);
        break;
    }
}
#endif

TrayIconStyle UIThemeManager::trayIconStyle() const
{
    return m_trayIconStyleSetting.get(TrayIconStyle::Normal);
}

void UIThemeManager::setTrayIconStyle(const TrayIconStyle value)
{
    if (value == trayIconStyle())
        return;

    m_trayIconStyleSetting = value;
}

void UIThemeManager::applyStyleSheet() const
{
    qApp->setStyleSheet(QString::fromUtf8(m_themeSource->readStyleSheet()));
}

void UIThemeManager::onColorSchemeChanged()
{
    emit themeChanged();

    // workaround to refresh styled controls once color scheme is changed
    QApplication::setStyle(QApplication::style()->name());
    if (!m_useCustomTheme)
        qApp->setStyleSheet(modernDefaultStyleSheet(isDarkTheme()));
}

QIcon UIThemeManager::getIcon(const QString &iconId, [[maybe_unused]] const QString &fallback, const ColorMode colorMode) const
{
    auto &icons = (colorMode == ColorMode::Dark) ? m_darkModeIcons : m_icons;

    const auto iter = icons.find(iconId);
    if (iter != icons.end())
        return *iter;

#if (defined(Q_OS_UNIX) && !defined(Q_OS_MACOS))
    // Don't cache system icons because users might change them at run time
    if (m_useSystemIcons)
    {
        auto icon = QIcon::fromTheme(iconId);
        if (icon.isNull() || icon.availableSizes().isEmpty())
            icon = QIcon::fromTheme(fallback, QIcon(m_themeSource->getIconPath(iconId, colorMode).data()));
        return icon;
    }
#endif

    const QIcon icon {m_themeSource->getIconPath(iconId, colorMode).data()};
    icons[iconId] = icon;
    return icon;
}

QIcon UIThemeManager::getIcon(const QString &iconId, const QString &fallback) const
{
    const auto colorMode = isDarkTheme() ? ColorMode::Dark : ColorMode::Light;
    return getIcon(iconId, fallback, colorMode);
}

QIcon UIThemeManager::getSystrayIcon() const
{
#ifdef Q_OS_WIN
    const auto colorMode = m_systemColorMode;
#else
    const auto colorMode = (qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark)
            ? ColorMode::Dark : ColorMode::Light;
#endif
    const QString fallback = (colorMode == ColorMode::Light)
            ? u"qbittorrent-tray-light"_s : u"qbittorrent-tray-dark"_s;

    switch (trayIconStyle())
    {
    case TrayIconStyle::Normal:
        return getIcon(u"qbittorrent-tray"_s, {}, colorMode);

    case TrayIconStyle::Monochrome:
        return getIcon(u"qbittorrent-tray-mono"_s, fallback, colorMode);
    }

    Q_UNREACHABLE_RETURN({});
}

QIcon UIThemeManager::getFlagIcon(const QString &countryIsoCode) const
{
    if (countryIsoCode.isEmpty())
        return {};

    const QString key = countryIsoCode.toLower();
    const auto iter = m_flags.constFind(key);
    if (iter != m_flags.cend())
        return *iter;

    const QIcon icon {u":/icons/flags/" + key + u".svg"};
    m_flags[key] = icon;
    return icon;
}

QPixmap UIThemeManager::getScaledPixmap(const QString &iconId, const int height) const
{
    // (workaround) svg images require the use of `QIcon()` to load and scale losslessly,
    // otherwise other image classes will convert it to pixmap first and follow-up scaling will become lossy.

    Q_ASSERT(height > 0);

    const QString cacheKey = iconId + u'@' + QString::number(height);

    QPixmap pixmap;
    if (!QPixmapCache::find(cacheKey, &pixmap))
    {
        pixmap = getIcon(iconId).pixmap(height);
        QPixmapCache::insert(cacheKey, pixmap);
    }

    return pixmap;
}

QColor UIThemeManager::getColor(const QString &id) const
{
    const QColor color = m_themeSource->getColor(id, (isDarkTheme() ? ColorMode::Dark : ColorMode::Light));
    return color;
}

#ifdef Q_OS_WIN
void UIThemeManager::updateSystemColorMode()
{
    const HKEY hkRoot = HKEY_CURRENT_USER;
    const REGSAM samDesired = KEY_READ;

    HKEY hkPersonalize = nullptr;
    const LSTATUS status = ::RegOpenKeyExW(hkRoot, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, samDesired, &hkPersonalize);
    if (status != ERROR_SUCCESS)
        return;

    [[maybe_unused]] const auto hkPersonalizeGuard = qScopeGuard([&hkPersonalize] { ::RegCloseKey(hkPersonalize); });

    const ulong val = Utils::Reg::getULongValue(hkPersonalize, u"SystemUsesLightTheme"_s);
    const auto systemUsesLightTheme = static_cast<bool>(val);
    const auto systemColorMode = systemUsesLightTheme ? ColorMode::Light : ColorMode::Dark;
    if (systemColorMode != m_systemColorMode)
    {
        m_systemColorMode = systemColorMode;
        onColorSchemeChanged();
    }
}
#endif

void UIThemeManager::applyPalette() const
{
    struct ColorDescriptor
    {
        QString id;
        QPalette::ColorRole colorRole;
        QPalette::ColorGroup colorGroup;
    };

    const ColorDescriptor paletteColorDescriptors[] =
    {
        {u"Palette.Window"_s, QPalette::Window, QPalette::Normal},
        {u"Palette.WindowText"_s, QPalette::WindowText, QPalette::Normal},
        {u"Palette.Base"_s, QPalette::Base, QPalette::Normal},
        {u"Palette.AlternateBase"_s, QPalette::AlternateBase, QPalette::Normal},
        {u"Palette.Text"_s, QPalette::Text, QPalette::Normal},
        {u"Palette.ToolTipBase"_s, QPalette::ToolTipBase, QPalette::All},
        {u"Palette.ToolTipText"_s, QPalette::ToolTipText, QPalette::All},
        {u"Palette.BrightText"_s, QPalette::BrightText, QPalette::Normal},
        {u"Palette.Highlight"_s, QPalette::Highlight, QPalette::Normal},
        {u"Palette.HighlightedText"_s, QPalette::HighlightedText, QPalette::Normal},
        {u"Palette.Button"_s, QPalette::Button, QPalette::Normal},
        {u"Palette.ButtonText"_s, QPalette::ButtonText, QPalette::Normal},
        {u"Palette.Link"_s, QPalette::Link, QPalette::Normal},
        {u"Palette.LinkVisited"_s, QPalette::LinkVisited, QPalette::Normal},
        {u"Palette.Light"_s, QPalette::Light, QPalette::Normal},
        {u"Palette.Midlight"_s, QPalette::Midlight, QPalette::Normal},
        {u"Palette.Mid"_s, QPalette::Mid, QPalette::Normal},
        {u"Palette.Dark"_s, QPalette::Dark, QPalette::Normal},
        {u"Palette.Shadow"_s, QPalette::Shadow, QPalette::Normal},
        {u"Palette.WindowTextDisabled"_s, QPalette::WindowText, QPalette::Disabled},
        {u"Palette.TextDisabled"_s, QPalette::Text, QPalette::Disabled},
        {u"Palette.ToolTipTextDisabled"_s, QPalette::ToolTipText, QPalette::Disabled},
        {u"Palette.BrightTextDisabled"_s, QPalette::BrightText, QPalette::Disabled},
        {u"Palette.HighlightedTextDisabled"_s, QPalette::HighlightedText, QPalette::Disabled},
        {u"Palette.ButtonTextDisabled"_s, QPalette::ButtonText, QPalette::Disabled}
    };

    QPalette palette = qApp->palette();
    for (const ColorDescriptor &colorDescriptor : paletteColorDescriptors)
    {
        // For backward compatibility, the palette color overrides are read from the section of the "light mode" colors
        const QColor newColor = m_themeSource->getColor(colorDescriptor.id, ColorMode::Light);
        if (newColor.isValid())
            palette.setColor(colorDescriptor.colorGroup, colorDescriptor.colorRole, newColor);
    }

    qApp->setPalette(palette);
}
