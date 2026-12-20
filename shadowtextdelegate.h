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
#include <QEvent>
#include <QImage>
#include <QPushButton>
#include <QStyleOptionButton>
#include <QStylePainter>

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

//------------------------------------------------------------------------------
//! @brief  event filter for push buttons: paints the label (icon + text) over
//!         a soft dark copy of itself, so the white text gets a shadow
//!         (style sheets have no text-shadow)
//------------------------------------------------------------------------------
class ButtonTextShadowFilter : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject* o, QEvent* e) override
    {
        if ((e->type() != QEvent::Paint) || !ShadowTextDelegate::enabled())
        {
            return QObject::eventFilter(o, e);
        }
        auto* b = qobject_cast<QPushButton*>(o);
        if ((b == nullptr) || b->text().isEmpty() || !b->isEnabled())
        {
            return QObject::eventFilter(o, e);
        }

        QStyleOptionButton opt;
        opt.initFrom(b);
        opt.features = QStyleOptionButton::None;
        if (b->isFlat())        opt.features |= QStyleOptionButton::Flat;
        if (b->menu())          opt.features |= QStyleOptionButton::HasMenu;
        if (b->isDefault())     opt.features |= QStyleOptionButton::DefaultButton;
        if (b->autoDefault())   opt.features |= QStyleOptionButton::AutoDefaultButton;
        if (b->isDown())        opt.state |= QStyle::State_Sunken;
        if (b->isChecked())     opt.state |= QStyle::State_On;
        if (!b->isFlat() && !b->isDown()) opt.state |= QStyle::State_Raised;
        opt.text     = b->text();
        opt.icon     = b->icon();
        opt.iconSize = b->iconSize();

        QStylePainter p(b);
        p.drawControl(QStyle::CE_PushButtonBevel, opt);

        // label into an image, then a dark, offset copy of it under the real one
        const qreal dpr = b->devicePixelRatioF();
        QImage lab(b->size() * dpr, QImage::Format_ARGB32_Premultiplied);
        lab.setDevicePixelRatio(dpr);
        lab.fill(Qt::transparent);
        {
            QPainter lp(&lab);
            b->style()->drawControl(QStyle::CE_PushButtonLabel, &opt, &lp, b);
        }
        QImage sh(lab);
        {
            QPainter sp(&sh);
            sp.setCompositionMode(QPainter::CompositionMode_SourceIn);
            sp.fillRect(sh.rect(), QColor(0, 35, 80, b->isEnabled() ? 150 : 60));
        }
        p.drawImage(QPointF(1, 1), sh);
        p.drawImage(QPointF(0, 0), lab);
        return true;
    }
};
