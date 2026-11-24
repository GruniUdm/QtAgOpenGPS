// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 1 (plan 3.5): one-way import of legacy AOG text-field folders into
// the shared GeoPackage. The txt folders are left untouched as a backup.
#ifndef LEGACYFIELDIMPORT_H
#define LEGACYFIELDIMPORT_H

#include "fieldstore.h"
#include <functional>

namespace legacyimport {

struct ImportResult {
    int fieldId = -1;
    QString error;
    bool alreadyExisted = false;
    bool ok() const { return fieldId > 0 && error.isEmpty(); }
};

// Import a single legacy field directory (the folder containing Field.txt).
// Skips (returns existing id) if a field with the same name is already stored.
ImportResult importField(FieldStore &store, const QString &fieldDir);

// Scan fieldsRoot for */Field.txt and import every not-yet-stored field.
// progress(done, total, fieldName) is called after each field. Returns the
// number of newly imported fields.
int importAll(FieldStore &store, const QString &fieldsRoot,
              const std::function<void(int, int, const QString &)> &progress = nullptr);

} // namespace legacyimport

#endif // LEGACYFIELDIMPORT_H