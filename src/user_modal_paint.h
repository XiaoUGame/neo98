// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace User {
// A control paint callback can run a modal dialog before it returns.
// Give the nested message loop its own control paint pass.
class ModalPaintScope
{
    bool was_serving;
public:
    ModalPaintScope();
    ~ModalPaintScope();
    ModalPaintScope(const ModalPaintScope &) = delete;
    ModalPaintScope &operator=(const ModalPaintScope &) = delete;
};
}
