// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef RECOMMENDSINFOWIDGET_H
#define RECOMMENDSINFOWIDGET_H

#include <DCheckBox>
#include <DLabel>

#include <QWidget>
#include <QStringList>

DWIDGET_USE_NAMESPACE

/**
 * @brief The RecommendsInfoWidget class
 * 推荐包安装控件：复选框 + 提示文本（单行截断 + tooltip），
 * 供单包安装页和批量安装页复用。
 */
class RecommendsInfoWidget : public QWidget
{
    Q_OBJECT

public:
    explicit RecommendsInfoWidget(QWidget *parent = nullptr);

    /**
     * @brief setRecommendsInfo 设置推荐包列表并决定是否显示
     * @param packages 推荐包包名列表
     * @param visible 是否显示推荐包控件
     */
    void setRecommendsInfo(const QStringList &packages, bool visible);

    /**
     * @brief isChecked 推荐包复选框是否勾选
     */
    bool isChecked() const;

    /**
     * @brief hasRecommends 当前是否有可显示的推荐包
     */
    bool hasRecommends() const;

    /**
     * @brief setChecked 设置复选框勾选状态
     * @param checked 是否勾选
     */
    void setChecked(bool checked);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    /**
     * @brief updateHint 更新推荐包提示文本（单行截断 + tooltip）
     */
    void updateHint();

    DCheckBox *m_checkBox = nullptr; //推荐包安装复选框
    DLabel *m_hintLabel = nullptr; //推荐包提示文本
    QStringList m_packages; //推荐包列表缓存（resize 时重新截断）
    bool m_hasRecommends = false; //当前是否有可显示的推荐包
};

#endif // RECOMMENDSINFOWIDGET_H
