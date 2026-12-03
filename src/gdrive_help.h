// SPDX-FileCopyrightText: 2026 fila73
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Opens the plugin's own CHM help (gdrive.chm) in the language of the loaded .slg module.
// Lookup order: <plugin dir>\help\<lang>, <plugin dir>\help\english,
// <Salamander dir>\help\<lang>, <Salamander dir>\help\english.
// helpID == 0 shows the table of contents, otherwise the context topic mapped in gdrive.hhp.
// If no CHM is found, shows a plugin message box naming the expected folder.
void GDriveOpenHelp(HWND parent, unsigned int helpID);

// Closes help windows and unloads hhctrl.ocx (call from plugin Release).
void GDriveCloseHelp();
