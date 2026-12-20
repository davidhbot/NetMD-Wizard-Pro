/**
 * This file is part of cd2netmd_gui (NetMD Wizard PRO)
 *
 * cd2netmd is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#pragma once
#include <QApplication>
#include <QPainter>
#include <QStyle>
#include <QStyledItemDelegate>

//------------------------------------------------------------------------------
//! @brief  item delegate that draws a soft dark shadow under the item text
//!         (used by the CD and MD lists with the Aero theme, where white text
//!         sits on a translucent glass background)
//------------------------------------------------------------------------------
class ShadowTextDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    //! switched on / off with the theme
    static bool& enabled()
    {
        static bool on = false;
        return on;
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& idx) const override
    {
        if (!enabled())
        {
            QStyledItemDelegate::paint(p, option, idx);
            return;
        }

        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, idx);
        const QWidget* wdg = opt.widget;
        QStyle* st = wdg ? wdg->style() : QApplication::style();

        const QString text = opt.text;
        const QRect   tr   = st->subElementRect(QStyle::SE_ItemViewItemText, &opt, wdg);

        // background, selection, icon, check box ... everything but the text
        QStyleOptionViewItem noText(opt);
        noText.text.clear();
        st->drawControl(QStyle::CE_ItemViewItem, &noText, p, wdg);

        if (text.isEmpty())
        {
            return;
        }

        const QRect r = tr.adjusted(2, 0, -2, 0);   // the style's text margin
        const QString el = opt.fontMetrics.elidedText(text, opt.textElideMode, r.width());
        QColor c = opt.palette.color((opt.state & QStyle::State_Selected) ? QPalette::HighlightedText
                                                                            : QPalette::Text);
        if (!(opt.state & QStyle::State_Enabled))
        {
            c.setAlpha(110);
        }
        drawShadowText(p, r, opt.displayAlignment, opt.font, el, c);
    }

    //! text with a two-step soft shadow under it
    static void drawShadowText(QPainter* p, const QRect& r, Qt::Alignment al, const QFont& f,
                               const QString& text, const QColor& c)
    {
        p->save();
        p->setFont(f);
        p->setPen(QColor(0, 35, 80, 70));
        p->drawText(r.translated(1, 2), al, text);
        p->setPen(QColor(0, 35, 80, 130));
        p->drawText(r.translated(1, 1), al, text);
        p->setPen(c);
        p->drawText(r, al, text);
        p->restore();
    }
};
