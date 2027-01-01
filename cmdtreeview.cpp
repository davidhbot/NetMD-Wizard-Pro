/**
 * Copyright (C) 2021 Jo2003 (olenka.joerg@gmail.com)
 * This file is part of cd2netmd_gui
 *
 * cd2netmd is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * cd2netmd is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 */
#include <QApplication>
#include <QPainter>
#include <QStyledItemDelegate>
#include "cmdtreeview.h"
#include "cmdtreemodel.h"
#include "shadowtextdelegate.h"
#include <QMenu>
#include <QMessageBox>
#include <QFileDialog>
#include <QStandardPaths>
#include <QClipboard>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QTimer>
#include <functional>
#include "cnamingdialog.h"
#include "defines.h"

namespace
{
    //! draws the track number left of the play icon, so it can't be taken for a part of the title
    class TrackNoDelegate : public ShadowTextDelegate
    {
    public:
        using ShadowTextDelegate::ShadowTextDelegate;

        std::function<void()> mPasteList;   ///< a title list is pasted into an editor

        //! several titles pasted into an open editor: they go to several tracks
        bool eventFilter(QObject* o, QEvent* e) override
        {
            if ((e->type() == QEvent::KeyPress) && static_cast<QKeyEvent*>(e)->matches(QKeySequence::Paste)
                && mPasteList && (CMDTreeView::parseTitleList(QApplication::clipboard()->text()).size() > 1))
            {
                if (auto* ed = qobject_cast<QWidget*>(o))
                {
                    emit closeEditor(ed, QAbstractItemDelegate::RevertModelCache);
                    mPasteList();
                    return true;
                }
            }
            return ShadowTextDelegate::eventFilter(o, e);
        }

        static int numWidth(const QFontMetrics& fm)
        {
            return fm.horizontalAdvance("888") + 8;
        }

        static int trackNo(const QModelIndex& idx)
        {
            return (idx.column() == 0) ? idx.data(CMDTreeModel::TrackNoRole).toInt() : -1;
        }

        void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& idx) const override
        {
            const int no = trackNo(idx);
            if (no < 0)
            {
                ShadowTextDelegate::paint(p, option, idx);
                return;
            }

            QStyleOptionViewItem opt(option);
            initStyleOption(&opt, idx);
            const int w = numWidth(opt.fontMetrics);

            // selection / hover background over the whole cell, number included
            QStyleOptionViewItem bg(opt);
            bg.text.clear();
            bg.icon = QIcon();
            const QWidget* wdg = opt.widget;
            QStyle* st = wdg ? wdg->style() : QApplication::style();
            st->drawControl(QStyle::CE_ItemViewItem, &bg, p, wdg);

            QRect nr(opt.rect.left(), opt.rect.top(), w - 6, opt.rect.height());
            p->save();
            QColor c = opt.palette.color((opt.state & QStyle::State_Selected) ? QPalette::HighlightedText
                                                                                : QPalette::Text);
            c.setAlpha(170);
            if (enabled())
            {
                drawShadowText(p, nr, Qt::AlignRight | Qt::AlignVCenter, opt.font, QString::number(no + 1), c);
            }
            else
            {
                p->setPen(c);
                p->setFont(opt.font);
                p->drawText(nr, Qt::AlignRight | Qt::AlignVCenter, QString::number(no + 1));
            }
            p->restore();

            QStyleOptionViewItem rest(option);
            rest.rect.adjust(w, 0, 0, 0);
            ShadowTextDelegate::paint(p, rest, idx);
        }

        QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& idx) const override
        {
            QSize s = QStyledItemDelegate::sizeHint(option, idx);
            if (trackNo(idx) >= 0)
            {
                s.rwidth() += numWidth(option.fontMetrics);
            }
            return s;
        }

        void updateEditorGeometry(QWidget* ed, const QStyleOptionViewItem& option, const QModelIndex& idx) const override
        {
            QStyleOptionViewItem opt(option);
            if (trackNo(idx) >= 0)
            {
                opt.rect.adjust(numWidth(option.fontMetrics), 0, 0, 0);
            }
            QStyledItemDelegate::updateEditorGeometry(ed, opt, idx);
        }
    };
}

CMDTreeView::CMDTreeView(QWidget *parent)
    :QTreeView(parent)
{
    auto* dlg = new TrackNoDelegate(this);
    dlg->mPasteList = [this]() { QTimer::singleShot(0, this, &CMDTreeView::slotPasteTitles); };
    setItemDelegate(dlg);
    createActions();
}

void CMDTreeView::resizeEvent(QResizeEvent *e)
{
    QTreeView::resizeEvent(e);
    setColumnWidth(0, (width() / 100) * 80);
    setColumnWidth(1, (width() / 100) * 5);
    setColumnWidth(2, (width() / 100) * 10);
}

void CMDTreeView::closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint)
{
    // only Enter gives SubmitModelCache (focus loss: NoHint, Esc: RevertModelCache):
    // go on with the next title like Tab does, but stop at the last one
    if ((hint == QAbstractItemDelegate::SubmitModelCache) && indexBelow(currentIndex()).isValid())
    {
        hint = QAbstractItemDelegate::EditNextItem;
    }
    QTreeView::closeEditor(editor, hint);
}

void CMDTreeView::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Paste))
    {
        slotPasteTitles();
        event->accept();
        return;
    }
    QTreeView::keyPressEvent(event);
}

QStringList CMDTreeView::parseTitleList(const QString& text)
{
    QStringList lines;
    for (const QString& l : text.split(QRegularExpression("[\\r\\n]+")))
    {
        const QString s = l.simplified();
        if (!s.isEmpty())
        {
            lines << s;
        }
    }
    if (lines.size() < 2)
    {
        return lines;   // one line can't tell a track number from a title like "99 Luftballons"
    }

    // removes what the expression finds, only if every line has it and keeps some text
    auto strip = [&lines](const QRegularExpression& re, bool counting) {
        QStringList out;
        int prev = -1;
        for (const QString& l : lines)
        {
            const QRegularExpressionMatch m = re.match(l);
            if (!m.hasMatch())
            {
                return;
            }
            if (counting)
            {
                const int no = m.captured(1).toInt();
                if ((prev >= 0) && (no != prev + 1))
                {
                    return;
                }
                prev = no;
            }
            QString s = l;
            s.remove(m.capturedStart(), m.capturedLength());
            s = s.trimmed();
            if (s.isEmpty())
            {
                return;
            }
            out << s;
        }
        lines = out;
    };

    const QString time = "[\\[(]?(?:\\d{1,2}:)?\\d{1,2}:\\d{2}[\\])]?";
    const QString sep  = QString::fromUtf8("[-\u2013\u2014|]");
    const QRegularExpression lead("^" + time + "(?:\\s*" + sep + "+\\s*|\\s+)");
    const QRegularExpression trail("(?:\\s*" + sep + "+\\s*|\\s+)" + time + "$");
    const QRegularExpression num("^\\[?(\\d{1,3})(?!\\d)\\]?\\s*(?:[.):]|" + sep + ")*\\s*");

    strip(lead, false);     // "0:00 Title" / "0:00 1. Title"
    strip(num, true);       // "1. Title", "01 - Title", "1 Title" (counting up)
    strip(lead, false);     // "1. 0:00 Title"
    strip(trail, false);    // "Title 3:45", "Title (3:45)"
    return lines;
}

void CMDTreeView::slotPasteTitles()
{
    const QStringList titles = parseTitleList(QApplication::clipboard()->text());
    if ((model() == nullptr) || titles.isEmpty())
    {
        return;
    }

    // all tracks in disc order; groups are skipped
    QVector<QPersistentModelIndex> tracks;
    std::function<void(const QModelIndex&)> walk = [&](const QModelIndex& parent) {
        for (int r = 0; r < model()->rowCount(parent); r++)
        {
            const QModelIndex i = model()->index(r, 0, parent);
            if (i.data(CMDTreeModel::TrackNoRole).toInt() >= 0)
            {
                tracks.append(i);
            }
            walk(i);
        }
    };
    walk(QModelIndex());

    // start: current track, first track of the current group, else the first track
    QModelIndex cur = currentIndex().sibling(currentIndex().row(), 0);
    if (cur.isValid() && (cur.data(CMDTreeModel::TrackNoRole).toInt() < 0) && cur.parent().isValid())
    {
        cur = model()->index(0, 0, cur);
    }
    const int first = qMax(0, tracks.indexOf(QPersistentModelIndex(cur)));
    const int n     = qMin(titles.size(), tracks.size() - first);
    if (n < 1)
    {
        return;
    }

    // the old titles are lost: show what will be written
    QStringList preview;
    for (int i = 0; i < n; i++)
    {
        preview << QString("%1.  %2").arg(tracks[first + i].data(CMDTreeModel::TrackNoRole).toInt() + 1).arg(titles[i]);
    }
    const int maxLines = 25;
    if (preview.size() > maxLines)
    {
        preview = preview.mid(0, maxLines);
        preview << "...";
    }
    QString msg = tr("Write these titles to the MD? The present titles are replaced.") + "\n\n" + preview.join("\n");
    if (titles.size() > n)
    {
        msg += "\n\n" + tr("%1 more title(s) in the list: no track left for them.").arg(titles.size() - n);
    }

    QMessageBox box(QMessageBox::Question, tr("Paste Title List"), msg, QMessageBox::Yes | QMessageBox::No, this);
    box.setTextFormat(Qt::PlainText);
    box.setDefaultButton(QMessageBox::Yes);
    if (box.exec() != QMessageBox::Yes)
    {
        return;
    }

    for (int i = 0; i < n; i++)
    {
        if (tracks[first + i].isValid())
        {
            model()->setData(tracks[first + i], titles[i], Qt::EditRole);
        }
    }
    viewport()->update();
}

void CMDTreeView::mousePressEvent(QMouseEvent *event)
{
    QModelIndex idx = indexAt(event->pos());
    if (idx.isValid() && (event->button() == Qt::LeftButton))
    {
        QModelIndex idx0 = idx.sibling(idx.row(), 0);
        int track = idx0.data(CMDTreeModel::TrackNoRole).toInt();
        if ((track >= 0) && (idx.column() == 0))
        {
            QRect r = visualRect(idx0);
            r.adjust(fontMetrics().horizontalAdvance("888") + 8, 0, 0, 0);   // number area (see TrackNoDelegate)
            int iconW = iconSize().isValid() ? iconSize().width() : 16;
            if (iconW <= 0) iconW = 16;
            if ((event->pos().x() >= r.left()) && (event->pos().x() <= (r.left() + iconW + 6)))
            {
                setCurrentIndex(idx0);
                emit playTrack(track);
                event->accept();
                return;
            }
        }
    }
    QTreeView::mousePressEvent(event);
}

void CMDTreeView::contextMenuEvent(QContextMenuEvent *event)
{
    if (model() != nullptr)
    {
        QMenu menu(this);
        menu.addAction(mpaAddGroup);
        menu.addAction(mpaDelGroup);
        menu.addAction(mpaDelTrack);
        menu.addAction(mpaEraseDisc);
        menu.addSeparator();
        menu.addAction(mpaExportTilteList);
        mpaPasteTitles->setEnabled(!parseTitleList(QApplication::clipboard()->text()).isEmpty());
        menu.addAction(mpaPasteTitles);
        menu.exec(event->globalPos());
    }
}

void CMDTreeView::createActions()
{
    mpaAddGroup = new QAction(tr("&Add Group"), this);
    mpaAddGroup->setShortcut({"Alt+Ctrl+A"});
    mpaAddGroup->setStatusTip(tr("Add Tracks to a new Group."));
    connect(mpaAddGroup, &QAction::triggered, this, &CMDTreeView::slotAddGroup);

    mpaDelGroup = new QAction(tr("&Delete Group"), this);
    mpaDelGroup->setShortcut({"Alt+Ctrl+D"});
    mpaDelGroup->setStatusTip(tr("Delete the group, but the tracks."));
    connect(mpaDelGroup, &QAction::triggered, this, &CMDTreeView::slotDelGroup);

    mpaDelTrack = new QAction(tr("Delete &Track"), this);
    mpaDelTrack->setShortcut({"Alt+Ctrl+T"});
    mpaDelTrack->setStatusTip(tr("Delete a tracks. This can't be undone."));
    connect(mpaDelTrack, &QAction::triggered, this, &CMDTreeView::slotDelTrack);

    mpaEraseDisc = new QAction(tr("Erase D&isc"), this);
    mpaEraseDisc->setShortcut({"Alt+Ctrl+I"});
    mpaEraseDisc->setStatusTip(tr("Erase the Disc. This can't be undone."));
    connect(mpaEraseDisc, &QAction::triggered, this, &CMDTreeView::slotEraseDisc);

    mpaExportTilteList = new QAction(tr("&Export Title List"), this);
    mpaEraseDisc->setShortcut({"Alt+Ctrl+E"});
    mpaEraseDisc->setStatusTip(tr("Export Title List"));
    connect(mpaExportTilteList, &QAction::triggered, this, &CMDTreeView::slotExportTitles);

    mpaPasteTitles = new QAction(tr("&Paste Title List") + "\t" + QKeySequence(QKeySequence::Paste).toString(QKeySequence::NativeText), this);
    mpaPasteTitles->setStatusTip(tr("Write the copied titles (one per line) from the current track on."));
    connect(mpaPasteTitles, &QAction::triggered, this, &CMDTreeView::slotPasteTitles);
}

void CMDTreeView::slotDelTrack()
{
    qDebug("%s", __FUNCTION__);
    QModelIndexList selection = selectedIndexes();
    try
    {
        if (selection.size() == model()->columnCount())
        {
            CTreeItem *item = static_cast<CTreeItem*>(selection.at(0).internalPointer());
            if (item->itemRole() != CMDTreeModel::ItemRole::TRACK)
            {
                throw tr("Please select a track for deletion!");
            }
            qDebug("Delete track No. %d", item->trackNumber() - 1);
            emit delTrack(static_cast<int16_t>(item->trackNumber() - 1));
        }
        else
        {
            throw tr("Please select one track only for deletion!");
        }
    }
    catch (const QString& err)
    {
        QMessageBox::information(this, tr("Note!"), err);
    }
}

void CMDTreeView::slotDelGroup()
{
    qDebug("%s", __FUNCTION__);
    QModelIndexList selection = selectedIndexes();
    try
    {
        if (selection.size() == model()->columnCount())
        {
            CTreeItem *item = static_cast<CTreeItem*>(selection.at(0).internalPointer());
            if (item->itemRole() != CMDTreeModel::ItemRole::GROUP)
            {
                throw tr("Please select a group for deletion!");
            }
            qDebug("Delete group No. %d", item->trackNumber() - 1);
            emit delGroup(static_cast<int16_t>(item->trackNumber() - 1));
        }
        else
        {
            throw tr("Please select one group only for deletion!");
        }
    }
    catch (const QString& err)
    {
        QMessageBox::information(this, tr("Note!"), err);
    }
}

void CMDTreeView::slotEraseDisc()
{
    qDebug("%s", __FUNCTION__);
    emit eraseDisc();
}

void CMDTreeView::slotAddGroup()
{
    qDebug("%s", __FUNCTION__);
    QModelIndexList selection = selectedIndexes();
    try
    {
        if (!(selection.size() % model()->columnCount()))
        {
            CTreeItem *item = nullptr;

            // make sure we only have tracks selected
            for (const auto& i : selection)
            {
                if (i.column() == 0)
                {
                    item = static_cast<CTreeItem*>(i.internalPointer());
                    if (item->itemRole() != CMDTreeModel::ItemRole::TRACK)
                    {
                        throw tr("Please select tracks only!");
                    }
                }
            }

            // check that track isn't in a group already
            CMDTreeModel *pModel = static_cast<CMDTreeModel*>(model());
            for (const auto& i : selection)
            {
                if (i.column() == 0)
                {
                    item = static_cast<CTreeItem*>(i.internalPointer());
                    if (!pModel->group(item->trackNumber()).empty())
                    {
                        throw tr("Please select ungrouped tracks only!");
                    }
                }
            }

            int16_t first = -1;
            int16_t last  = -1;

            for (const auto& i : selection)
            {
                if (i.column() == 0)
                {
                    item = static_cast<CTreeItem*>(i.internalPointer());
                    if (first == -1)
                    {
                        first = item->trackNumber();
                    }
                    else if (item->trackNumber() < first)
                    {
                        first = item->trackNumber();
                    }

                    if (last == -1)
                    {
                        last = item->trackNumber();
                    }
                    else if (item->trackNumber() > last)
                    {
                        last = item->trackNumber();
                    }
                }
            }

            CNamingDialog *pName = new CNamingDialog(this, tr("Group Naming"), tr("Group Name to add: "));
            QString grpName;

            if (pName)
            {
                if (pName->exec() == QDialog::Accepted)
                {
                    grpName = pName->name();
                }
                delete pName;
            }
            emit addGroup(grpName, first, last);
        }
    }
    catch (const QString& err)
    {
        QMessageBox::information(this, tr("Note!"), err);
    }
}

//--------------------------------------------------------------------------
//! @brief      grab disc conent
//!
//! @param[in,out]  content stores title content
//! @param[in]       pModel pointer to QAbstractItemModel
//! @param[in]       parent parent index (optional)
//--------------------------------------------------------------------------
void CMDTreeView::treeWalk(DiscContent& content, QAbstractItemModel *pModel, QModelIndex parent)
{
    for(int r = 0; r < pModel->rowCount(parent); ++r)
    {
        QStringList row;
        for (int c = 0; c < pModel->columnCount(parent); c++)
        {
            QModelIndex index = pModel->index(r, c, parent);
            QString text = pModel->data(index).toString();

            if (!text.isEmpty())
            {
                row << text;
            }
        }
        content.append(row);

        if(pModel->hasChildren(pModel->index(r, 0, parent)))
        {
            treeWalk(content, pModel, pModel->index(r, 0, parent));
        }
    }
}

//--------------------------------------------------------------------------
//! @brief      export title list action activated
//--------------------------------------------------------------------------
void CMDTreeView::slotExportTitles()
{
    DiscContent titles;
    treeWalk(titles, model());
    int len = 0;

    // format
    for (const auto& l : titles)
    {
        if (l.count() > 1)
        {
            if (l.at(0).size() > len)
            {
                len = l.at(0).size();
            }
        }
    }

    QString s;
    QTextStream ts(&s);

    for (const auto& l : titles)
    {
        if (l.count() == 1)
        {
            ts << l.at(0) << Qt::endl;
            ts << QString("%1").arg("~", -l.at(0).size(), QChar('~')) << Qt::endl;
        }
        else if (l.count() > 1)
        {
            for (int i = 0; i < l.count(); i++)
            {
                if (i == 0)
                {
                    ts << QString("%1").arg(l.at(i), -len, QChar(' '));
                }
                else
                {
                    ts << QString(" %1").arg(l.at(i));
                }
            }
            ts << Qt::endl;
        }
    }

    QString fileName = QFileDialog::getSaveFileName(this, tr("Save Title File"),
        QStandardPaths::locate(QStandardPaths::DocumentsLocation, ".", QStandardPaths::LocateDirectory),
        tr("Plain Text (*.txt)"));

    if (!fileName.isEmpty())
    {
        QFile f(fileName);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        {
            f.write(s.toUtf8());
        }
    }
}
