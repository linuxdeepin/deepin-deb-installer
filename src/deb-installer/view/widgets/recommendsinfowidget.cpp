// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "recommendsinfowidget.h"

#include <QFontMetrics>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

RecommendsInfoWidget::RecommendsInfoWidget(QWidget *parent)
    : QWidget(parent)
    , m_checkBox(new DCheckBox(tr("Install recommended packages"), this))
    , m_hintLabel(new DLabel(this))
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setSpacing(0);
    layout->setContentsMargins(0, 0, 0, 0);

    // 推荐包安装复选框，默认不选中，初始隐藏
    m_checkBox->setChecked(false);
    m_checkBox->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(m_checkBox, 0, Qt::AlignHCenter);

    // 推荐包提示文本（单行截断 + tooltip），文本水平居中
    // 提示行始终占位（未勾选时为空），避免勾选时改变页面布局高度
    const int hintLabelMinHeight = qMax(20, m_hintLabel->fontMetrics().height());
    m_hintLabel->setMinimumHeight(hintLabelMinHeight);
    m_hintLabel->setWordWrap(false);
    m_hintLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_hintLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_hintLabel);

    // 勾选时显示提示文本，取消勾选时仅清空文本、保留占位
    connect(m_checkBox, &DCheckBox::toggled, this, [this](bool checked) {
        if (checked) {
            QTimer::singleShot(0, this, [this]() { updateHint(); });
        } else {
            m_hintLabel->clear();
            m_hintLabel->setToolTip(QString());
        }
    });

    setVisible(false);
}

void RecommendsInfoWidget::setRecommendsInfo(const QStringList &packages, bool visible)
{
    // 去重并按字典序排序
    m_packages = packages;
    m_packages.removeDuplicates();
    std::sort(m_packages.begin(), m_packages.end());
    m_hasRecommends = visible;

    // 根据全局配置和推荐包列表决定是否显示
    setVisible(visible);
    if (visible) {
        if (m_checkBox->isChecked())
            updateHint();
        else {
            m_hintLabel->clear();
            m_hintLabel->setToolTip(QString());
        }
    }
}

bool RecommendsInfoWidget::hasRecommends() const
{
    return m_hasRecommends;
}

void RecommendsInfoWidget::setChecked(bool checked)
{
    m_checkBox->setChecked(checked);
}

bool RecommendsInfoWidget::isChecked() const
{
    return m_checkBox->isChecked();
}

void RecommendsInfoWidget::updateHint()
{
    if (m_packages.isEmpty()) {
        m_hintLabel->setText(QString());
        m_hintLabel->setToolTip(QString());
        return;
    }

    const QString prefix = tr("Will install: ");
    const QFontMetrics fm(m_hintLabel->font());
    const int availableWidth = m_hintLabel->width() - m_hintLabel->contentsMargins().left() - m_hintLabel->contentsMargins().right();
    if (availableWidth <= 0) {
        m_hintLabel->setText(QString());
        m_hintLabel->setToolTip(QString());
        return;  // 尚未完成布局
    }

    const QString fullText = prefix + m_packages.join(", ");
    if (fm.horizontalAdvance(fullText) <= availableWidth) {
        // 完整文本可以显示，无需 tooltip
        m_hintLabel->setText(fullText);
        m_hintLabel->setToolTip(QString());
        return;
    }

    // 逐步截断：显示前 N 个包 + "等 M 个"，此时设置 tooltip 显示完整列表
    for (int count = m_packages.size() - 1; count > 0; --count) {
        const int remaining = m_packages.size() - count;
        QString text = prefix + m_packages.mid(0, count).join(", ") + tr(" etc. %1 more").arg(remaining);
        if (fm.horizontalAdvance(text) <= availableWidth) {
            m_hintLabel->setToolTip(m_packages.join(", "));
            m_hintLabel->setText(text);
            return;
        }
    }

    // 兜底：包名无法完整显示时，退化为"将会安装：共 N 个推荐包"，不截断包名
    m_hintLabel->setToolTip(m_packages.join(", "));
    m_hintLabel->setText(prefix + tr("Total %1 recommended packages").arg(m_packages.size()));
}

void RecommendsInfoWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // 提示行始终占位，仅在勾选时才需要重新计算文本，避免未勾选时 resize 出提示
    if (m_checkBox->isChecked())
        updateHint();
}
