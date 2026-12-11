// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "supercompare/kernel_api.hpp"

class QWidget;

namespace sc::ui {

/// The kernel's updater, handed to the module through LaunchOptions. Null when
/// the module runs outside the launcher (debugging), so every use checks.
void setUpdateService(sc::api::IUpdateService* service);
[[nodiscard]] sc::api::IUpdateService* updateService();

/// 帮助 › 检查更新: a small modal dialog over the kernel service. The dialog only
/// draws states; checking, downloading and staging happen in the kernel.
void showUpdateDialog(QWidget* parent);

}  // namespace sc::ui
