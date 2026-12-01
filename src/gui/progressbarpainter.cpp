/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2025  Vladimir Golovnev <glassez@yandex.ru>
 * Copyright (C) 2020  Prince Gupta <jagannatharjun11@gmail.com>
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
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 *
 * In addition, as a special exception, the copyright holders give permission to
 * link this program with the OpenSSL project's "OpenSSL" library (or with
 * modified versions of it that use the same license as the "OpenSSL" library),
 * and distribute the linked executables. You must obey the GNU General Public
 * License in all respects for all of the code used other than "OpenSSL".  If you
 * modify file(s), you may extend this exception to your version of the file(s),
 * but you are not obligated to do so. If you do not wish to do so, delete this
 * exception statement from your version.
 */

#include "progressbarpainter.h"

#include <algorithm>

#include <QApplication>
#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QStyle>
#include <QStyleOptionViewItem>

#include "base/global.h"
#include "gui/uithememanager.h"

ProgressBarPainter::ProgressBarPainter(QObject *parent)
    : QObject(parent)
{
    applyUITheme();
    connect(UIThemeManager::instance(), &UIThemeManager::themeChanged, this, &ProgressBarPainter::applyUITheme);
}

void ProgressBarPainter::paint(QPainter *painter, const QStyleOptionViewItem &option, const QString &text, const int progress, const QColor &color) const
{
    painter->save();

    const QStyle *widgetStyle = option.widget ? option.widget->style() : QApplication::style();
    widgetStyle->drawPrimitive(QStyle::PE_PanelItemViewItem, &option, painter, option.widget);

    painter->setRenderHint(QPainter::Antialiasing, true);

    const bool dark = (option.palette.color(QPalette::Base).lightness() < 127);
    const bool isEnabled = option.state.testFlag(QStyle::State_Enabled);
    const int clampedProgress = std::clamp(progress, 0, 100);

    const int barHeight = std::min(18, std::max(12, option.rect.height() - 10));
    const int yOffset = (option.rect.height() - barHeight) / 2;
    const QRectF barRect = QRectF(option.rect.adjusted(6, yOffset, -6, -yOffset));
    const qreal radius = barHeight / 2.0;

    // Draw rounded pill track
    QPainterPath trackPath;
    trackPath.addRoundedRect(barRect, radius, radius);
    const QColor trackColor = dark ? QColor(51, 65, 85, 190) : QColor(226, 232, 240);
    painter->fillPath(trackPath, trackColor);

    // Draw rounded pill fill
    if (clampedProgress > 0 && barRect.width() > 4.0)
    {
        const qreal fillWidth = std::max(barRect.height(), barRect.width() * (clampedProgress / 100.0));
        const QRectF fillRect(barRect.left(), barRect.top(), std::min(barRect.width(), fillWidth), barRect.height());

        QLinearGradient grad(fillRect.topLeft(), fillRect.topRight());
        if (!isEnabled)
        {
            const QColor muted = dark ? QColor(100, 116, 139) : QColor(148, 163, 184);
            grad.setColorAt(0.0, muted);
            grad.setColorAt(1.0, muted.darker(108));
        }
        else if (clampedProgress >= 100)
        {
            grad.setColorAt(0.0, QColor(16, 185, 129));
            grad.setColorAt(1.0, QColor(5, 150, 105));
        }
        else if (color.isValid())
        {
            grad.setColorAt(0.0, color.lighter(110));
            grad.setColorAt(1.0, color);
        }
        else
        {
            grad.setColorAt(0.0, QColor(59, 130, 246));
            grad.setColorAt(1.0, QColor(37, 99, 235));
        }

        painter->save();
        painter->setClipPath(trackPath);
        QPainterPath fillPath;
        fillPath.addRoundedRect(fillRect, radius, radius);
        painter->fillPath(fillPath, grad);
        painter->restore();
    }

    // Draw crisp centered percentage text
    QFont font = option.font;
    if (font.pointSizeF() > 8.5)
        font.setPointSizeF(font.pointSizeF() - 0.5);
    font.setWeight(QFont::Medium);
    painter->setFont(font);

    QColor textColor;
    if (clampedProgress >= 55 && isEnabled)
        textColor = QColor(255, 255, 255);
    else
        textColor = dark ? QColor(241, 245, 249) : QColor(30, 41, 59);

    painter->setPen(textColor);
    painter->drawText(barRect, Qt::AlignCenter, text);

    painter->restore();
}

void ProgressBarPainter::applyUITheme()
{
    m_chunkColor = UIThemeManager::instance()->getColor(u"ProgressBar"_s);
}
