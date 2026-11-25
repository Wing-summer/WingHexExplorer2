/*==============================================================================
** Copyright (C) 2026-2029 WingSummer
**
** This program is free software: you can redistribute it and/or modify it under
** the terms of the GNU Affero General Public License as published by the Free
** Software Foundation, version 3.
**
** This program is distributed in the hope that it will be useful, but WITHOUT
** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
** FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
** details.
**
** You should have received a copy of the GNU Affero General Public License
** along with this program. If not, see <https://www.gnu.org/licenses/>.
** =============================================================================
*/

#ifndef UPDATEAVAILABLEDIALOG_H
#define UPDATEAVAILABLEDIALOG_H

#include <memory>

#include <QUrl>
#include <QWidget>

#include "class/application/wingupdater.h"
#include "framelessdialogbase.h"

namespace Ui {
class UpdateAvailableDialog;
}

class UpdateAvailableDialog final : public FramelessDialogBase {
    Q_OBJECT

public:
    explicit UpdateAvailableDialog(const WingUpdater::Release &release,
                                   QWidget *parent = nullptr);
    virtual ~UpdateAvailableDialog() override;

private:
    void openReleasePage();

private:
    std::unique_ptr<Ui::UpdateAvailableDialog> ui;
    QUrl m_releasePageUrl;
};

#endif // UPDATEAVAILABLEDIALOG_H
